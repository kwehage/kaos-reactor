#!/usr/bin/env bash
# Collects the license texts and the corresponding source for everything
# bundled in a kaos-reactor release package.
#
# Every shared library, plugin and executable in the bundle is mapped back to
# the package it was copied from:
#   dpkg    Debian/Ubuntu packages (dpkg -S), for the AppImage
#   pacman  MSYS2 packages (pacman -Qo), for the Windows zip; also works on Arch
#   qt      the Qt installed by aqtinstall (--qt-root), and the FFmpeg build
#           that Qt ships with it
# A file that maps to no package stops the script, so the list stays complete.
#
# Output, in --out:
#   licenses/MANIFEST.tsv     bundled file -> package, version, source package
#   licenses/kaos-reactor/    LICENSE, THIRD_PARTY_NOTICES.md
#   licenses/common/          GPL-2.0, GPL-3.0, LGPL-2.1, LGPL-3.0 texts
#   licenses/packages/<pkg>/  the license files of each bundled package
#   SOURCE_OFFER.txt          where to get the corresponding source
# With --sources DIR, the source packages are downloaded into DIR, with
# DIR/SOURCES.tsv listing them and their sha256.
#
# Usage:
#   packaging/compliance.sh --backend dpkg|pacman --bundle DIR --out DIR
#       [--search DIR]... [--qt-root DIR --qt-version X.Y.Z]
#       [--extra-package PKG]... [--appimage-runtime]
#       [--sources DIR] [--skip-package-sources]
#       [--tag TAG] [--repo OWNER/NAME] [--platform NAME]
# --skip-package-sources downloads only the Qt, FFmpeg and AppImage runtime
# sources (for testing on a machine without the distribution's sources).
set -euo pipefail

script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd "$script_dir/.." && pwd)

backend=""
bundle=""
out=""
search_dirs=()
qt_root=""
qt_version=""
extra_packages=()
appimage_runtime=0
sources=""
skip_package_sources=0
tag="${GITHUB_REF_NAME:-untagged}"
repo="${GITHUB_REPOSITORY:-kwehage/kaos-reactor}"
platform=""
msys2_sources_url="${MSYS2_SOURCES_URL:-https://repo.msys2.org/mingw/sources}"
# Files that come from no package. D3Dcompiler_47.dll is copied by
# windeployqt6 from the Windows SDK (see THIRD_PARTY_NOTICES.md); qt.conf is
# the plugin path file that linuxdeploy-plugin-qt writes into usr/bin.
unowned_allowed=("D3Dcompiler_47.dll" "qt.conf")
# The kaos-reactor executable itself.
own_binaries=("kaos-reactor" "kaos-reactor.exe")
# Microsoft's CPU-only ONNX Runtime release, downloaded by the meson wrap and
# installed with kaos-reactor (Model Depth loads it at run time).
ort_version=$(sed -n 's/^directory = onnxruntime-linux-x64-//p' "$repo_root/subprojects/onnxruntime-linux.wrap")
ort_bundled=0

die() { echo "compliance.sh: $*" >&2; exit 1; }
warn() { echo "compliance.sh: warning: $*" >&2; }

while [ $# -gt 0 ]; do
  case "$1" in
    --backend) backend=$2; shift 2 ;;
    --bundle) bundle=$2; shift 2 ;;
    --out) out=$2; shift 2 ;;
    --search) search_dirs+=("$2"); shift 2 ;;
    --qt-root) qt_root=$2; shift 2 ;;
    --qt-version) qt_version=$2; shift 2 ;;
    --extra-package) extra_packages+=("$2"); shift 2 ;;
    --appimage-runtime) appimage_runtime=1; shift ;;
    --sources) sources=$2; shift 2 ;;
    --skip-package-sources) skip_package_sources=1; shift ;;
    --tag) tag=$2; shift 2 ;;
    --repo) repo=$2; shift 2 ;;
    --platform) platform=$2; shift 2 ;;
    -h|--help) sed -n '2,30p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) die "unknown option $1" ;;
  esac
done

