# kaos::reactor

kaos::reactor turns your music and a single still image into a
music-reactive video — perfect for creating an eye-catching visual to accompany
your track when publishing to social media. Unlike complicated general-purpose video editing
software, kaos::reactor keeps it simple. There's no timeline to assemble and no animation to 
keyframe: simply drag and drop an audio file and an image into the application, enable a 
combination of GPU-accelerated audio-reactive image processing effects, preview the result 
instantly with the playback scrubber, then export a ready-to-post MP4. Audio analysis and 
rendering run locally and in real time. Switch on feedback for several effects at once and 
they start reading from each other's output frame to frame, compounding into rich, chaotic, 
ever-evolving patterns — one of the most distinctive and fun things to explore in kaos::reactor.

kaos::reactor is completely free. Use it without restriction for as long as you like.
If you find it useful and want to support development, you can buy me a coffee at the
link below, or file bug reports and feature requests on the
[GitHub issues page](https://github.com/kwehage/kaos-reactor/issues).

[![Buy Me A Coffee](https://img.buymeacoffee.com/button-api/?text=Buy%20me%20a%20coffee&emoji=%E2%98%95&slug=kwehage&button_colour=FFDD00&font_colour=000000&font_family=Cookie&outline_colour=000000&coffee_colour=ffffff)](https://www.buymeacoffee.com/kwehage)

![kaos::reactor](doc/kaos_reactor.png)

---

## Table of Contents

- [How it works](#how-it-works)
- [Effects](#effects)
  - [UV warp effects](#uv-warp-effects)
  - [Colour effects](#colour-effects)
  - [Glow, texture, and atmosphere](#glow-texture-and-atmosphere)
  - [Gaussian Splats](#gaussian-splats)
  - [Cinematic Zoom](#cinematic-zoom)
- [Export](#export)
- [Prerequisites](#prerequisites)
  - [Arch Linux](#arch-linux)
  - [Ubuntu / Debian (24.04+)](#ubuntu--debian-2404)
  - [Fedora](#fedora)
- [Download](#download)
  - [Linux (AppImage)](#linux-appimage)
  - [Windows](#windows)
- [Build](#build)
- [Run](#run)
- [Supported formats](#supported-formats)

---

## How it works

kaos::reactor analyzes the audio offline before playback begins. It runs a 2048-point FFT at 60 fps hops and extracts per-frame features — RMS energy, bass / mid / treble band energy, spectral centroid, spectral flux, beat events, and onset events. Those features are packed into a GPU uniform buffer each frame and drive a Vulkan fragment shader that applies effects in real time to the source image.

The timeline scrubber lets you preview any moment of the audio-visual sync before committing to an export. Export pipes raw RGBA frames to ffmpeg via stdin, muxing the original audio into the final MP4.

---

## Effects

All effects are off by default. Enable any combination with the checkboxes in the right panel.

Each enabled effect exposes two sliders:

- **Intensity** — how strongly the effect reacts to the audio.
- **Feedback** — controls what the effect reads as its source. At 0 it reads the base image; at 1 it reads the output of the previous rendered frame; in between it blends the two. Setting feedback above 0 causes an effect to feed back on its own output across frames, producing accumulation and self-reinforcing loops. UV warp effects with feedback zoom or distort the previous frame rather than the source image, which creates infinite tunnel and liquid-metal effects. Colour and texture effects with feedback apply to the previous frame's colours, which causes saturation, brightness, glows, and similar effects to accumulate over time.

The **Trails** effect is complementary to per-effect feedback: rather than changing what an effect reads, Trails blends the final rendered output with the previous frame using an audio-reactive decay — trails fade faster when the audio is louder. This prevents runaway accumulation and gives the feedback loop a natural rhythm. Trails and per-effect feedback can be combined freely.

### UV warp effects

These distort the sampling coordinates before the image is read. The **Warp Scale** slider at the top of the effects panel is a global frequency multiplier that applies to Wave Warp, Displacement Warp, Perlin Warp, and Polar Warp simultaneously — higher values produce finer, more textural distortion.

| Effect | What it reacts to |
|---|---|
| **Wave Warp** | Sinusoidal UV distortion driven by bass |
| **Displacement Warp** | Independent X/Y sinusoidal displacement driven by bass |
| **Perlin Warp** | Smooth noise-field distortion driven by mids |
| **Barrel Lens** | Radial lens distortion — bass pushes edges outward |
| **Ripple** | Radial sine waves emanating from center, driven by bass |
| **Polar Warp** | Converts to polar coordinates and perturbs radius by angle, driven by mids |
| **Kaleidoscope** | Folds the frame into 6 mirrored segments; rotation speed scales with intensity |
| **Pixelate** | UV quantization — bass pulses the block size |
| **Zoom Pulse** | Radial zoom driven by RMS and beat events |

### Colour effects

| Effect | What it reacts to |
|---|---|
| **Hue Shift** | Rotates image hue based on spectral centroid |
| **Saturation** | Pumps colour saturation with RMS |
| **Brightness** | Flashes luminance on beats, scales with RMS |
| **Posterize** | Quantizes colours to fewer levels on high spectral flux |
| **Solarize** | Inverts pixels above an RMS-driven brightness threshold (Sabattier effect) |
| **Duotone** | Remaps the image to two complementary hues derived from spectral centroid — the palette shifts with frequency content |
| **Channel Swap** | Rotates R→G→B colour channels on beat and onset events |

### Glow, texture, and atmosphere

| Effect | What it reacts to |
|---|---|
| **Glow** | Multi-sample bloom driven by RMS |
| **Edge Glow** | Sobel edge detection — edges expand and brighten with bass and beats |
| **Emboss** | Directional relief highlight driven by treble; angle rotates slowly over time |
| **Erode / Dilate** | Morphological effect — loud audio dilates (grows) bright regions, quiet audio erodes (shrinks) them |
| **Scanlines** | Horizontal darkening bands; depth pulses with bass |
| **Vignette** | Edge darkening that pulses with RMS |
| **Chroma Split** | Radial R/B channel separation driven by treble and onsets |
| **Film Grain** | Temporal noise scaled by spectral flux |
| **Glitch** | Row-shift chromatic aberration on beats and onsets |
| **Pixel Melt** | Pixelates the image, then smears random blocks down the screen; smears run faster with loudness and beats |
| **Edge Bleed** | Edges in the image run down the screen like wet paint; runs flow faster with loudness and beats |

> **Note:** Glitch and Chroma Split share the texture sampling stage. When both are enabled, Glitch takes priority since it already includes its own channel split.

### Stained Glass

Turns the finished picture into a window lit from behind (at the end of the Color list in **2D EFFECTS**). A lamp behind the picture shines through its light areas, dark areas block it like leading, and the coloured beams carry on into smoke in front of the picture. It works in 2D and both 3D render modes, and is included in exports.

Drag it to choose where it sits in the effect order: effects above it change the window the light shines through, effects below it change the lit picture, beams and smoke. It can also be dragged into the Warps list, so warps below it bend the beams. It starts out last.

- **Light** — directional (parallel, like the sun) or spot. Set its position, pan, tilt, cone, softness, colour and brightness. **Music** sets how far loudness and beats drive the brightness.
- **Glass** — **Threshold** is how light an area must be to let light through, **Tint** how strongly the picture colours the beams, **Backlight** how much the picture is lit only from behind.
- **Smoke** — a simulated gas: hot smoke pours in below the frame, rises, curls, cools and thins out, and casts shadows down the beams. Set its colour, density, rise, turbulence, fade and wind, plus an even **Haze**. **Music** sets how far bass, loudness, highs and beats push it around.

It works best with pictures that have strong light and dark areas; the Voronoi effect with **Edge** turned up makes any picture look leaded.

### Amp Shake

Films the picture with a camera that the music rattles, like a phone next to a very loud amp (at the end of the Color list in **2D EFFECTS**). It follows the song's actual low-frequency waveform rather than a beat or loudness level. The picture is exposed row by row from the top, so a low note bends it into waves instead of just moving it, and each row blurs along the path it took. It needs a song loaded, works in 2D and both 3D render modes, and is included in exports.

Like Stained Glass, it can be dragged anywhere in Color or Warps: effects above it are shaken, effects below it are applied to the shaken picture.

- **Intensity** — how far the loudest notes throw the picture.
- **Ripple** — 0 shakes the picture as one solid piece; higher bends it into more, tighter waves.
- **Blur** — motion blur along the shake.
- **Angle** — direction of the shake: 0 is sideways, 90 up and down.
- **Resonance** — 0 follows all of the low end; higher makes the camera ring on certain notes and hold still on others.

### Watercolor

Repaints the picture or video in watercolor (in the Color list in **2D EFFECTS**). Each frame is simplified into washes that seed wet paint, which then keeps flowing and bleeding; bass stirs it, and beats drop water and color into it. Works in 2D and both 3D render modes, and is included in exports. Drag it anywhere in Color or Warps: it paints everything above it.

- **Brush** — size of the washes.
- **Wetness** — how far paint flows and bleeds.
- **Follow** — how quickly the paint catches up with the picture. Raise it for fast video.
- **Blooms** — spots of the picture's own colors that burst open on beats.
- **Edges**, **Paper**, **Pigment** — dried rims, paper texture, strength of the paint.
- **Coverage** — how much of the paper is painted. Automate it from 0 to 100 to have the picture paint itself in.
- **Music** — how much the song drives it.

### Branches (particle effect)

**3D ASSETS → Load Particle Effect → Branches** grows a tree out of points of light (shown in the 3D render modes). Tips feel their way forward, avoid space that is already taken, split and die; nothing follows a preset path. The music sets how fast they grow and how often they split, and beats throw the branches out into veils.

- **Growth**, **Branching** — speed of the tips, and how readily they split.
- **History** — seconds a branch stays before it fades.
- **Density**, **Tree Size**, **Size Min/Max** — points per branch, size of the tree and of the points. For a denser tree also raise the particle budget.
- **Displace**, **Detail** — how far, and how finely, the music pulls branches apart.
- **Spread** — 0 grows in one direction (set by Rotation), 3.14 in all directions.
- **Music** — 0 grows steadily, 1 grows only with the music.

### Gaussian Splats

**3D ASSETS → Load Asset...** (or drag and drop) also opens Gaussian splat scenes: captured places and objects made of millions of soft, coloured ellipsoids, as trained with [3D Gaussian Splatting](https://repo-sam.inria.fr/fungraph/3d-gaussian-splatting/) (Kerbl et al., SIGGRAPH 2023). They show in both 3D render modes and in exports, depth-sorted on the GPU every frame and drawn together with the meshes, floor and particles. In the ray-traced mode they are drawn over the traced picture: they cast no shadows and show in no reflections.

| Format | What it holds |
|---|---|
| `.ply` | The output of 3DGS training: positions, scales, rotations, opacities and view-dependent colour (spherical harmonics up to degree 3) |
| `.ply` (compressed) | The SuperSplat / PlayCanvas layout: the same data quantised in chunks of 256 splats, about four times smaller |
| `.splat` | The compact web format (antimatter15): colour without view dependence |
| `.spz` | Niantic's compressed format, about ten times smaller than `.ply`: versions 1–3 (gzip) and version 4 (zstd); degree 4 spherical harmonics are dropped to degree 3 |

`.spz` files are stored y-up, so they load without the upside-down turn that `.ply` and `.splat` files get. Reading `.spz` uses the system [zlib](https://zlib.net/) (zlib licence) for versions 1–3 and [Zstandard](https://facebook.github.io/zstd/) (`libzstd`, used under its BSD licence option) for version 4, both found by meson.

Each scene is centred on its middle and scaled to a few units across when it loads, and turned upright (most captures are stored upside down); the Position, Rotation and Scale sliders then place it. Below them, **SPLAT MUSIC** sets how the song moves it. All start at rest, so the scene looks as captured:

- **Scale Pulse** — the splats swell with the bass and on beats.
- **Opacity** — overall opacity. **Opacity React** fades quiet passages and fills in loud ones.
- **Breathing** — the spectrum pushes the scene outward in shells: low notes move the middle, high notes the edges.
- **Scatter** — beats throw the splats apart; they drift back between beats.
- **Color Shift** — the hue follows the brightness of the sound, and beats flash it brighter.

Scenes, their settings and the 3D camera are saved with the project. A scene of 2 million splats adds about 6 ms per 1080p frame on an RTX 5060 Ti.

### Cinematic Zoom

A separate camera-movement effect that runs independently of the audio-reactive effects and the manual pan/zoom controls. It animates purely over the length of the clip — no audio reactivity.

Enable the **Cinematic Zoom** checkbox to reveal two controls:

- **Frame picker** — a grid showing the export frame aspect ratio. Click or drag anywhere inside it to place a crosshair marking the target center point. At the start of the clip the view is exactly where you set it with the mouse; by the end it has smoothly zoomed in and panned so the selected point is centered.
- **Zoom slider** — controls how much magnification is added by the final frame. 0 = pan only (no zoom), 50 = 1.5× zoom, 100 = 2.0× zoom.

The cinematic transform is applied before the interactive pan/zoom, so the two systems remain fully independent and can be used together.

---

## Export

Set the resolution, frame rate, quality, and audio bitrate in the right panel before exporting. Export is available from **File → Export Video…** and produces an H.264 MP4 with AAC audio via ffmpeg.

| Setting | Options |
|---|---|
| Resolution | 720p · 1080p · 2K · 4K · Square 1080 · Portrait 1080 · Vertical 1080×1920 |
| Frame rate | 24 · 30 · 60 fps |
| Quality | High (CRF 18) · Medium (CRF 23) · Low (CRF 28) |
| Audio bitrate | 192k · 128k · 96k |

Effects fade in and out over the first and last 0.5 seconds of the export to mask spectral features produced by zero-padded FFT windows at the audio boundaries.

---

## Prerequisites

### Arch Linux

```bash
sudo pacman -S meson ninja qt6-base vulkan-headers vulkan-icd-loader \
               shaderc libsndfile fftw ffmpeg zlib zstd
```

For NVIDIA GPUs, also install `nvidia-utils`. If the driver was updated recently, reboot before running — a kernel/userspace version mismatch causes Vulkan to silently find no physical device (`nvidia-smi` will report the mismatch).

### Ubuntu / Debian (24.04+)

Ubuntu 24.04 ships Qt 6.4.2, which is too old (Qt 6.6+ required for `QRhiWidget`). Install Qt 6.8 via [aqtinstall](https://github.com/miurahr/aqtinstall), then install the system dependencies:

```bash
pip install aqtinstall
aqt install-qt linux desktop 6.8.0 -m qtmultimedia qtshadertools
export PATH="$HOME/Qt/6.8.0/gcc_64/bin:$PATH"
export CMAKE_PREFIX_PATH="$HOME/Qt/6.8.0/gcc_64"

sudo apt install meson ninja-build libvulkan-dev libsndfile1-dev libfftw3-dev ffmpeg zlib1g-dev libzstd-dev
```

### Fedora

```bash
sudo dnf install meson ninja-build qt6-qtbase-devel vulkan-headers \
                 vulkan-loader-devel libsndfile-devel fftw-devel ffmpeg zlib-devel libzstd-devel
```

---

## Download

Pre-built binaries are available on the [Releases](../../releases) page.

### Linux (AppImage)

Download `kaos-reactor-<version>-linux-x86_64.AppImage`, then:

```bash
chmod +x kaos-reactor-*-linux-x86_64.AppImage
./kaos-reactor-*-linux-x86_64.AppImage
```

No installation required. The AppImage is self-contained and runs on Ubuntu 24.04 and later (and compatible distros with glibc 2.39+).

### Windows

Download `kaos-reactor-<version>-windows-x86_64.zip`, extract the folder, and run `kaos_reactor.exe` inside it. No installer — all required DLLs are included in the zip.

Windows may show a SmartScreen warning ("Windows protected your PC") the first time you run an unsigned executable. Click **More info → Run anyway** to proceed.

---

## Build

```bash
git clone https://github.com/kwehage/kaos-reactor.git
cd kaos-reactor
meson setup builddir
meson compile -C builddir
```

The build compiles GLSL shaders to Qt shader bundles (`.qsb`) and embeds them into the binary as Qt resources. The resulting binary is self-contained and can be copied or installed anywhere without needing any shader files alongside it.

---

## Run

```bash
./builddir/kaos_reactor
```

Load audio and an image via **File → Open Audio / Open Image**, or drag and drop files directly onto the preview. Use the timeline scrubber to preview the sync, then export when ready.

| Option | Effect |
|---|---|
| `--audio`, `--image`, `--video` *path* | Load a song, picture or video at startup |
| `--project` *path* | Open a project |
| `--asset` *path* | Load a 3D asset or Gaussian splat scene |
| `--export` *path.mp4* | Export once everything has loaded, then quit |
| `--orbit` *degrees* | While exporting, turn the 3D camera about its target this many degrees per second |
| `--raster` | Rasterized instead of ray-traced shading |
| `--profile` | Print the GPU time of the 3D frame (and of the splat sort) every 120 frames |

### Trimming, fades and clip audio

Select an image or video under **IMAGES / VIDEO** in the right panel. Its settings apply to every clip of it on the timeline, and are saved with the project.

- **Trim Start** and **Trim End** cut footage off the beginning and end of a video (also in shuffle mode). Clips placed after it move along when the timeline is built from clip audio.
- **Fade In / Out** fade the picture from and to black, and the clip's own audio with it.
- **Use Clip Audio** plays the video's own audio wherever it sits on the timeline. Turn it on for several videos to play them in sequence. It replaces a loaded song, and the timeline becomes as long as its clips; loading a song switches back.
- **Add to End of Timeline** places the image or video after the last clip.

Drag clips on the media timeline to move them, or drag their edges to change how long they show. Right-click a clip to set an exact length.

---

## Supported formats

| Type | Formats |
|---|---|
| Audio | WAV · FLAC · MP3 · OGG · AIFF |
| Image | PNG · JPEG · BMP · TIFF |
| 3D | glTF · GLB · OBJ · Gaussian splats: PLY (plain or compressed) · SPLAT · SPZ |
| Export | MP4 (H.264 + AAC, via ffmpeg) |
