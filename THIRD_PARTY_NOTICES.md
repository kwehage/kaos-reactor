# Third-party notices

kaos::reactor is licensed under the [GNU General Public License, version 3 or
later](LICENSE) (GPL-3.0-or-later). That license covers the kaos::reactor source
code. The third-party components below keep their own licenses.

This file lists each component that the source code uses, links or bundles,
along with its license and the obligations the license sets. It was compiled
from `meson.build`, `third_party/`, the source includes, `.github/workflows/release.yml`,
and the contents of the v0.0.3 release packages
(`kaos-reactor-v0.0.3-linux-x86_64.AppImage` and
`kaos-reactor-v0.0.3-windows-x86_64.zip`). It states facts with sources and is
not legal advice.

## GPL components

kaos::reactor is GPL-3.0-or-later, so it can link these components, and the
combined work is distributed under GPL-3.0. The other licenses in this file are
LGPL, permissive, or dual licenses with a GPL-compatible option, all listed as
GPL-3.0-compatible by the FSF
([license list](https://www.gnu.org/licenses/license-list.html)). The exception is
`D3Dcompiler_47.dll` in the Windows zip, a proprietary Microsoft runtime file
copied by `windeployqt6`. This file does not decide whether the System Library
clause of GPL-3.0 section 1 covers it.

1. **FFTW 3** (`fftw3f`, used for the audio FFT) is licensed under GPL-2.0-or-later
   ([FFTW FAQ, Q1.3](https://www.fftw.org/faq/section1.html)). kaos-reactor links it
   directly, and both v0.0.3 packages bundle it (`libfftw3f.so.3`, `libfftw3f-3.dll`,
   FFTW 3.3.10).
2. **FFmpeg built with `--enable-gpl` and libx264.** The video export
   (`kaos/reactor/video_encoder.cc`) links libavcodec, libavformat, libavutil,
   libswscale and libswresample. It asks for `AV_CODEC_ID_H264` with the libx264
   options `crf`, `preset` and `tune`. The only software H.264 encoder in FFmpeg
   with those options is libx264, which is GPL. FFmpeg states that "if those
   parts get used the GPL applies to all of FFmpeg"
   ([ffmpeg.org/legal.html](https://ffmpeg.org/legal.html)).
   - The v0.0.3 Windows zip bundles the MSYS2 FFmpeg (`avcodec-62.dll`, whose
     license string reads "libavcodec license: GPL version 3 or later", built
     with `--enable-gpl` and linked to `libx264-165.dll` and `libx265-216.dll`).
     The MSYS2 package declares `GPL-3.0-or-later`
     ([PKGBUILD](https://github.com/msys2/MINGW-packages/blob/master/mingw-w64-ffmpeg/PKGBUILD)).
     It reaches the package as a dependency of `qt6-multimedia`. The DLLs it
     depends on (libx264, libx265, libaom, dav1d and others) are not in the zip.
   - Debian and Ubuntu build FFmpeg with `--enable-gpl` and `--enable-libx264`
     ([debian/rules](https://salsa.debian.org/multimedia-team/ffmpeg/-/blob/debian/master/debian/rules)).
     Arch's `ffmpeg` package declares `GPL-3.0-only`.
   - The v0.0.3 AppImage bundles the FFmpeg 7.1 that Qt ships for Qt Multimedia.
     It is an LGPL build ("libavcodec license: LGPL version 2.1 or later") and
     contains no libx264. v0.0.3 came before the export was moved into the app,
     when it ran the `ffmpeg` command as a separate process.

Distributing binaries of these components (GPL-3.0 section 6, GPL-2.0 section 3)
requires the corresponding source for the exact builds shipped, given with the
binaries or by a written offer, plus the license texts. The same applies to
kaos-reactor itself.

## License texts and source in the release packages

From the next tagged release on, `.github/workflows/release.yml` runs
`packaging/compliance.sh` on the AppDir and on the Windows distribution
folder before packaging them. The script maps every bundled library, plugin
and executable to the package it was copied from: Ubuntu packages with
`dpkg -S`, MSYS2 packages with `pacman -Qo`, and the Qt, Qt FFmpeg and Qt ICU
builds installed by aqtinstall. It stops the build when a file maps to no
package. Each package then contains:

- `licenses/MANIFEST.tsv`: every bundled file with its package, version and
  source package;
- `licenses/kaos-reactor/`: this file, the kaos-reactor LICENSE, the
  tinyobjloader license and the Liberation Mono font license (OFL-1.1);
- `licenses/common/`: the GPL-2.0, GPL-3.0, LGPL-2.1 and LGPL-3.0 texts and the
  Qt GPL Exception;
- `licenses/packages/<package>/`: the license files that each package installs
  (Debian `copyright` files, MSYS2 `share/licenses`), the `LICENSES/` folders of
  the Qt module sources, the FFmpeg and ICU license files and FFmpeg's configure
  line, the AppImage runtime licenses (type2-runtime MIT, libfuse LGPL-2.1,
  squashfuse BSD-2-Clause, zstd BSD-3-Clause), and ONNX Runtime's `LICENSE`
  and `ThirdPartyNotices.txt`;
- `SOURCE_OFFER.txt`: where the corresponding source is, under GPL-3.0
  section 6(d), GPL-2.0 section 3 and LGPL-2.1 section 6(d).

The same step downloads the source packages for the exact versions bundled
and attaches them to the GitHub release as
`kaos-reactor-<tag>-<platform>-third-party-sources.tar`. They are the Ubuntu
source packages (`apt-get source`), the MSYS2 source packages
(repo.msys2.org/mingw/sources), the Qt module sources (download.qt.io), the
FFmpeg release and qt5 provisioning scripts that build the FFmpeg shipped
with Qt, the ICU release, and the AppImage runtime with the libfuse and
squashfuse releases it builds, and the Eigen revision compiled into ONNX
Runtime. The kaos-reactor source is the release's
"Source code" archive.

The tinyobjloader header is vendored in
`third_party/MaterialXRender/External/TinyObjLoader/` (from MaterialX v1.39.6,
identical to the MaterialX package), because Ubuntu and MSYS2 have no
MaterialX package.

Remaining gaps:

- The v0.0.3 and earlier packages have no license texts and no source assets.
- An MSYS2 package that installs no license file gets only its declared
  license (`PACKAGE-INFO.txt`) and the common texts; the build log warns about
  each one.

## Linked by kaos-reactor

| Component | Used for | License | Linking | Source |
|---|---|---|---|---|
| Qt 6 Core, Gui (incl. QRhi), Widgets, Concurrent | UI, rendering | LGPL-3.0-only, GPL-2.0-only, GPL-3.0-only or commercial | shared libraries | [Qt licensing](https://doc.qt.io/qt-6/licensing.html), SPDX headers in [qtbase](https://github.com/qt/qtbase) |
| Qt 6 Multimedia (+ `ffmpegmediaplugin`) | video playback (`QMediaPlayer`, `QVideoSink`) | LGPL-3.0-only, GPL-2.0-only, GPL-3.0-only or commercial | shared library and plugin | [Qt Multimedia](https://doc.qt.io/qt-6/qtmultimedia-index.html) |
| FFmpeg (libavcodec, libavformat, libavutil, libswscale, libswresample) | video export, clip audio | LGPL-2.1-or-later; GPL when built with `--enable-gpl` (see GPL components) | shared libraries | [ffmpeg.org/legal.html](https://ffmpeg.org/legal.html) |
| FFTW 3 (single precision) | audio analysis FFT | GPL-2.0-or-later (see GPL components) | shared library | [FFTW FAQ](https://www.fftw.org/faq/section1.html) |
| libsndfile | audio file decoding | LGPL-2.1-or-later | shared library | [libsndfile](https://github.com/libsndfile/libsndfile/blob/master/COPYING) |
| nlohmann/json | JSON parsing (header-only) | MIT | compiled in | [nlohmann/json](https://github.com/nlohmann/json/blob/develop/LICENSE.MIT) |
| tinygltf (`third_party/tiny_gltf.h`) | glTF loading (header-only; built without its bundled stb_image or json) | MIT | compiled in | [syoyo/tinygltf](https://github.com/syoyo/tinygltf/blob/release/LICENSE) |
| tinyobjloader (`third_party/MaterialXRender/External/TinyObjLoader`, from MaterialX v1.39.6) | OBJ loading (header-only) | MIT; MaterialX itself is Apache-2.0 | compiled in | [tinyobjloader](https://github.com/tinyobjloader/tinyobjloader/blob/release/LICENSE), [MaterialX](https://github.com/AcademySoftwareFoundation/MaterialX/blob/main/LICENSE) |
| GCC runtime (libstdc++, libgcc) | C++ runtime | GPL-3.0 with the GCC Runtime Library Exception | shared library | [GCC exception](https://www.gnu.org/licenses/gcc-exception-3.1.html) |
| MinGW-w64 winpthreads (Windows) | threads | MIT and BSD-style | shared library | [mingw-w64](https://www.mingw-w64.org/) |
| Qt 6 Network | downloading the Model Depth model | LGPL-3.0-only, GPL-2.0-only, GPL-3.0-only or commercial | shared library | [qtbase](https://github.com/qt/qtbase) |
| Liberation Mono 2.x (`third_party/fonts/LiberationMono-Regular.ttf`) | HUD text | SIL Open Font License 1.1 (`third_party/fonts/LICENSE-LiberationMono.txt`) | compiled in (Qt resource), unmodified | [liberationfonts](https://github.com/liberationfonts/liberation-fonts) |
| ONNX Runtime 1.32.0, CPU-only release (Microsoft) | Model Depth | MIT; compiles in third-party code listed in its `ThirdPartyNotices.txt`, including Eigen (MPL-2.0) | shared library, loaded at run time (`dlopen` / `LoadLibrary`), not linked; installed as `lib/kaos-reactor/libonnxruntime.so.1` or `onnxruntime.dll` | [microsoft/onnxruntime v1.32.0](https://github.com/microsoft/onnxruntime/releases/tag/v1.32.0), `packaging/licenses/onnxruntime/` |

The source tree does not use jsoncpp, assimp, minimp3 or dr_libs.

### Added on unmerged branches

| Component | Branch | Used for | License | Source |
|---|---|---|---|---|
| zlib | `kwehage-gaussian-splats` | reading gzip-compressed `.spz` splat scenes | zlib License (no notice needed in binaries; the notice must stay in source copies) | [zlib.net/zlib_license.html](https://zlib.net/zlib_license.html) |
| Zstandard (libzstd), if `.spz` version 4 support is added | `kwehage-gaussian-splats` (planned) | zstd-compressed `.spz` version 4 | BSD-3-Clause or GPL-2.0-only, used under BSD-3-Clause (the BSD text must accompany binaries) | [facebook/zstd LICENSE](https://github.com/facebook/zstd/blob/dev/LICENSE) |

`kwehage-effects-dec23` (PR #1, already merged into main) adds no new
dependencies. `kwehage-datamosh-and-masks` adds the Liberation Mono font, and
`kwehage-model-depth` adds Qt Network, ONNX Runtime and the Model Depth model
(rows above, and Model Depth below).

## Model Depth: ONNX Runtime, GPU runtimes and the model

**ONNX Runtime (bundled, CPU only).** Microsoft's prebuilt CPU release,
downloaded by the meson wrap `subprojects/onnxruntime-linux.wrap` or
`onnxruntime-windows.wrap` (pinned version and sha256), is installed with
kaos-reactor. kaos-reactor uses only its C API headers at build time and opens
the library at run time. `packaging/compliance.sh` records it in
`MANIFEST.tsv` as `prebuilt`, copies its `LICENSE` and `ThirdPartyNotices.txt`
(kept in `packaging/licenses/onnxruntime/`) into
`licenses/packages/onnxruntime/`, and adds the Eigen source that ONNX Runtime
pins in `cmake/deps.txt` to the third-party sources archive (Eigen is MPL-2.0,
which requires its source to be available with the binary; MPL-2.0 is
compatible with the GPL). Its `onnxruntime_providers_shared` library is not
shipped: only GPU providers use it.

**GPU runtimes (never shipped).** NVIDIA's CUDA, cuDNN and TensorRT libraries
and Microsoft's DirectML are proprietary, and ONNX Runtime's GPU providers
(`onnxruntime_providers_cuda`, `_tensorrt`, the DirectML build) depend on them.
None of them is in a kaos-reactor package: users install them (README, GPU
depth), and kaos-reactor loads them if present. `packaging/compliance.sh` fails
the release if any CUDA, cuDNN, TensorRT, NCCL, DirectML or
`onnxruntime_providers_*` library is in the package, and release builds use
`-Ddepth_gpu=none` and `--force-fallback-for=libonnxruntime`. The
`-Ddepth_gpu=cuda` development option downloads Microsoft's CUDA release of ONNX
Runtime as a subproject and never installs it.

**The model (downloaded by the user, never shipped).**
[Depth Anything V2 Small](https://github.com/DepthAnything/Depth-Anything-V2),
Copyright (c) 2024 the Depth Anything authors, Apache-2.0, in the ONNX export by
the Hugging Face onnx-community
([onnx-community/depth-anything-v2-small](https://huggingface.co/onnx-community/depth-anything-v2-small),
revision `4472b7362082ad9968fee890ca0f1e5aca36b93d`, `onnx/model.onnx`,
sha256 `afb6a5c28f3b6bf1618c6e43f02073ef9dfdc70e937502d51603e57b0a1df10c`,
marked Apache-2.0 with `base_model: depth-anything/Depth-Anything-V2-Small`).
kaos-reactor shows the Apache-2.0 notice before downloading it into the user's
cache and refuses any other file. Depth Anything V2 Base, Large and Giant are
CC-BY-NC-4.0 (non-commercial), which is incompatible with distribution under
the GPL, and are refused by name and by hash.

## Bundled indirectly in the release packages

These come in as dependencies of Qt, libsndfile or FFmpeg. linuxdeploy copies
them into the AppImage, and `windeployqt6` plus the `ldd` step of the release
workflow copy them into the Windows zip.

| Component | License |
|---|---|
| libFLAC, libogg, libvorbis, libvorbisenc, libopus (libsndfile codecs) | BSD-3-Clause |
| libmpg123, libmp3lame (libsndfile MP3) | LGPL-2.1-or-later, LGPL-2.0-or-later |
| Qt 6 DBus, Network, OpenGL, Qml, Quick, Svg, XcbQpa and the Qt plugins | LGPL-3.0-only (or GPL / commercial) |
| Qt FFmpeg stubs (`libQt6FFmpegStub-*`) | LGPL-3.0-only (or GPL / commercial) |
| GLib, GIO, GObject, libintl, libiconv, libpulse, libsystemd, libgcrypt, libmount, libblkid, libasyncns, libapparmor, keyutils | LGPL-2.1-or-later (libapparmor LGPL-2.1) |
| FreeType | FreeType License (FTL) or GPL-2.0; the FTL requires a credit in the documentation |
| HarfBuzz, graphite2 | MIT-style; graphite2 LGPL-2.1-or-later, MPL-2.0 or GPL-2.0-or-later |
| ICU | Unicode License v3 |
| zlib, libpng, bzip2, zstd, brotli, PCRE2, double-conversion, md4c, libb2, lz4, liblzma, libffi | permissive (zlib, libpng, bzip2, BSD, MIT, CC0) |
| libdbus | AFL-2.1 or GPL-2.0-or-later |
| X11 and xcb libraries, libxkbcommon | MIT/X11 |
| MIT Kerberos (libkrb5, libgssapi_krb5, libk5crypto) | MIT-style |
| libselinux, libcap, libbsd, libmd | public domain, BSD-style |
| `D3Dcompiler_47.dll` (Windows) | Microsoft redistributable, copied by `windeployqt6` |

The Windows zip also contains the GPL FFmpeg described under GPL components.

## Build tools (not shipped)

| Tool | License | Note |
|---|---|---|
| `qsb` (Qt Shader Tools) | GPL-3.0-only with Qt GPL Exception 1.0, or commercial | Compiles the GLSL in `shaders/` into `.qsb` bundles. The exception covers the tool's output. ([Qt Shader Tools](https://doc.qt.io/qt-6/qtshadertools-index.html), [qsb.cpp](https://github.com/qt/qtshadertools/blob/dev/tools/qsb/qsb.cpp), [exception text](https://github.com/qt/qtbase/blob/dev/LICENSES/Qt-GPL-exception-1.0.txt)). kaos-reactor does not link the Shader Tools runtime library; `QShader` and `QRhi` are part of Qt Gui. |
| `moc`, `rcc` (Qt Base) | GPL-3.0-only with Qt GPL Exception 1.0, or commercial | Same exception for the generated code. |
| glslang, SPIRV-Cross (inside `qsb`) | BSD-3-Clause, Apache-2.0, MIT, GPL-3.0-or-later with the Bison exception | [Licenses used in Qt](https://doc.qt.io/qt-6/licenses-used-in-qt.html) |
| meson, ninja | Apache-2.0 | |
| linuxdeploy, linuxdeploy-plugin-qt | MIT | |

## Obligations of the LGPL components

For LGPL libraries such as Qt, libsndfile and an LGPL FFmpeg, the packages
must, among other things:

- link them dynamically, or otherwise let the user relink kaos-reactor against
  a modified version (LGPL-3.0 section 4(d); LGPL-2.1 section 6);
- include a copy of the LGPL and the GPL with the binaries (LGPL-3.0 section 4(b));
- give a prominent notice that the library is used and is covered by the LGPL
  (LGPL-3.0 section 4(a));
- provide, or offer, the corresponding source of the library as shipped, including
  any modifications (LGPL-3.0 section 4(d) and GPL-3.0 section 6). FFmpeg's checklist
  also asks for the configure line, a mention in the About box, and no ban on
  reverse engineering ([ffmpeg.org/legal.html](https://ffmpeg.org/legal.html)).

kaos-reactor links all of these dynamically. The v0.0.3 packages contain no
license texts and no source offer; later releases ship both (see above).

License texts: [LGPL-3.0](https://www.gnu.org/licenses/lgpl-3.0.txt),
[LGPL-2.1](https://www.gnu.org/licenses/old-licenses/lgpl-2.1.txt),
[GPL-3.0](https://www.gnu.org/licenses/gpl-3.0.txt),
[GPL-2.0](https://www.gnu.org/licenses/old-licenses/gpl-2.0.txt).

H.264 and AAC encoding can also be subject to patent licenses (for example the
Via LA AVC/H.264 pool), which are separate from the copyright licenses above.

## MIT license texts

### tinygltf

```
The MIT License (MIT)

Copyright (c) 2015 - Present Syoyo Fujita, Aurélien Chatelain and many
contributors.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

### tinyobjloader

```
The MIT License (MIT)

Copyright (c) 2012-2018 Syoyo Fujita and many contributors.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

### nlohmann/json

```
MIT License

Copyright (c) 2013-2025 Niels Lohmann

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