[ "$backend" = dpkg ] || [ "$backend" = pacman ] || die "--backend must be dpkg or pacman"
[ -d "$bundle" ] || die "--bundle $bundle is not a directory"
[ -n "$out" ] || die "--out is required"
if [ -n "$qt_root" ] && [ -z "$qt_version" ]; then die "--qt-root needs --qt-version"; fi
[ -n "$platform" ] || platform=$backend

lic="$out/licenses"
mkdir -p "$lic/kaos-reactor" "$lic/common" "$lic/packages"
manifest="$lic/MANIFEST.tsv"
printf 'file\tkind\tpackage\tversion\tsource_package\tsource_version\n' > "$manifest"

# ── Index of the files the bundle could have been copied from ───────────────
declare -A origin_of=()   # basename -> first path found
declare -A qt_origin_of=()
index_dir() {
  local -n index=$1
  local dir=$2 f
  [ -d "$dir" ] || return 0
  while IFS= read -r -d '' f; do
    local b=${f##*/}
    [ -n "${index[$b]:-}" ] || index[$b]=$f
  done < <(find "$dir" \( -type f -o -type l \) \( -name '*.so' -o -name '*.so.*' -o -name '*.dll' -o -name '*.exe' \) -print0)
}
for d in "${search_dirs[@]}"; do index_dir origin_of "$d"; done
if [ -n "$qt_root" ]; then index_dir qt_origin_of "$qt_root"; fi

# ── Package lookups ─────────────────────────────────────────────────────────
declare -A pkg_seen=()     # package -> 1
declare -A qt_modules=()   # Qt module -> 1
qt_ffmpeg_file=""
qt_icu_version=""

owner_of() {  # path -> package name, or nothing
  local path=$1 real
  real=$(readlink -f "$path")
  case "$backend" in
    dpkg)
      local p
      for p in "$path" "$real" "${real#/usr}" "/usr${real}"; do
        dpkg -S "$p" 2>/dev/null | head -n1 | sed 's/: .*//' && return 0
      done ;;
    pacman)
      pacman -Qqo "$real" 2>/dev/null | head -n1 && return 0
      pacman -Qqo "$path" 2>/dev/null | head -n1 && return 0 ;;
  esac
  return 0
}

pkg_version() {
  case "$backend" in
    dpkg) dpkg-query -W -f='${Version}' "$1" ;;
    pacman) pacman -Q "$1" | cut -d' ' -f2 ;;
  esac
}

pkg_source() {  # -> "source_package<TAB>source_version"
  case "$backend" in
    dpkg)
      dpkg-query -W -f='${source:Package}\t${source:Version}' "$1" ;;
    pacman)
      local ver desc base
      ver=$(pkg_version "$1")
      desc="$(pacman-conf DBPath 2>/dev/null || echo /var/lib/pacman/)"
      desc="${desc%/}/local/$1-$ver/desc"
      base=$(awk '/^%BASE%$/{getline; print; exit}' "$desc" 2>/dev/null || true)
      printf '%s\t%s' "${base:-$1}" "$ver" ;;
  esac
}

copy_pkg_licenses() {  # package -> licenses/packages/<package>/
  local pkg=$1 dest="$lic/packages/${1%%:*}" n=0 f
  mkdir -p "$dest"
  case "$backend" in
    dpkg)
      local doc="/usr/share/doc/${pkg%%:*}"
      if [ -e "$doc/copyright" ]; then cp -L "$doc/copyright" "$dest/copyright"; n=1; fi ;;
    pacman)
      while IFS= read -r f; do
        [ -f "$f" ] || continue
        cp -L "$f" "$dest/"; n=$((n + 1))
      done < <(pacman -Qlq "$pkg" | grep -E '/share/licenses/[^/]+/.+[^/]$' || true)
      pacman -Qi "$pkg" | grep -E '^(Name|Version|Licenses|URL) ' > "$dest/PACKAGE-INFO.txt" ;;
  esac
  if [ "$n" -eq 0 ]; then
    warn "$pkg ships no license file; see licenses/common and $dest"
    echo "$pkg installs no license file. Its declared license is in PACKAGE-INFO.txt (pacman) or the distribution's records; the license texts are in ../../common." > "$dest/NO-LICENSE-FILE.txt"
  fi
}

record_pkg() {  # file kind package
  local file=$1 pkg=$2 ver src
  ver=$(pkg_version "$pkg")
  src=$(pkg_source "$pkg")
  printf '%s\t%s\t%s\t%s\t%s\n' "$file" "$backend" "$pkg" "$ver" "$src" >> "$manifest"
  if [ -z "${pkg_seen[$pkg]:-}" ]; then
    pkg_seen[$pkg]=1
    copy_pkg_licenses "$pkg"
  fi
}

qt_module_of() {  # basename -> Qt source module
  case "$1" in
    libQt6Multimedia*|libQt6FFmpegStub*|*ffmpegmediaplugin*|libQt6SpatialAudio*) echo qtmultimedia ;;
    libQt6Qml*|libQt6Quick*|libQt6LabsQml*) echo qtdeclarative ;;
    libQt6Svg*|libqsvg*) echo qtsvg ;;
    libQt6Wayland*|libqwayland*|libwayland-egl*) echo qtwayland ;;
    libQt6ShaderTools*) echo qtshadertools ;;
    lib*platforminputcontextplugin.so) echo qtbase ;;
    libQt6*|libq*.so) echo qtbase ;;
    *) echo "" ;;
  esac
}

# ── No proprietary GPU runtime ──────────────────────────────────────────────
# NVIDIA's CUDA, cuDNN and TensorRT libraries, Microsoft's DirectML, and the
# ONNX Runtime GPU providers that load them are proprietary or depend on
# proprietary libraries, and must not ship in a GPL package. Users install them
# themselves (README, GPU depth).
gpu_libs=()
shopt -s nocasematch
while IFS= read -r -d '' f; do
  b=${f##*/}
  case "$b" in
    libcuda.so*|libcudart*|libcublas*|libcudnn*|libcufft*|libcurand*|libcusparse*|libcusolver*|\
    libnvrtc*|libnvjitlink*|libnvinfer*|libnvonnxparser*|libnccl*|libnvToolsExt*|\
    nvcuda.dll|cudart64_*|cublas64_*|cublaslt64_*|cudnn*|cufft64_*|curand64_*|cusparse64_*|\
    nvrtc64_*|nvjitlink*|nvinfer*|nccl*|directml*|\
    libonnxruntime_providers_*|onnxruntime_providers_*)
      gpu_libs+=("${f#"$bundle"/}") ;;
  esac
done < <(find "$bundle" \( -type f -o -type l \) -print0)
shopt -u nocasematch
if [ "${#gpu_libs[@]}" -gt 0 ]; then
  die "proprietary GPU runtime libraries in the package (release builds must use -Ddepth_gpu=none and the CPU-only ONNX Runtime): ${gpu_libs[*]}"
fi

# ── Map every bundled file ─────────────────────────────────────────────────
while IFS= read -r -d '' f; do
  rel=${f#"$bundle"/}
  b=${f##*/}
  for own in "${own_binaries[@]}"; do
    if [ "$b" = "$own" ]; then
      printf '%s\tkaos-reactor\tkaos-reactor\t%s\tkaos-reactor\t%s\n' "$rel" "$tag" "$tag" >> "$manifest"
      continue 2
    fi
  done
  if [ -n "${qt_origin_of[$b]:-}" ]; then
    case "$b" in
      libavcodec.so*|libavformat.so*|libavutil.so*|libswscale.so*|libswresample.so*|libavfilter.so*|libavdevice.so*)
        printf '%s\tqt-ffmpeg\tFFmpeg (Qt build)\t\tFFmpeg\t\n' "$rel" >> "$manifest"
        [ "$b" != "${b#libavcodec.so}" ] && qt_ffmpeg_file=$f
        continue ;;
    esac
    case "$b" in
      libicu*.so*)
        # Qt's Linux binaries ship their own ICU build; the full version is
        # in the name of the real file (libicuuc.so.73.2).
        v=$(basename "$(readlink -f "${qt_origin_of[$b]}")" | sed -nE 's/^libicu[a-z0-9]+\.so\.([0-9]+\.[0-9]+)$/\1/p')
        [ -n "$v" ] || die "cannot read the ICU version of ${qt_origin_of[$b]}"
        qt_icu_version=$v
        printf '%s\tqt-icu\tICU (Qt build)\t%s\tICU\t%s\n' "$rel" "$v" "$v" >> "$manifest"
        continue ;;
    esac
    m=$(qt_module_of "$b")
    [ -n "$m" ] || die "$rel is in the Qt install but matches no Qt module; add it to qt_module_of"
    qt_modules[$m]=1
    printf '%s\tqt\t%s\t%s\t%s\t%s\n' "$rel" "$m" "$qt_version" "$m" "$qt_version" >> "$manifest"
    continue
  fi
  pkg=""
  if [ -n "${origin_of[$b]:-}" ]; then pkg=$(owner_of "${origin_of[$b]}"); fi
  if [ -n "$pkg" ]; then
    record_pkg "$rel" "$pkg"
    continue
  fi
  case "$b" in
    libonnxruntime.so*|onnxruntime.dll)
      [ -n "$ort_version" ] || die "cannot read the ONNX Runtime version from subprojects/onnxruntime-linux.wrap"
      printf '%s\tprebuilt\tonnxruntime (Microsoft release, CPU only)\t%s\tonnxruntime\t%s\n' "$rel" "$ort_version" "$ort_version" >> "$manifest"
      if [ "$ort_bundled" -eq 0 ]; then
        mkdir -p "$lic/packages/onnxruntime"
        cp "$script_dir"/licenses/onnxruntime/* "$lic/packages/onnxruntime/"
        ort_bundled=1
      fi
      continue ;;
  esac
  for u in "${unowned_allowed[@]}"; do
    if [ "$b" = "$u" ]; then
      printf '%s\tunowned\t\t\t\t\n' "$rel" >> "$manifest"
      continue 2
    fi
  done
  die "no package found for $rel (looked in: ${search_dirs[*]} ${qt_root})"
done < <(find "$bundle" -type f \( -name '*.so' -o -name '*.so.*' -o -name '*.dll' -o -name '*.exe' -o -path '*/usr/bin/*' \) -print0 | sort -z)

for pkg in "${extra_packages[@]}"; do
  record_pkg "(compiled in)" "$pkg"
done

if [ -n "$qt_ffmpeg_file" ]; then
  # Qt's FFmpeg is an unmodified FFmpeg release configured by the Qt
  # provisioning scripts; its configure line is embedded in the library.
  qt_ffmpeg_tag=$(grep -aoE -- '--prefix=/usr/local/FFmpeg-n[0-9.]+' "$qt_ffmpeg_file" | head -n1 | sed 's|.*/FFmpeg-||')
  [ -n "$qt_ffmpeg_tag" ] || die "cannot find the FFmpeg version in $qt_ffmpeg_file"
  mkdir -p "$lic/packages/qt-ffmpeg"
  grep -aoE -- '--disable-programs[^[:cntrl:]]*' "$qt_ffmpeg_file" | head -n1 > "$lic/packages/qt-ffmpeg/configure-line.txt"
  grep -aoE 'libavcodec license: [^[:cntrl:]]*' "$qt_ffmpeg_file" | head -n1 > "$lic/packages/qt-ffmpeg/license.txt"
  sed -i "s/\tFFmpeg (Qt build)\t\tFFmpeg\t$/\tFFmpeg (Qt build)\t${qt_ffmpeg_tag}\tFFmpeg\t${qt_ffmpeg_tag}/" "$manifest"
fi

# ── License texts ───────────────────────────────────────────────────────────
cp "$repo_root/LICENSE" "$lic/kaos-reactor/LICENSE"
cp "$repo_root/THIRD_PARTY_NOTICES.md" "$lic/kaos-reactor/THIRD_PARTY_NOTICES.md"
cp "$script_dir"/licenses/common/* "$lic/common/"
cp "$repo_root/third_party/MaterialXRender/External/TinyObjLoader/LICENSE" "$lic/kaos-reactor/tinyobjloader-LICENSE"
cp "$repo_root/third_party/fonts/LICENSE-LiberationMono.txt" "$lic/kaos-reactor/LiberationMono-LICENSE.txt"
if [ "$appimage_runtime" -eq 1 ]; then
  mkdir -p "$lic/packages/appimage-runtime"
  cp "$script_dir"/licenses/appimage-runtime/* "$lic/packages/appimage-runtime/"
fi
for m in "${!qt_modules[@]}"; do
  mkdir -p "$lic/packages/qt-$m"
  cat > "$lic/packages/qt-$m/README.txt" <<EOF
Qt $qt_version module $m: LGPL-3.0-only, GPL-2.0-only or GPL-3.0-only
(texts in ../../common). The licenses of the third-party code inside the
module are in LICENSES/, taken from $m-everywhere-src-$qt_version.
EOF
done

# ── Corresponding source ────────────────────────────────────────────────────
fetch() {  # url dest
  echo "fetch $1" >&2
  curl -fsSL --retry 3 -o "$2" "$1"
}

# The exact source version from Launchpad, which keeps every version ever
# published: the runner image can carry a library version that the archive
# index has since replaced with a newer update.
launchpad_source() {  # source=version dir
  local src=${1%%=*} ver=${1#*=} url=https://launchpad.net/ubuntu/+archive/primary/+files
  local dsc="${src}_${ver#*:}.dsc" f
  fetch "$url/$dsc" "$2/$dsc" || return 1
  for f in $(awk '/^Files:/{on=1;next} /^[^ ]/{on=0} on{print $3}' "$2/$dsc"); do
    fetch "$url/$f" "$2/$f" || return 1
  done
}

if [ -n "$sources" ]; then
  mkdir -p "$sources"
  sources=$(cd "$sources" && pwd)
  case "$backend$skip_package_sources" in
    *1) warn "not downloading the $backend source packages" ;;
    dpkg0)
      mkdir -p "$sources/debian"
      tail -n +2 "$manifest" | awk -F'\t' '$2=="dpkg"{print $5"="$6}' | sort -u | while read -r sv; do
        (cd "$sources/debian" && apt-get source --download-only "$sv" >&2) ||
          launchpad_source "$sv" "$sources/debian" || die "no source package for $sv"
      done ;;
    pacman0)
      mkdir -p "$sources/msys2"
      tail -n +2 "$manifest" | awk -F'\t' '$2=="pacman"{print $5" "$6}' | sort -u | while read -r base ver; do
        name="$base-${ver//:/\~}.src.tar"
        ok=0
        for ext in zst gz xz; do
          if fetch "$msys2_sources_url/$name.$ext" "$sources/msys2/$name.$ext"; then ok=1; break; fi
        done
        [ "$ok" -eq 1 ] || die "no MSYS2 source package for $base $ver"
      done ;;
  esac
  if [ "${#qt_modules[@]}" -gt 0 ]; then
    mkdir -p "$sources/qt"
    series=${qt_version%.*}
    for m in "${!qt_modules[@]}"; do
      t="$m-everywhere-src-$qt_version.tar.xz"
      fetch "https://download.qt.io/archive/qt/$series/$qt_version/submodules/$t" "$sources/qt/$t" ||
        fetch "https://download.qt.io/official_releases/qt/$series/$qt_version/submodules/$t" "$sources/qt/$t" ||
        die "cannot download $t"
      mkdir -p "$lic/packages/qt-$m/LICENSES"
      tar -xJf "$sources/qt/$t" -C "$lic/packages/qt-$m/LICENSES" --strip-components=2 --wildcards "*/LICENSES/*" ||
        warn "no LICENSES/ in $t"
    done
  fi
  if [ -n "${qt_ffmpeg_tag:-}" ]; then
    mkdir -p "$sources/qt-ffmpeg"
    fetch "https://github.com/FFmpeg/FFmpeg/archive/refs/tags/$qt_ffmpeg_tag.tar.gz" "$sources/qt-ffmpeg/FFmpeg-$qt_ffmpeg_tag.tar.gz"
    # The Qt provisioning scripts that configured, built and patched this
    # FFmpeg (coin/provisioning/common/unix/install-ffmpeg.sh and the files
    # it uses) are in the qt5 repository at the Qt version tag.
    fetch "https://github.com/qt/qt5/archive/refs/tags/v$qt_version.tar.gz" "$sources/qt-ffmpeg/qt5-v$qt_version.tar.gz"
    tar -xzf "$sources/qt-ffmpeg/FFmpeg-$qt_ffmpeg_tag.tar.gz" -C "$lic/packages/qt-ffmpeg" --strip-components=1 --wildcards '*/COPYING.*' '*/LICENSE.md'
  fi
  if [ -n "$qt_icu_version" ]; then
    mkdir -p "$sources/qt-icu" "$lic/packages/qt-icu"
    t="icu4c-${qt_icu_version/./_}-src.tgz"
    fetch "https://github.com/unicode-org/icu/releases/download/release-${qt_icu_version/./-}/$t" "$sources/qt-icu/$t"
    tar -xzf "$sources/qt-icu/$t" -C "$lic/packages/qt-icu" --strip-components=1 icu/LICENSE
  fi
  if [ "$appimage_runtime" -eq 1 ]; then
    # The runtime that appimagetool puts in front of the image; it links
    # libfuse (LGPL-2.1) statically. Its commit is read from the built
    # AppImage by the release workflow (APPIMAGE_RUNTIME_COMMIT).
    [ -n "${APPIMAGE_RUNTIME_COMMIT:-}" ] || die "set APPIMAGE_RUNTIME_COMMIT for --appimage-runtime with --sources"
    mkdir -p "$sources/appimage-runtime"
    rt="$sources/appimage-runtime/type2-runtime-$APPIMAGE_RUNTIME_COMMIT.tar.gz"
    fetch "https://github.com/AppImage/type2-runtime/archive/$APPIMAGE_RUNTIME_COMMIT.tar.gz" "$rt"
    tar -xzOf "$rt" --wildcards '*/scripts/common/install-dependencies.sh' |
      grep -oE 'https://github.com/[^" ]+\.tar\.(gz|xz)' | sort -u | while read -r url; do
        fetch "$url" "$sources/appimage-runtime/${url##*/}"
      done
  fi
  if [ "$ort_bundled" -eq 1 ]; then
    # ONNX Runtime is MIT; it compiles in Eigen, which is MPL-2.0, whose
    # source must be available with the binary. The Eigen revision is the one
    # pinned in ONNX Runtime's cmake/deps.txt at the release tag.
    mkdir -p "$sources/onnxruntime"
    fetch "https://raw.githubusercontent.com/microsoft/onnxruntime/v$ort_version/cmake/deps.txt" "$sources/onnxruntime/deps.txt"
    eigen_url=$(awk -F';' '$1=="eigen"{print $2; exit}' "$sources/onnxruntime/deps.txt")
    [ -n "$eigen_url" ] || die "no eigen entry in ONNX Runtime $ort_version cmake/deps.txt"
    fetch "$eigen_url" "$sources/onnxruntime/${eigen_url##*/}"
  fi
  (cd "$sources" && find . -type f ! -name SOURCES.tsv -print0 | sort -z | xargs -0 sha256sum) > "$sources/SOURCES.tsv"
fi

# ── Source offer ────────────────────────────────────────────────────────────
release_url="https://github.com/$repo/releases/tag/$tag"
sed -e "s|@TAG@|$tag|g" -e "s|@RELEASE_URL@|$release_url|g" -e "s|@PLATFORM@|$platform|g" \
    -e "s|@REPO_URL@|https://github.com/$repo|g" \
    "$script_dir/SOURCE_OFFER.txt.in" > "$out/SOURCE_OFFER.txt"
cp "$out/SOURCE_OFFER.txt" "$lic/SOURCE_OFFER.txt"

echo "compliance.sh: $(($(wc -l < "$manifest") - 1)) entries, ${#pkg_seen[@]} packages, ${#qt_modules[@]} Qt modules" >&2
