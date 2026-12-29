# kaos::reactor

kaos::reactor produces a music-reactive video from a song and a set of images or videos. The
pictures are arranged on a timeline and processed by a reorderable chain of audio-reactive GPU
effects; the result is previewed in real time and exported as an MP4.

kaos::reactor is free and open source software, licensed under the GPL-3.0-or-later (see [License](#license)).
Development can be supported through the Buy Me a Coffee link below. Bug reports and feature
requests can be submitted on the [GitHub issues page](https://github.com/kwehage/kaos-reactor/issues).

[![Buy Me A Coffee](https://img.buymeacoffee.com/button-api/?text=Buy%20me%20a%20coffee&emoji=%E2%98%95&slug=kwehage&button_colour=FFDD00&font_colour=000000&font_family=Cookie&outline_colour=000000&coffee_colour=ffffff)](https://www.buymeacoffee.com/kwehage)

![kaos::reactor](doc/kaos_reactor.png)

---

## Table of Contents

- [How it works](#how-it-works)
- [Timeline and media](#timeline-and-media)
  - [Trimming, fades and clip audio](#trimming-fades-and-clip-audio)
  - [Shuffle](#shuffle)
- [Effects](#effects)
  - [Audio bands](#audio-bands)
  - [UV warp effects](#uv-warp-effects)
  - [Colour effects](#colour-effects)
  - [Glow, texture, and atmosphere](#glow-texture-and-atmosphere)
  - [Watercolor](#watercolor)
  - [Datamosh](#datamosh)
  - [Pixel Sort](#pixel-sort)
  - [Slit-Scan](#slit-scan)
  - [Stained Glass](#stained-glass)
  - [Amp Shake](#amp-shake)
  - [Depth of Field](#depth-of-field)
  - [Masks, gradient map and blending](#masks-gradient-map-and-blending)
  - [LUT](#lut)
  - [Layers](#layers)
  - [Model Depth](#model-depth)
  - [Depth effects](#depth-effects)
  - [GPU depth (optional)](#gpu-depth-optional)
  - [HUD](#hud)
  - [3D scenes](#3d-scenes)
  - [Particle effects](#particle-effects)
  - [Gaussian Splats](#gaussian-splats)
  - [Cinematic Zoom](#cinematic-zoom)
- [Preferences](#preferences)
- [Export](#export)
- [Projects](#projects)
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
- [License](#license)

---

## How it works

kaos::reactor analyzes the audio offline before playback begins. It runs a 2048-point FFT at 60 fps hops and measures eight sources per frame: five frequency bands (**Lows**, **Low-mids**, **Mids**, **High-mids**, **Highs**), the **Full** spectrum, its **Brightness** (spectral centroid) and its **Change** (spectral flux). Each source has a level and two kinds of events, detected by the same method for every source: **hits** (rapid rises of the source) and **accents** (hits far stronger than the surrounding hits, such as the return of the band after a pause). Each audio input of each effect selects a source and its level, hits or accents (see [Audio bands](#audio-bands)); the values are packed into a GPU uniform buffer each frame and drive the shaders that apply the effects in real time to the source image.

The timeline scrubber previews any point of the synchronized output before export. Export renders each frame on the GPU, reads it back, and encodes it with the FFmpeg libraries linked into kaos-reactor: libswscale converts the frame to YUV, libavcodec encodes it to H.264 and the soundtrack to AAC (resampled by libswresample), and libavformat writes both to the MP4 file. No separate ffmpeg program is run.

---

## Timeline and media

**File → Open Audio** and **File → Open Image** (or **Open Video**), or drag and drop onto the preview, load the song and the pictures. Each picture or video is added to **IMAGES / VIDEO** in the right panel and placed as a clip on the media timeline below the preview. Clips are moved by dragging, and their duration is changed by dragging their edges; right-clicking a clip sets an exact length. The timeline scrubber previews any point of the output before export.

### Trimming, fades and clip audio

Selecting an image or video under **IMAGES / VIDEO** in the right panel shows its settings. They apply to every clip of it on the timeline, and are saved with the project.

- **Trim Start** and **Trim End** cut footage off the beginning and end of a video (also in shuffle mode). When the timeline is built from clip audio, the clips after it shift accordingly.
- **Fade In / Out** fade the picture from and to black, and the clip's own audio with it.
- **Use Clip Audio** plays the video's own audio wherever it sits on the timeline. Enabled for several videos, it plays them in sequence. It replaces a loaded song, and the timeline becomes as long as its clips; loading a song switches back.
- **Add to End of Timeline** places the image or video after the last clip.

### Shuffle

**SHUFFLE → Enable shuffle** suspends the media timeline and jumps between the staged images and videos with the music: on each **Switch On** hit, or after a time without one. **Random** selects a random item; otherwise the items play in the order listed, looping.

- **Sensitivity** — how readily the music triggers a jump: a **Switch On** hit, or the **Switch Level** input (the Change level by default) rising past a threshold that higher values lower. At 0 the music never triggers a jump.
- **Min Time** — the longest time an item is shown without a hit, from 0.01 to 8 seconds (at 100, only hits cause a jump).
- **Start Offset** — where a video starts: at 100 anywhere in it, at 0 from its beginning. A video that reaches its end before the next jump moves on to the next item.
- **Speed Rand** — a random playback speed for each clip, from 0.25× to 4×; **Speed Link** ties the speed to the loudness of the music.
- **Glitch** — brief inserts of a random moment elsewhere in the same video; **Glitch Len** caps their length (40 ms to 1 s) and **Glitch Link** ties how often they occur to the loudness of the music.

---

## Effects

All examples below are produced from the same photograph, shown here without effects. Each example is a single frame of a short export with a song, taken at a point where the effect is clearly visible:

<img src="doc/effects/original.jpg" width="320" alt="original">

All effects are off by default, work in 2D and both 3D render modes, and are included in exports. Any combination is enabled with the checkboxes under **2D EFFECTS** in the right panel. The effects are arranged in two lists: **Warps**, which change the coordinates at which the picture is sampled, and **Color**, which change the sampled colours. Within each list the effects run from top to bottom; dragging an effect changes its position. Trails is the exception: it always applies after the whole chain, wherever it is listed.

Each enabled effect has an **Intensity** slider and, except Trails, a **Feedback** slider, in addition to its own controls, its audio inputs and its Mask row. Each slider has an **Auto** checkbox, which opens an automation lane for it on the timeline.

- **Intensity** — the strength of the effect's response to the audio.
- **Feedback** — mixes the previous rendered frame into the effect. At 0 the effect uses only the current picture; at 1 only the previous frame; intermediate values blend the two. Above 0 the effect operates on its own output from earlier frames, so its result accumulates over time.
  - **Warps** share one input: the picture is sampled once, as a blend of the current picture and the previous frame weighted by the highest Feedback among the enabled warps. Warps with feedback therefore distort the previous frame, and the distortion compounds from frame to frame.
  - **Colour and texture effects** blend their input with the previous frame, so saturation, brightness, glows and similar effects accumulate over time. Bad TV, Hypnosis, Hypno Rings, Checker Tunnel, Pixel Melt and Edge Bleed blend their output with the previous frame instead.

The **Trails** effect complements per-effect feedback: instead of changing the input of an effect, Trails blends the output of the whole effect chain with the previous frame using an audio-reactive decay, and the trails fade faster when the audio is louder. The decay limits accumulation and ties the decay rate of the feedback to the music. Trails and per-effect feedback can be combined freely.

### Audio bands

**Levels, hits and accents.** Sixty times a second, kaos::reactor measures eight sources: five frequency bands (**Lows**, **Low-mids**, **Mids**, **High-mids**, **Highs**), the **Full** signal, its **Brightness** and its **Change**. Each source provides a continuously varying **level** and two kinds of events, **hits** and **accents**. In musical terms, Lows follows the kick drum and the bass, Mids the voice and most instruments, and Highs the cymbals and the high-frequency content; Full is the whole signal; Brightness rises when the spectral balance shifts toward high frequencies, independently of loudness; and Change rises at the onset of any new sound, including quiet ones, so its hits are frequent.

- **Levels.** The level of a band is the energy of the song between the band's edges, from a 2048-point spectrum (the square root of the summed power, so that it follows loudness). The Full level is the loudness of the whole signal, Brightness is the spectral centroid (the amplitude-weighted mean frequency), and Change is the spectral flux (the increase of the spectrum since the previous frame). Each source is then normalized by its maximum over the song, so every level runs from 0 to 1. A level is therefore relative to the same source over the song, not to the other bands: a quiet hi-hat track still reaches 1 in Highs at its loudest point.
- **Hits.** For each band, the song is band-pass filtered between the band's edges and an envelope follower tracks it (2 ms attack, 50 ms release). The **rise** is the increase of the envelope, in log level, over the last 1/30 second. A hit is a peak of the rise (the largest within two frames either side) that is at least the **Hit level** share of the strongest rise within 0.66 seconds either side of it and at least 0.06 in log level, comes at least the **Hit gap** after the previous hit, and occurs while the band is not silent (above 3% of its loudest). Brightness and Change find their hits from the rise of their own level. Each hit also has a **strength**, relative to the source's typical strong hit (the 90th percentile), which some effects use to scale their response.
- **Accents.** An accent is a rise far above the rises around it (more than 1.5 standard deviations above their mean within 0.33 seconds either side, plus a margin, while the band is above 1% of its loudest), at least a quarter of a second after the last accent: typically the return of a band after a pause, or the first hit of a drop. Accents have no settings.

**Audio Bands settings.** **Edit → Preferences → Audio Bands** contains a table with one row per source:

| Column | Range | Description |
|---|---|---|
| **From** | 10–22000 Hz | The lower edge of a band, which is also the upper edge of the band below it. **Top of Highs**, under the table, is the upper edge of Highs. The edges always stay in order, at least 10 Hz apart. Full hits are detected over the whole range from the lower edge of Lows to the top of Highs, while the Full level is the loudness of the unfiltered signal; Brightness and Change have no edges. |
| **Hit gap** | 10–2000 ms | The shortest time between two hits of the source. A longer gap suppresses hits that follow too closely, for example the second stroke of a flam or a fast hi-hat pattern. |
| **Hit level** | 5–100% | The minimum rise, as a share of the strongest rise within 0.66 seconds either side, that counts as a hit. Lower values detect more hits, including quiet notes; higher values retain only the strongest. |

The defaults are:

| Source | From | Hit gap | Hit level |
|---|---|---|---|
| Lows | 20 Hz | 66 ms | 45% |
| Low-mids | 150 Hz | 66 ms | 45% |
| Mids | 500 Hz | 66 ms | 45% |
| High-mids | 2000 Hz | 66 ms | 45% |
| Highs | 6000 Hz (top 20000 Hz) | 66 ms | 45% |
| Full | — | 250 ms | 45% |
| Brightness | — | 66 ms | 45% |
| Change | — | 50 ms | 10% |

The settings belong to the open project and are saved with it. After an edit, the song is analysed again once the settings have remained unchanged for 0.6 seconds, and all effects use the new levels and hits immediately.

**Common adjustments.**

- To isolate the kick drum, the **From** of Low-mids is set just above the kick (often 100–120 Hz), so that Lows contains only the kick and the bass guitar falls into Low-mids.
- For an effect that follows the snare drum, Mids or High-mids hits are used, whichever band contains the snare's attack in the mix, and the band's **Hit gap** is raised so that ghost notes are not counted.
- For one hit per beat, the **Hit gap** of the source is set slightly below the beat interval (for example 400 ms at 120 BPM, where beats are 500 ms apart).
- An effect that reacts too often requires a higher **Hit level**; an effect that misses quiet passages requires a lower one.
- In dense music such as metal, Full hits occur at irregular positions; Lows or Low-mids hits follow the drums more closely.

**Rotation and flow speed.** Under the table, **Pace** (the Full level by default) and **Push** (Full hits) select the sources that accelerate every rotation and flow: Hypnosis, Hypno Rings, Checker Tunnel, Pixel Melt, Edge Bleed, Depth Parallax, mask flow, the gradient cycle and layer spin. As with effect inputs, either can be assigned another source.

**Audio inputs.** Every effect lists its audio inputs under **Audio** in its panel: for each, a **source**, its **Level**, **Hit** or **Accent**, and an amount (0–200%); event inputs have no amount. A Level input supplies the level multiplied by the amount. A Hit or Accent input supplies a pulse of the amount that decays after each event (with a time constant of about 0.12 s for most inputs, or the effect's own **Hit Decay** or **Pulse Decay** slider in Bad TV, Hypnosis, Hypno Rings and Checker Tunnel), or a flash on the event's frame only, depending on the input; selecting Level for a pulse input makes the pulse follow the level instead. Event inputs (Datamosh's Start on, Strip Offset's Step, Pixel Sort's Break, the HUD's Count, ...) take hits or accents only, and can be **Off**.

The tables below name the default audio input of each effect; each can be changed in the effect's **Audio** rows.

### UV warp effects

These effects distort the sampling coordinates before the image is read. The **Warp Scale** slider at the top of the effects panel is a global frequency multiplier (0.1× to 4×) that applies to Wave Warp, Displacement Warp and Perlin Warp simultaneously; higher values produce finer distortion.

| Example | Effect | Description |
|---|---|---|
| <img src="doc/effects/wave-warp.jpg" width="200" alt="wave warp"> | **Wave Warp** | Sinusoidal UV distortion driven by lows |
| <img src="doc/effects/displacement-warp.jpg" width="200" alt="displacement warp"> | **Displacement Warp** | Independent X/Y sinusoidal displacement driven by lows |
| <img src="doc/effects/perlin-warp.jpg" width="200" alt="perlin warp"> | **Perlin Warp** | Smooth noise-field distortion driven by mids |
| <img src="doc/effects/barrel-lens.jpg" width="200" alt="barrel lens"> | **Barrel Lens** | Radial lens distortion; the lows push the edges outward |
| <img src="doc/effects/ripple.jpg" width="200" alt="ripple"> | **Ripple** | Radial sine waves emanating from center, driven by lows |
| <img src="doc/effects/polar-warp.jpg" width="200" alt="polar warp"> | **Polar Warp** | Converts to polar coordinates and perturbs radius by angle, driven by mids |
| <img src="doc/effects/kaleidoscope.jpg" width="200" alt="kaleidoscope"> | **Kaleidoscope** | Folds the frame into 6 mirrored segments; rotation speed scales with intensity |
| <img src="doc/effects/pixelate.jpg" width="200" alt="pixelate"> | **Pixelate** | UV quantization; the lows modulate the block size |
| <img src="doc/effects/zoom-pulse.jpg" width="200" alt="zoom pulse"> | **Zoom Pulse** | Radial zoom that follows the Full level and steps forward on Full hits |
| <img src="doc/effects/twist.jpg" width="200" alt="twist"> | **Twist** | Rotates the picture more the farther it lies from the centre, with the Full level, and twists further on Full hits |
| <img src="doc/effects/shatter.jpg" width="200" alt="shatter"> | **Shatter** | Cuts the frame into a grid of shards (more shards at higher Intensity) that separate gradually with the Full level and abruptly on hits |
| <img src="doc/effects/mirror.jpg" width="200" alt="mirror"> | **Mirror** | Reflects the picture across an axis through the centre; the axis turns with Brightness, and each hit blends the reflection in further |
| <img src="doc/effects/tunnel.jpg" width="200" alt="tunnel"> | **Tunnel** | Zooms toward the centre with the Full level, advances abruptly on hits, and turns with Brightness |
| <img src="doc/effects/strip-offset.jpg" width="200" alt="strip offset"> | **Strip Offset** | Cuts the frame into horizontal or vertical strips (**Strips**: 4 to 64); the strips are offset by Intensity, and on each hit some strips shift sideways; **React** scales the response to the hits and to the Lows level |
| <img src="doc/effects/depth-parallax.jpg" width="200" alt="depth parallax"> | **Depth Parallax** | A 2.5D camera move over the depth ([Depth effects](#depth-effects)) |

**Fractal warps** displace the picture along the shape of a fractal, so that its outline appears in the image. Each has **Intensity** (how far the picture is displaced), **Feedback** and **Scale** (how much of the fractal fills the frame).

| Example | Effect | Description |
|---|---|---|
| <img src="doc/effects/julia-set.jpg" width="200" alt="julia set"> | **Julia Set** | The Julia set of the constant set by **C Real** and **C Imag**; the constant moves along a circle with the Full level, so the shape changes with the music |
| <img src="doc/effects/burning-ship.jpg" width="200" alt="burning ship"> | **Burning Ship** | The Burning Ship fractal; the Full level zooms into it |
| <img src="doc/effects/newton-fractal.jpg" width="200" alt="newton fractal"> | **Newton Fractal** | The basins of Newton's method for the three cube roots of one, which displace the picture into a three-fold symmetric pattern; it responds to the music only through automation of its sliders |

### Colour effects

| Example | Effect | Description |
|---|---|---|
| <img src="doc/effects/hue-shift.jpg" width="200" alt="hue shift"> | **Hue Shift** | Rotates image hue with Brightness |
| <img src="doc/effects/saturation.jpg" width="200" alt="saturation"> | **Saturation** | Raises colour saturation with the Full level |
| <img src="doc/effects/brightness.jpg" width="200" alt="brightness"> | **Brightness** | Raises luminance briefly on Full hits and scales it with the Full level |
| <img src="doc/effects/posterize.jpg" width="200" alt="posterize"> | **Posterize** | Quantizes colours to fewer levels as Change rises |
| <img src="doc/effects/solarize.jpg" width="200" alt="solarize"> | **Solarize** | Inverts pixels above a brightness threshold that the Full level lowers (Sabattier effect) |
| <img src="doc/effects/duotone.jpg" width="200" alt="duotone"> | **Duotone** | Remaps the image to two complementary hues turned by Brightness, so the palette shifts with the frequency content |
| <img src="doc/effects/channel-swap.jpg" width="200" alt="channel swap"> | **Channel Swap** | Rotates R→G→B colour channels on Full and Change hits, and partially with the Full level |
| <img src="doc/effects/invert.jpg" width="200" alt="invert"> | **Invert** | Inverts the colours; **Intensity** mixes the inverted picture in |
| <img src="doc/effects/greyscale.jpg" width="200" alt="greyscale"> | **Greyscale** | Removes the colour; **Contrast** flattens (below 100) or strengthens (above 100) the grey tones |
| <img src="doc/effects/hypnosis.jpg" width="200" alt="hypnosis"> | **Hypnosis** | A spiral of **Arms**, wound as tightly as **Twist**, rotates over the picture and swirls it; the spiral's contrast rises on each Full hit, and the Lows level zooms the swirled picture slightly. **Bands** sets how dark the spiral is |
| <img src="doc/effects/hypno-rings.jpg" width="200" alt="hypno rings"> | **Hypno Rings** | Concentric **Rings**, each turning about its own off-centre axis (**Offset**), intersect as they turn; **Drift** moves the centre over time and **Seed** selects other axes. Full hits expand the rings. **Bands** sets how dark they are |
| <img src="doc/effects/checker-tunnel.jpg" width="200" alt="checker tunnel"> | **Checker Tunnel** | A checkerboard tunnel moves toward the viewer: **Segments** checks around it, **Depth** rows along it, **Twist** spirals them, **Curve** bends the tunnel and **Fog** darkens its far end. The walls bulge outward on Full hits and expand and contract with the Lows level. **Checks** sets how dark the checks are |

Hypnosis, Hypno Rings and Checker Tunnel also have a **Speed** that the music increases (**Pace** and **Push** in [Audio bands](#audio-bands)), a **Pulse** triggered by each Full hit, and a **Pulse Decay** for how long the pulse takes to fade (0.05 to 1 s).

### Glow, texture, and atmosphere

| Example | Effect | Description |
|---|---|---|
| <img src="doc/effects/glow.jpg" width="200" alt="glow"> | **Glow** | Multi-sample bloom driven by the Full level |
| <img src="doc/effects/edge-glow.jpg" width="200" alt="edge glow"> | **Edge Glow** | Edge detection from the brightness gradient; edges widen and brighten with the lows and hits |
| <img src="doc/effects/emboss.jpg" width="200" alt="emboss"> | **Emboss** | Directional relief highlight driven by highs; angle rotates slowly over time |
| <img src="doc/effects/erode-dilate.jpg" width="200" alt="erode dilate"> | **Erode / Dilate** | Morphological operation: loud audio dilates (grows) bright regions, quiet audio erodes (shrinks) them |
| <img src="doc/effects/scanlines.jpg" width="200" alt="scanlines"> | **Scanlines** | Horizontal darkening bands whose darkness follows the lows |
| <img src="doc/effects/vignette.jpg" width="200" alt="vignette"> | **Vignette** | Edge darkening that follows the Full level |
| <img src="doc/effects/chroma-split.jpg" width="200" alt="chroma split"> | **Chroma Split** | Radial R/B channel separation driven by highs and Change hits |
| <img src="doc/effects/film-grain.jpg" width="200" alt="film grain"> | **Film Grain** | Temporal noise scaled by Change |
| <img src="doc/effects/glitch.jpg" width="200" alt="glitch"> | **Glitch** | Row-shift chromatic aberration on hits and Change hits |
| <img src="doc/effects/pixel-melt.jpg" width="200" alt="pixel melt"> | **Pixel Melt** | Pixelates the image, then drags random blocks downward; the blocks move faster with loudness and hits |
| <img src="doc/effects/edge-bleed.jpg" width="200" alt="edge bleed"> | **Edge Bleed** | Edges in the image streak downward; the streaks extend faster with loudness and hits |
| <img src="doc/effects/depth-fog.jpg" width="200" alt="depth fog"> | **Depth Fog** | Fog that thickens with distance ([Depth effects](#depth-effects)) |
| <img src="doc/effects/bad-tv.jpg" width="200" alt="bad tv"> | **Bad TV** | Analogue television interference: rolling, tearing lines, snow and colour bleed. **Reactivity** sets how far the Full level drives it (0 constant), **Hit** how much the signal degrades on each Full hit, and **Hit Decay** how long the picture takes to recover |
| <img src="doc/effects/voronoi.jpg" width="200" alt="voronoi"> | **Voronoi** | Breaks the picture into a mosaic of cells, each filled with the colour at its seed. **Density** sets the number of cells, **Edge** the darkness of the borders between them, and **Motion** how fast the seeds drift and how strongly the music moves them. **Points** places the seeds at random or on features of the picture (**Image (raw)**, or **Image (composite)** for the previous output frame, with every effect applied) |
| <img src="doc/effects/trails.jpg" width="200" alt="trails"> | **Trails** | Blends each frame with the one before, so that moving parts leave trails; the trails decay faster in loud passages ([Effects](#effects)) |

> **Note:** Glitch and Chroma Split move the colour channels of the picture, and take the output of the colour effects above them at the moved positions. When both are enabled below other colour effects, the higher of the two does not include the lower one's movement in what it moves.

The following effects have too many controls for a table row. They start at the end of the Color list, in the order listed here (Depth of Field before Stained Glass), and each can be dragged into the Warps list. Each applies to everything above it in its list, so its position determines its input.

### Watercolor

<img src="doc/effects/watercolor.jpg" width="320" alt="watercolor">

Renders the picture or video as a watercolour painting. Each frame is simplified into washes that seed a simulated layer of wet paint, which continues to flow and bleed; the Lows level agitates the paint, and hits add water and pigment. It applies to everything above it in its list.

- **Brush** — size of the washes.
- **Wetness** — how far paint flows and bleeds.
- **Follow** — how quickly the paint converges to the picture; higher values suit fast video.
- **Blooms** — spots in the picture's own colours that spread on hits.
- **Edges**, **Paper**, **Pigment** — dried rims, paper texture and the strength of the paint.
- **Coverage** — how much of the paper is painted. Automating it from 0 to 100 paints the picture in progressively.
- **Music** — how strongly the song drives the effect.

### Datamosh

<img src="doc/effects/datamosh.jpg" width="320" alt="datamosh">

Renders the picture as a video stream without keyframes. Every frame is coded the way a video encoder codes a P-frame (a motion vector for each block and a residual for what the motion cannot explain) and decoded onto a picture that is no longer refreshed, so the old picture is displaced along the new motion. A mosh starts on a hit and lasts for a set duration, after which the clean picture returns. It applies to everything above it in its list. Warps, feedback and video above it supply the motion.

- **Trigger** — **Start on** selects the hits that start a mosh, from any band (Lows or Low-mids hits suit dense music such as metal, where Full hits are irregular and Change hits occur in almost every frame). **Probability** is the chance that a hit starts a mosh; a new mosh does not start until the previous one ends. **Also start on** adds further hit sources. **Mosh between clips** replaces the cut between clips on the timeline (or at a shuffle jump) with a mosh; with Start on set to Off, only these moshes occur. **Refresh** restores the clean picture immediately.
- **Duration** — **Seconds** or **Beats**. In seconds, louder hits last longer, and **Loud parts extend it** prolongs the mosh through loud passages such as a build or a drop. In beats, it lasts for a number of **Beats from** hits, and **End on downbeat** extends it to the first beat of the next bar. **Loudness sets size** sets how much the loudness at the hit makes the mosh longer, stronger and blockier.
- **Smear** — **Style**: **Melt into next picture** (the old picture is displaced by the new motion and blends into the new picture), **Bloom** (the motion of one frame is repeated, so the displacement accumulates) or **Both** (each mosh uses one of the two; with Also start on, those hits use Bloom and the others Melt into next picture). **Smear strength** sets how far the picture is displaced, **Block size** the size of its blocks, **Bleed-through** how much of the new picture shows through, **Fresh blocks** how often individual blocks of the new picture appear, **Compression** how blocky and blurred the colour becomes, and **Drift** adds motion driven by the music, so that still pictures are also displaced.
- **Accents** — while a mosh runs, each **Surge on** hit (Full hits by default) abruptly changes the direction of the smear, each **Slam on** event (Lows accents by default, such as the return of the band after a pause) applies the strongest displacement, and each **Jitter on** hit (Change hits by default) displaces the blocks. The **Motion Surge** slider sets the strength of the surges and slams, and **Block Jitter** that of the jitter.
- **Recovery** — **Return** sets how the clean picture is restored (and how the next clip appears): **Snap** (all at once, the default), **Melt** (in blobs, colour first), **Pull Apart** (opened outward from a point), **Wipe** (a wipe across a growing smear), **Blocks** (block by block), **Glitch** (a burst of scrambled blocks) or **Random**. **Return time** is the fraction of the mosh spent on the return.

### Pixel Sort

<img src="doc/effects/pixel-sort.jpg" width="320" alt="pixel sort">

Sorts runs of pixels along every row or column, forming smooth gradients while the rest of the picture is unchanged. It applies to everything above it in its list. It requires compute shaders; without them the picture passes through unsorted.

- **Along** — rows or columns.
- **Sort By** — brightness, hue, saturation or depth (**Depth**, from the Model Depth map). Only runs of pixels whose value lies between **Low** and **High** are sorted.
- **Order** — ascending or descending.
- **Length** — the longest run, as a share of the line; longer runs are broken at random.
- **Music** — how far the Lows level and hits widen the range and lengthen the runs; each hit also places new random breaks in the runs.
- **Amount** — how much of the sorted picture is mixed in.

### Slit-Scan

<img src="doc/effects/slit-scan.jpg" width="320" alt="slit scan">

Shows each part of the picture with a different time delay, so moving content is bent and stretched across the frame. It applies to everything above it in its list. On a still picture it affects only content moved by an effect above it (a warp, a layer or feedback).

- **Delay By** — which parts are delayed: **Rows** (the top shows the current frame and the bottom the frame **Delay** earlier, up to one second), **Columns**, **Radial** (the centre is current), **Brightness** (bright parts are delayed), **Waves** (moving bands; **Waves** sets their number) or **Depth** (distant parts are delayed, from the Model Depth map).
- **Direction** — reverses which end shows the current frame.
- **Music** — how much the Lows level and hits deepen the delay.
- **Amount** — how much of the delayed picture is mixed in.

### Stained Glass

<img src="doc/effects/stained-glass.jpg" width="320" alt="stained glass">

Renders the picture as a backlit window. A light behind the picture passes through its light areas and is blocked by its dark areas, which act as leading, and the coloured beams continue into smoke in front of the picture. It applies to everything above it in its list. Effects below it change the lit picture, the beams and the smoke; in the Warps list, the warps below it bend the beams. Results are best with pictures of strong contrast; Voronoi with a high **Edge** value adds dark borders that resemble leading to any picture.

- **Light** — **Type** directional (parallel rays) or spot, with its position, distance, pan, tilt, cone, softness, colour and brightness. **Music** sets how far the loudness and hits drive the brightness.
- **Glass** — **Threshold** is the minimum lightness of an area that transmits light, **Tint** how strongly the picture colours the beams, and **Backlight** how much the picture is lit only from behind.
- **Smoke** — a simulated gas: hot smoke enters below the frame, rises, curls, cools and dissipates, and casts shadows along the beams. Its colour, density, rise, turbulence, fade, wind and **Ambient** light can be set, plus an even **Haze**; **Detail** sets the resolution of the simulation. **Music** sets how strongly the music moves the light and the smoke, through four audio inputs: **Loudness** (Full level by default) brightens the lamp and makes the smoke rise faster, **Swell** (Lows level) brightens the lamp and pours in more smoke, **Shimmer** (High-mids level) makes the smoke turbulent, and **Pulse** (Full hits) adds a flash and a burst of smoke on each hit. Each input can be set to any source in the effect's **Audio** rows.

### Amp Shake

<img src="doc/effects/amp-shake.jpg" width="320" alt="amp shake">

Simulates a camera shaken by the music: the picture displaces with the song's low-frequency waveform, not with a level or hits. The picture is exposed row by row from the top, so a low note bends it into waves instead of only translating it, and each row is blurred along its path. It applies to everything above it in its list. It requires a loaded song.

- **Intensity** — the displacement produced by the loudest notes.
- **Ripple** — 0 moves the picture as a rigid whole; higher values bend it into more waves of shorter wavelength.
- **Blur** — motion blur along the shake.
- **Angle** — the direction of the shake: 0 is horizontal, 90 vertical.
- **Resonance** — 0 follows all of the low end; higher values make the camera resonate at certain notes and remain still at others.

### Depth of Field

<img src="doc/effects/depth-of-field.jpg" width="320" alt="depth of field">

A lens blur that grows with the distance from the focus depth, read from the Model Depth map (or Luma Depth; see [Depth effects](#depth-effects)). The blur gathers only the contributions that can reach each pixel, so a sharp foreground keeps its edges against a blurred background, and a blurred foreground spreads over the content behind it. It applies to everything above it in its list.

- **Focus** — the depth in focus. **Pick Focus**, followed by a click on the picture, sets the focus to the depth under the pointer.
- **Depth** — **Model Depth** or **Luma Depth**.
- **Blur** — the aperture, up to 3.5% of the frame height (twice that on the side raised by **Near / Far**).
- **Near / Far** — increase the blur on one side of the focus relative to the other.
- **Rack** — moves the focus to **Rack To** on each hit, by the amount set by **Music**.

### Masks, gradient map and blending

A mask is a region of the frame, such as a circle, the bright parts of the picture or the distant part of the scene. An effect limited to a mask applies only inside it, or only outside it. Three masks are available, and any number of effects can share one.

**Using a mask:**

1. In **2D EFFECTS**, tick **Masks** to open the mask settings. The checkbox only shows the settings; the masks work whether it is ticked or not.
2. Under **Mask 1**, pick a **Shape** (listed below) and set its controls, for example **Centre X/Y** and **Radius** for a circle, or **Luma Low** and **Luma High** for a key or a depth range.
3. Set **Show** to **Mask 1** to see the mask over the dimmed picture while adjusting it, or to **All** to see every mask in its own tint. Set **Show** back to **Off** when done; the overlay never appears in exports.
4. Open the effect to be limited and set its **Mask** row: **Mask** to **Mask 1**, **Invert** to apply the effect outside the mask instead of inside, **Blend** for how the effect combines with the picture under it, and **Opacity** for how much of it shows.
5. Raise **Softness** for a gradual edge, and **React** for a music-driven change of the mask's size.

For example, Pixel Sort limited to a Model Depth mask with Luma Low at 45 and Luma High at 60 sorts only the background, and Glitch limited to an inverted Circle leaves the centre unchanged and applies only around it.

<img src="doc/effects/mask-circle.jpg" width="320" alt="mask circle"> <img src="doc/effects/mask-portal.jpg" width="320" alt="mask portal">

*Left: Invert limited to a Circle mask. Right: Pixel Sort limited to a Portal mask.*

Each mask has a **Shape**:

- **Portal** — an irregular rounded shape whose outline moves and changes size; **Noise** sets the irregularity of the outline, **Lobes** the number of bulges, **Flow** their speed.
- **Circle**, **Ring** — at **Centre X/Y** with **Radius**; a ring is **Width** wide.
- **Luma Key** — the parts of the picture between **Luma Low** and **Luma High** (the sky, the fog, a light source); hits widen the key range.
- **Luma Depth** — a pseudo-depth for scenes where haze grows with distance (fog, mist, aerial perspective): the brightness smoothed over a wide area (**Softness** widens it), near at **Luma Low** and far at **Luma High**; **Invert** for dark distances. Keying on it restricts an effect to the distance or to the foreground, and as the **Gradient Map** source it colours by depth (**Spread** changes the curve of the ramp). It is an estimate from brightness, not measured depth: a bright object close to the camera is treated as distant.
- **Model Depth** — depth from the Depth Anything V2 Small model, computed once per clip ([Model Depth](#model-depth)), near at **Luma Low** and far at **Luma High**; **Softness** feathers it. Unlike Luma Depth, it separates a near object, such as a tree trunk, from the fog behind it, and as the **Gradient Map** source it colours by depth. On a clip whose depth has not been computed the mask is empty, and the status bar shows a message.
- **Image Edges** — the edges in the picture; **Width** sets how strong an edge must be.
- **Frame Edge** — a band around the border of the frame.

**Softness** feathers the edge, and **React** sets how strongly the lows enlarge the shape and how strongly hits enlarge it briefly. **Show** draws one mask over the dimmed picture during setup, or **All** masks at once, each in its own tint (Mask 1 pink, Mask 2 cyan, Mask 3 amber) with a line along its edge.

Every colour effect and warp except Trails has a **Mask** row: **Mask** picks the mask it applies inside (**Invert** for outside), **Blend** how it combines with the picture under it (**Normal**, **Screen**, **Add**, **Multiply**, **Difference**, **Overlay**, **Soft Light**) and **Opacity** how much of it shows. Warps have no **Blend**. Invert with a soft mask produces an inversion with a gradual edge; a masked warp bends only the inside of the mask. Watercolor, Datamosh, Pixel Sort, Slit-Scan, Stained Glass, Amp Shake and Depth of Field have the same row (Amp Shake without **Blend**): the effect's result is blended through the mask over its input picture, so with a Model Depth mask Pixel Sort can sort only the background. **3D Effects → Scene over the picture** is the row for the whole 3D scene (objects, splats, particles, branches and fluid together), blended over the picture behind it.

| Example | Effect | Description |
|---|---|---|
| <img src="doc/effects/gradient-map.jpg" width="200" alt="gradient map"> | **Gradient Map** | Recolours the picture through a gradient of up to eight stops: a **Gradient** preset (**Heat Map**, **Infrared**, **Ember**, **Ice**, **Toxic**, **Dusk**) or **Custom**, with **Stops** typed as `#rrggbb@position`, comma separated. **Source** selects the position along the gradient by brightness (**Luminance**) or by distance from the edge of a mask (**Mask 1 Edge** to **Mask 3 Edge**) (**Spread** sets the reach, **Luma** how much the picture's brightness modulates the position). **Cycle** shifts the colours along the gradient with the music; **React** sets how far hits shift them. Duotone is unchanged. |
| <img src="doc/effects/lut.jpg" width="200" alt="lut"> | **LUT** | Grades the colours through a lookup table, loaded from a `.cube` file or matched to a reference picture ([LUT](#lut)) |
| <img src="doc/effects/mask-glow.jpg" width="200" alt="mask glow"> | **Mask Glow** | A halo around the edge of the selected **Mask** with a thin chromatic, iridescent rim: **Glow**, **Glow Reach**, **Fringe**, **Glow Hue** and **Glow Sat** in the mask's settings. The lows and hits enlarge it by the mask's **React**. |

### LUT

A LUT (lookup table) is a colour grade stored as a table: for every input colour it gives the output colour. kaos::reactor uses a 3D LUT, a cube of entries indexed by red, green and blue (33 × 33 × 33 for a table matched to a reference picture; a loaded `.cube` file keeps its own size, up to 128), and blends between the entries for the colours in between. Any grade that changes colours independently of where they are in the frame (a film look, teal-and-orange, a bleach bypass, a faded print) can be stored this way and applied to any picture in one step.

<img src="doc/effects/lut.jpg" width="320" alt="lut">

A `.cube` file is the common text format for such a table, introduced by Adobe and read by nearly every video, photo and colour grading program (DaVinci Resolve, Premiere Pro, Final Cut Pro, OBS, Photoshop, ffmpeg's `lut3d` filter). A `.cube` file is used to apply the same grade in several programs, to share a look, or to use one of the many published film-emulation LUTs.

The **LUT** effect (in the Color list of **2D EFFECTS**) applies a LUT to the picture. **Intensity** mixes the graded picture in. A LUT comes from one of two places:

- **Load .cube** reads a `.cube` file made elsewhere.
- **A reference picture** builds the LUT inside kaos::reactor, with no other program: the colours of the picture are shifted toward those of the reference.

**Creating a LUT from a reference picture:**

1. Enable **LUT** and open its panel.
2. Drop a picture on the LUT panel, from the file manager or from the media box, or pick one with **Reference picture…**. For a video, frames from across the whole video are used.
3. kaos::reactor matches the currently displayed media frame to the reference, in the Oklab colour space: the lightness by its distribution (so the shadows, midtones and highlights take the reference's levels), and the colour, at each lightness, by its mean and spread (so the tint and the saturation follow the reference). The panel shows the reference and the current frame before and after matching.
4. **Match** sets how far the colours move toward the reference, and **Re-match** repeats the match against the current frame, for example after the playhead is moved to a more representative frame.
5. **Save .cube…** writes the table as a `.cube` file, so the same grade can be loaded in another program or another project.

The project keeps the `.cube` path, or the matched table, a small copy of the reference picture and its location. A reference picked before any picture is on the media lane is matched when the project is opened.

### Layers

Two overlay layers (**Layers** in **2D EFFECTS**) draw images or videos over the main media. The **Layers** checkbox enables both layers, as an effect's checkbox does, and each layer also has its own checkbox; a layer is drawn only when both are on. Enabling a layer shows its lane under the media lane; images or videos are dropped on the lane from the staging box, and its clips are moved, trimmed and faded as on the media lane. Each layer has:

- **Place** — **Below Effects**: the layer joins the picture before the warps and colour effects, so they apply to it. **Over Effects**: the layer is drawn over them. Watercolor, Datamosh, Pixel Sort, Slit-Scan, Stained Glass, Amp Shake and Depth of Field apply to both.
- **Fit** — **Fill** covers the frame at zoom 100; **Fit** shows all of the layer.
- **Blend** and **Opacity** — as for an effect; **Screen** removes a dark background (fire, smoke, light leaks).
- **Mask** — shows the layer only inside a mask (**Invert** for outside), e.g. another video inside a portal.
- **Centre X/Y**, **Zoom**, **Rotate**, **Spin** — framing; Spin rotates the layer continuously, faster with louder music.
- **React** — how strongly the lows and hits modulate its opacity and size.

Where clips on a layer's lane overlap, the cut falls at the middle of the overlap. Layer videos are decoded frame by frame for their time, so exports match the preview.

### Model Depth

Model Depth estimates how far away each part of the picture is with [Depth Anything V2 Small](https://github.com/DepthAnything/Depth-Anything-V2), run through [ONNX Runtime](https://onnxruntime.ai). It is computed once per clip, before playing or exporting, and then read with the clip, so exports are reproducible.

1. **Depth → Download Depth Model** shows the model's licence (Apache-2.0) and downloads it (99 MB) into `~/.cache/kaos-reactor/models/depth-anything-v2-small.onnx` (on Windows `%LOCALAPPDATA%\kaos-reactor\cache\models\`). The file is the onnx-community export of the official weights, pinned to [revision 4472b73](https://huggingface.co/onnx-community/depth-anything-v2-small/tree/4472b7362082ad9968fee890ca0f1e5aca36b93d), and is checked against its sha256 (`afb6a5c2…1a0df10c`). On a machine without network access, download [`onnx/model.onnx`](https://huggingface.co/onnx-community/depth-anything-v2-small/resolve/4472b7362082ad9968fee890ca0f1e5aca36b93d/onnx/model.onnx) elsewhere and pick it with **Depth → Use a Downloaded Depth Model**. Only the Small model is accepted: Depth Anything V2 Base, Large and Giant are licensed CC-BY-NC-4.0 (non-commercial) and are refused.
2. **Depth → Compute Model Depth** computes the depth of every clip on the media timeline that has none yet, in the background. While it runs, its window shows the model and the size it sees, the ONNX Runtime version and the device (the GPU by name, or the CPU and its threads, and why not the GPU), each step as it occurs (loading ONNX Runtime and the model, warming up), and the current clip and frame with the remaining time; **Cancel** stops it. When it finishes, the same window summarizes what was computed: the clips, frames and model runs, the total time and the time per frame, the model and the device it ran on, the size of the depth maps, the folder they were saved in, and any clip that failed. **Model runs** sets how often the model runs (every frame, or 15, 10 or 5 times a second; the frames between are blended from the depth either side), **Detail** the size the model sees (364, 518 or 756 pixels on the shorter side; 518 is what it was trained at), and **Smoothing** how much each depth map is blended with the one before, which takes out the frame-to-frame flicker of a single-picture model. The settings are saved in the project.
3. Pick **Model Depth** as a mask's **Shape**, turn on a [depth effect](#depth-effects), or pick **Depth** as Pixel Sort's **Sort By** or Slit-Scan's **Delay By**. Without a computed depth map these have no effect, and the depth effects, Pixel Sort and Slit-Scan show **Compute Model Depth first** in their panel (the depth effects can use **Luma Depth**, the picture's smoothed brightness, instead).

The depth of each clip is stored in `~/.cache/kaos-reactor/depth/`, named after the clip, with white far: a lossless grey video for a video clip (about 3 MB per second), a PNG for an image. A change to the clip file or a setting causes the depth to be computed again.

Times on the 12 s, 854×480 fog forest test clip (360 frames), Normal detail:

| | Per model run | Every frame | 10 per second |
|---|---|---|---|
| CPU (Intel Core i9-14900K, bundled ONNX Runtime) | 480 ms | about 3 min | 62 s |
| GPU (NVIDIA RTX 5060 Ti, CUDA) | 50–60 ms | 22 s | 13 s |

The CPU and GPU results differ by less than 0.1 of 255 grey levels.

### Depth effects

Depth Fog and Depth Parallax read the Model Depth map (or, with **Depth: Luma Depth**, the picture's smoothed brightness, bright being far) and have the usual automation lanes, audio inputs and Mask row.

<img src="doc/effects/depth-fog.jpg" width="260" alt="depth fog"> <img src="doc/effects/depth-parallax.jpg" width="260" alt="depth parallax">

**Luma Depth and Model Depth.** Luma Depth requires no model: it assumes that bright areas are distant, which holds where haze, fog or sky increases with distance, and it is smooth, with no sharp boundaries between near and far. A bright object close to the camera is treated as distant, and Depth Parallax cannot separate a near object from the content behind it. Model Depth estimates the depth of the scene with sharp edges around objects. Model Depth is preferred wherever the depth has been computed; Luma Depth is suited to a quick preview or to keying an effect on brightness deliberately.

- **Depth Fog** (Color) — fog of a **Colour** that begins at the **Start** depth and is thickest at **End**, as thick as **Density**; **Low Lying** thins it toward the top of the frame. Audio: **Thicken** (a Lows level by default) and **Roll In** (the fog advances toward the camera on each hit), by **Music**.
- **Depth Parallax** (Warps) — the picture is displaced by its depth as a virtual camera moves: **Motion** **Push In** (in and back), **Orbit** or **Sway**, at **Speed**; **Intensity** is the amount. Near objects occlude the content behind them; uncovered regions are filled by stretching the surface behind them, never with black. **Edges**: **Zoom In** (the default) zooms only enough to keep the frame's edges covered, **Stretch** stretches the edge pixels. Audio: **Deepen** and **Pulse** (the camera moves forward abruptly on each hit), by **Music**.

### GPU depth (optional)

kaos-reactor comes with the CPU-only ONNX Runtime. When a GPU-enabled ONNX Runtime and NVIDIA's CUDA libraries are installed, it uses the GPU instead, about 8× faster, without a rebuild; kaos-reactor must be restarted after the installation. It searches these locations in this order, except that after the first, every library with GPU support is tried before any CPU-only one:

1. the location set in **Depth → ONNX Runtime** (a directory holding the library, or an unpacked release);
2. an ONNX Runtime GPU release unpacked in `~/.local/share/kaos-reactor/onnxruntime-gpu/` (on Windows `%LOCALAPPDATA%\kaos-reactor\onnxruntime-gpu\`);
3. the system's ONNX Runtime (`/usr/lib/libonnxruntime.so.1` and the like);
4. the CPU-only ONNX Runtime it comes with.

It then attempts CUDA (and on Windows DirectML), and falls back to the CPU on failure. The window shown when Compute Model Depth finishes reports which was used; **Depth → ONNX Runtime** shows which library was loaded. When run from a terminal, kaos-reactor also prints a line such as

```
Model Depth runs on CUDA (ONNX Runtime 1.32.0 from /home/me/.local/share/kaos-reactor/onnxruntime-gpu/onnxruntime-linux-x64-gpu_cuda13-1.32.0/lib/libonnxruntime.so.1, user GPU directory)
```

or, without a working GPU runtime, `Model Depth runs on the CPU (...): ` and the reason, for example the CUDA library that could not be found.

NVIDIA's CUDA and cuDNN libraries and Microsoft's DirectML are proprietary, so kaos-reactor cannot ship them: they are installed separately, under NVIDIA's and Microsoft's licences.

**Required versions.** The ONNX Runtime 1.32.0 CUDA 13 release (`onnxruntime-linux-x64-gpu_cuda13-1.32.0.tgz`, `onnxruntime-win-x64-gpu_cuda13-1.32.0.zip`) needs the CUDA 13 runtime libraries (cudart, cuBLAS, cuFFT, cuRAND, nvJitLink), cuDNN 9 for CUDA 13, an NVIDIA driver of the R580 branch or newer, and a GPU of the Turing generation (GeForce 16/RTX 20) or newer. For older GPUs or drivers, the CUDA 12 release (`…-gpu_cuda12-1.32.0`) needs CUDA 12.8 or a later 12.x and cuDNN 9 for CUDA 12. See Microsoft's [CUDA requirements table](https://onnxruntime.ai/docs/execution-providers/CUDA-ExecutionProvider.html#requirements) and NVIDIA's [CUDA release notes](https://docs.nvidia.com/cuda/cuda-toolkit-release-notes/) for the driver versions. The configuration was tested with ONNX Runtime 1.32.0 (CUDA 13), CUDA 13.5 libraries, cuDNN 9.29 and driver 620.85 on an RTX 5060 Ti.

**Arch Linux.** One package brings ONNX Runtime with CUDA, CUDA and cuDNN:

```bash
sudo pacman -S onnxruntime-cuda
```

**Ubuntu 24.04.** Add NVIDIA's CUDA repository and install the runtime libraries and cuDNN:

```bash
wget https://developer.download.nvidia.com/compute/cuda/repos/ubuntu2404/x86_64/cuda-keyring_1.1-1_all.deb
sudo dpkg -i cuda-keyring_1.1-1_all.deb
sudo apt update
sudo apt install cuda-cudart-13-5 libcublas-13-5 libcufft-13-5 libcurand-13-5 libnvjitlink-13-5 libcudnn9-cuda-13
```

Ubuntu has no ONNX Runtime package, so unpack Microsoft's GPU release into the user GPU directory:

```bash
mkdir -p ~/.local/share/kaos-reactor/onnxruntime-gpu
wget https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/onnxruntime-linux-x64-gpu_cuda13-1.32.0.tgz
tar -xzf onnxruntime-linux-x64-gpu_cuda13-1.32.0.tgz -C ~/.local/share/kaos-reactor/onnxruntime-gpu
```

**Fedora.** Add NVIDIA's CUDA repository and install the runtime libraries:

```bash
sudo dnf config-manager addrepo --from-repofile=https://developer.download.nvidia.com/compute/cuda/repos/fedora44/x86_64/cuda-fedora44.repo
sudo dnf install cuda-cudart-13-5 libcublas-13-5 libcufft-13-5 libcurand-13-5 libnvjitlink-13-5
```

NVIDIA's Fedora repository has no cuDNN, so unpack NVIDIA's cuDNN archive and Microsoft's GPU release into the user GPU directory, where kaos-reactor finds both:

```bash
mkdir -p ~/.local/share/kaos-reactor/onnxruntime-gpu
wget https://developer.download.nvidia.com/compute/cudnn/redist/cudnn/linux-x86_64/cudnn-linux-x86_64-9.29.0.40_cuda13-archive.tar.xz
tar -xJf cudnn-linux-x86_64-9.29.0.40_cuda13-archive.tar.xz -C ~/.local/share/kaos-reactor/onnxruntime-gpu
wget https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/onnxruntime-linux-x64-gpu_cuda13-1.32.0.tgz
tar -xzf onnxruntime-linux-x64-gpu_cuda13-1.32.0.tgz -C ~/.local/share/kaos-reactor/onnxruntime-gpu
```

The same works on any distribution, without root: NVIDIA's redistributable archives of the CUDA runtime libraries (`cuda_cudart`, `libcublas`, `libcufft`, `libcurand`, `libnvjitlink` from [developer.download.nvidia.com/compute/cuda/redist](https://developer.download.nvidia.com/compute/cuda/redist/)) can be unpacked there too. kaos-reactor also finds CUDA in `/usr/local/cuda` and `/opt/cuda`.

**Windows, CUDA.** Install the NVIDIA driver and the [CUDA Toolkit](https://developer.nvidia.com/cuda-downloads) 13.x. Then unpack [`cudnn-windows-x86_64-9.29.0.40_cuda13-archive.zip`](https://developer.download.nvidia.com/compute/cudnn/redist/cudnn/windows-x86_64/cudnn-windows-x86_64-9.29.0.40_cuda13-archive.zip) and Microsoft's [`onnxruntime-win-x64-gpu_cuda13-1.32.0.zip`](https://github.com/microsoft/onnxruntime/releases/download/v1.32.0/onnxruntime-win-x64-gpu_cuda13-1.32.0.zip) into `%LOCALAPPDATA%\kaos-reactor\onnxruntime-gpu\`.

**Windows, DirectML** (any DirectX 12 GPU, including AMD and Intel). Microsoft publishes the DirectML build of ONNX Runtime as NuGet packages, which are zip files: from [Microsoft.ML.OnnxRuntime.DirectML 1.24.4](https://www.nuget.org/packages/Microsoft.ML.OnnxRuntime.DirectML/1.24.4) take `runtimes\win-x64\native\onnxruntime.dll`, and from [Microsoft.AI.DirectML 1.15.4](https://www.nuget.org/packages/Microsoft.AI.DirectML/1.15.4) take `bin\x64-win\DirectML.dll`, and put both in `%LOCALAPPDATA%\kaos-reactor\onnxruntime-gpu\`. The Windows paths have not been tested yet.

**Building from source.** `meson setup builddir` uses the system's ONNX Runtime headers if present, and otherwise downloads Microsoft's CPU-only release (pinned, with its sha256) and installs its library with kaos-reactor. For development on Linux, `-Ddepth_gpu=cuda` also downloads Microsoft's CUDA 13 release as a meson subproject and looks there before every location except the one set in **Depth → ONNX Runtime**; it is never installed or packaged, and it still needs the CUDA and cuDNN libraries above. Release packages are built with `-Ddepth_gpu=none`, and their packaging step fails if any CUDA, cuDNN, TensorRT, DirectML or ONNX Runtime GPU provider library is in the package.

### HUD

A heads-up display drawn over the finished picture, after every effect, and included in exports (**HUD** in **2D EFFECTS**). **Text** selects the content:

<img src="doc/effects/hud.jpg" width="320" alt="hud">

- **Text** — the text block edited in the panel, typed out line by line (**Typing**); after the last line it pauses and starts again.
- **C++ code** — kaos-reactor's own source code, scrolled line by line: passages of up to 60 lines (at least 18, unless the file is shorter) from its files, each after a comment naming the file and line, with the indentation preserved and keywords, literals and comments distinguished by the HUD's colours. The sources are embedded in the program when it is built, so installed copies show them too.
- **Alien glyphs** — an invented script, scrolled line by line: an alphabet of 40 to 80 glyphs drawn from strokes on a small grid at one stroke weight on one baseline, words of one to eight glyphs from a lexicon in which some words and some glyphs come back far more often than others, sentence marks, lines of varied length and paragraphs. It reproduces no existing script or font.
- **Text file** — a text file chosen with **Load Text File...**, shown as passages of 4 to 24 lines from random places in it, each starting at the beginning of a paragraph where one is near and separated by a blank line. Lines longer than 64 characters are wrapped at a word boundary. The file is read as UTF-8, or as Latin-1 when it is not valid UTF-8, and may be up to 32 MB.

For code, glyphs and text files **Seed** picks the passages, or the alphabet and its words; the same seed gives the same text in the preview and in every export. All three are typed continuously at the **Typing** speed, and each hit adds a burst of characters set by **Music**. The choice, the seed and the location of the text file are saved with the project; the file is read again when the project is opened.

**Readouts** adds a time code, bars for the five bands and the Full level, and the hit count. **Marks** draws "+" marks in the corners, or a grid of them (**Grid**); **Frame** draws corner brackets; **Lines** draws rules beside and under the text. **Flicker** sets how often the HUD dims or disappears for a frame, and **Music** how strongly hits brighten it and displace lines of text sideways. **Text Size**, **Text X/Y** and **Opacity** set its size, position and opacity. The text is set in Liberation Mono, bundled under the SIL Open Font License (`third_party/fonts`).

### 3D scenes

The right panel's 3D sections add a 3D scene in front of the picture, drawn with the effects and included in exports. **Edit → Preferences → Graphics** chooses rasterized or ray-traced shading ([Preferences](#preferences)).

- **3D ASSETS** — **Load Asset...** (or **File → Open 3D Asset...**, or drag and drop onto the asset list) adds models (`.gltf`, `.glb`, `.obj`) and [Gaussian splat scenes](#gaussian-splats) (`.ply`, `.splat`, `.spz`); **Load Primitive...** adds a basic shape. **Load Particle Effect...** adds a particle effect, and **Load Environment...** adds the **Environment** entry, which holds the **Sky** (sun elevation, azimuth and intensity, turbidity, exposure, zenith and horizon colours), the **Clouds & Fog** and the **Floor**. Models and splat scenes have Position, Rotation and Scale, particle effects Position (in steps of 0.1) and Rotation; every asset has an eye icon to hide it, and **Remove**. Models also have **SHADING** (smooth or flat normals) and **MATERIAL** (colour, metallic, roughness).
- **Particle effects** — 29 kinds of music-driven GPU particles; see [Particle effects](#particle-effects).
- **LIGHTS** — two directional lights, each with a direction (**Elevation** and **Azimuth**), a colour and an **Intensity**, and an **Ambient Light** with a colour and an **Intensity**.
- **3D EFFECTS** — audio-driven changes to the scene: **Pulse** enlarges the models on each hit, **Displacement** displaces their surfaces outward according to the spectrum, **Camera Shake** displaces the camera abruptly on hits, in a direction set by Brightness and Change, **Emissive** makes the models glow on hits, and **Roughness** makes the surfaces glossy with the Highs level. **Fill Light** brightens the second directional light by a constant amount, independent of the audio, and the **Clouds** audio input drives the cloud coverage and density. **Scene over the picture** is the scene's Mask row ([Masks](#masks-gradient-map-and-blending)).

### Particle effects

**3D ASSETS → Load Particle Effect...** adds a particle effect: a field of GPU particles in the 3D scene, driven by the music. Up to 10 particle effects can be added. Each kind starts with settings under which its shape is visible from the default camera; the pictures below show those starting settings (with **Load Particle Effect** and nothing else changed) after 3 seconds, over a black picture.

Every particle effect has the same controls, though not every kind uses each of them:

- **Spawn Rate**, **Lifetime Min/Max**, **Speed Min/Max**, **Size Min/Max** — particles emitted per second, how long each lasts, its initial speed and its size.
- **Spread** — the half-angle of the emission cone, in radians.
- **Field Str.**, **Attractor Sc.**, **Field Scale** — the strength, size and spatial scale of the field that moves the particles; the description of each kind below says what they set where it differs.
- **Stretch** — 0 draws round points; higher values draw streaks along the direction of motion.
- **Audio React** — how strongly the music drives the effect.
- **COLOR A**, **COLOR B** — each particle takes a colour between the two (or, where the description says so, changes from one to the other).
- **POSITION**, **ROTATION** (**Pitch**, **Yaw**, **Roll**) — where the emitter is and the direction it emits in.

Four audio inputs drive every particle effect ([Audio bands](#audio-bands)): **Loudness** (Full level, turbulence and drift), **Swell** (Lows level, field strength and spawn rate), **Pulse** (Full hits, bursts on each hit) and **Shimmer** (Highs level, fine ripples and detail).

#### Flows and fields

| Example | Particle effect | Description |
|---|---|---|
| <img src="doc/particles/dust.jpg" width="200" alt="dust"> | **Dust** | Particles leave the emitter in a cone (**Spread**) along the emitter direction (**Rotation**) and drift; Loudness adds random turbulence. |
| <img src="doc/particles/plasma.jpg" width="200" alt="plasma"> | **Plasma** | Particles follow an animated sinusoidal flow field from the emitter and form a ribbon that bends as the field changes; **Field Scale** sets the spatial frequency of the field. |
| <img src="doc/particles/gravity-wells.jpg" width="200" alt="gravity wells"> | **Gravity Wells** | Three attracting points orbit the emitter and pull the particles into orbits around them; each hit reverses the attraction briefly and scatters the particles. **Field Scale** sets the orbit radius. |
| <img src="doc/particles/wave-surface.jpg" width="200" alt="wave surface"> | **Wave Surface** | Particles cover a 20 × 20 unit surface whose height is a sum of sine waves: Swell raises the long waves, Shimmer the short ripples, and each hit lifts the whole surface. |
| <img src="doc/particles/magnetic-dipole.jpg" width="200" alt="magnetic dipole"> | **Magnetic Dipole** | Particles start on a sphere and follow the field lines of a magnetic dipole, which converge at the two poles. |
| <img src="doc/particles/nebula.jpg" width="200" alt="nebula"> | **Nebula** | A spherical cloud whose particles follow a divergence-free curl-noise field; each hit pushes the particles outward. **Field Scale** sets the size of the cloud (larger values make it smaller). |
| <img src="doc/particles/cloud-fog.jpg" width="200" alt="cloud fog"> | **Cloud/Fog** | A cloud denser at its centre, with slow turbulence and an upward drift; each hit lifts it. **Attractor Sc.** sets its height (lower values flatten it into a layer) and **Field Scale** its size (larger values make it smaller). |

#### Strange attractors

Each particle follows the equations of a chaotic system from a random starting point and settles onto the attractor of the system. **Field Str.** sets how fast the particles move along it and **Attractor Sc.** its size; particles that leave the attractor are removed.

| Example | Particle effect | Description |
|---|---|---|
| <img src="doc/particles/lorenz.jpg" width="200" alt="lorenz"> | **Lorenz** | The Lorenz system (σ = 10, ρ = 28, β = 8/3): two lobes around two unstable fixed points. |
| <img src="doc/particles/rossler.jpg" width="200" alt="rossler"> | **Rössler** | The Rössler system (a = 0.2, b = 0.2, c = 5.7): a single spiral band that folds back on itself. |
| <img src="doc/particles/aizawa.jpg" width="200" alt="aizawa"> | **Aizawa** | The Aizawa system (a = 0.95, b = 0.7, c = 0.6, d = 3.5, e = 0.25, f = 0.1): a sphere-like surface with a tube along its axis. |
| <img src="doc/particles/thomas.jpg" width="200" alt="thomas"> | **Thomas** | Thomas' cyclically symmetric attractor (b = 0.19): a lattice of loops symmetric about the diagonal. |
| <img src="doc/particles/halvorsen.jpg" width="200" alt="halvorsen"> | **Halvorsen** | The Halvorsen system (a = 1.89): three interlocking lobes, symmetric under the cyclic exchange of the coordinates. |
| <img src="doc/particles/dadras.jpg" width="200" alt="dadras"> | **Dadras** | The Dadras system (p = 3, q = 2.7, r = 1.7, c = 2, e = 9): two scroll-shaped lobes joined at the centre. |
| <img src="doc/particles/chen-lee.jpg" width="200" alt="chen lee"> | **Chen-Lee** | The Chen-Lee system (a = 5, b = −10, c = −0.38): a flattened attractor with two lobes about its axis. |

#### Fire, weather and electricity

| Example | Particle effect | Description |
|---|---|---|
| <img src="doc/particles/fire.jpg" width="200" alt="fire"> | **Fire** | A narrow cone of particles rises from the emitter; each particle changes from **COLOR A** to **COLOR B** as it ages. Swell raises the flame, Loudness adds turbulence and each hit sends a burst upward. |
| <img src="doc/particles/smoke.jpg" width="200" alt="smoke"> | **Smoke** | A plume rises above the emitter and spreads; each particle grows as it rises and changes from **COLOR A** to **COLOR B** as it ages, and each hit pushes the plume outward. |
| <img src="doc/particles/rain.jpg" width="200" alt="rain"> | **Rain** | Streaks fall from an 8 × 8 unit area 3 units above the emitter, under gravity and a crosswind that changes slowly; each hit is a gust and Loudness makes the rain heavier. |
| <img src="doc/particles/snow.jpg" width="200" alt="snow"> | **Snow** | Flakes fall slowly from a 10 × 10 unit area 3 units above the emitter, each on its own spiral path; each hit is a gust and Swell makes the snowfall heavier. |
| <img src="doc/particles/lightning.jpg" width="200" alt="lightning"> | **Lightning** | Groups of 32 particles form bolts, aimed downward with a random spread and jagged along their length. The bolts change several times a second, and more often on hits. |
| <img src="doc/particles/plasma-arc.jpg" width="200" alt="plasma arc"> | **Plasma Arc** | Channels of 64 particles form arcs between the emitter and a point along the emitter direction; each channel bows outward and crackles, more strongly on hits. |
| <img src="doc/particles/aurora.jpg" width="200" alt="aurora"> | **Aurora** | Vertical curtains of 64 × 16 particles that fold, sway and ripple; their upper edge is ragged and rises on hits. The lower edge has **COLOR A** and the top **COLOR B**. |

#### Space and liquid

**Attractor Sc.** sets the size of the disk, galaxy or sphere; the Liquid tank has a fixed size.

| Example | Particle effect | Description |
|---|---|---|
| <img src="doc/particles/wormhole.jpg" width="200" alt="wormhole"> | **Wormhole** | A disk of particles orbits a central throat and spirals into it, faster near the centre; two jets leave the throat along its axis. Swell speeds the inflow. |
| <img src="doc/particles/black-hole.jpg" width="200" alt="black hole"> | **Black Hole** | A thick accretion disk orbits a dark centre and spirals inward; particles that cross the event horizon disappear. A bright ring marks the photon sphere, and each hit sends a radial wave through the disk. |
| <img src="doc/particles/galaxy.jpg" width="200" alt="galaxy"> | **Galaxy** | A spiral galaxy: a central bulge and logarithmic spiral arms that rotate slowly. Each hit brightens the bulge and sends a wave through the disk; Shimmer makes the stars twinkle. |
| <img src="doc/particles/ice-plumes.jpg" width="200" alt="ice plumes"> | **Ice Plumes** | Jets of 16 particles rise from points on a sphere, each with its own rhythm, and all rise together on a hit. |
| <img src="doc/particles/electron.jpg" width="200" alt="electron"> | **Electron** | Loops of 48 particles, each a curved arc between two points on a sphere, which drift slowly over the surface. |
| <img src="doc/particles/solar-plasma.jpg" width="200" alt="solar plasma"> | **Solar Plasma** | Active points on a sphere, joined by arcs along the surface, with plumes that erupt outward on hits and shed particles that fall back. |
| <img src="doc/particles/liquid.jpg" width="200" alt="liquid"> | **Liquid** | A simulated liquid (position-based fluid) in a fixed tank: two bodies of liquid, one in **COLOR A** and one in **COLOR B**, float in the middle of the tank and mix slowly; each hit splashes them upward. |

#### Branches

<img src="doc/particles/branches.jpg" width="320" alt="branches">

**Branches** grows a tree of light points (shown in the 3D render modes). The branch tips advance incrementally, avoid occupied space, split and terminate; no branch follows a predefined path. The music sets the growth rate and the splitting frequency; hits sprout new shoots, force splits and strengthen a smooth displacement of the branches.

- **Growth**, **Branching** — the speed of the tips and their tendency to split.
- **History** — seconds a branch stays before it fades.
- **Density**, **Tree Size**, **Size Min/Max** — points per branch, size of the tree and of the points. A denser tree also requires a larger particle budget.
- **Displace**, **Detail** — the amplitude and the spatial detail of the music-driven displacement of the branches.
- **Spread** — 0 grows in one direction (set by Rotation), 3.14 in all directions.
- **Music** — 0 grows steadily, 1 grows only with the music.

### Gaussian Splats

**3D ASSETS → Load Asset...** (or drag and drop) also opens Gaussian splat scenes: captured places and objects represented by millions of translucent coloured ellipsoids, as trained with [3D Gaussian Splatting](https://repo-sam.inria.fr/fungraph/3d-gaussian-splatting/) (Kerbl et al., SIGGRAPH 2023). They show in both 3D render modes and in exports, depth-sorted on the GPU every frame and drawn together with the meshes, floor and particles. In the ray-traced mode they are drawn over the traced picture: they cast no shadows and show in no reflections.

| Format | Contents |
|---|---|
| `.ply` | The output of 3DGS training: positions, scales, rotations, opacities and view-dependent colour (spherical harmonics up to degree 3) |
| `.ply` (compressed) | The SuperSplat / PlayCanvas layout: the same data quantised in chunks of 256 splats, about four times smaller |
| `.splat` | The compact web format (antimatter15): colour without view dependence |
| `.spz` | Niantic's compressed format, about ten times smaller than `.ply`: versions 1–3 (gzip) and version 4 (zstd); degree 4 spherical harmonics are dropped to degree 3 |

`.spz` files are stored y-up, so they load without the upside-down turn that `.ply` and `.splat` files get. Reading `.spz` uses the system [zlib](https://zlib.net/) (zlib licence) for versions 1–3 and [Zstandard](https://facebook.github.io/zstd/) (`libzstd`, used under its BSD licence option) for version 4, both found by meson.

Each scene is centred on the median position of its splats and scaled so that the median distance from that centre is 1.5 units when it loads, and turned upright (most captures are stored upside down); the Position, Rotation and Scale sliders then place it. Below them, **SPLAT MUSIC** sets the response of the scene to the song. All controls are off by default, so the scene appears as captured:

- **Scale Pulse** — the splats enlarge with the lows and on hits.
- **Opacity** — overall opacity. **Opacity React** lowers the opacity in quiet passages and raises it in loud ones.
- **Breathing** — the spectrum displaces the scene outward in concentric shells: low notes move the middle, high notes the edges.
- **Scatter** — hits displace each splat in its own random direction; they return between hits.
- **Color Shift** — the hue follows the brightness of the sound, and hits brighten it briefly.

Scenes, their settings and the 3D camera are saved with the project. A scene of 2 million splats adds about 6 ms per 1080p frame on an RTX 5060 Ti.

### Cinematic Zoom

A camera-movement effect that runs independently of the audio-reactive effects and the manual pan/zoom controls. It is animated over the length of the song and does not respond to the audio.

The **Cinematic Zoom** checkbox shows three controls:

- **Frame picker** — a grid showing the export frame aspect ratio. Clicking or dragging inside it places a crosshair at the target point. At the start of the song the view is as set with the mouse; the view then zooms in steadily toward the target point, which keeps its position in the frame, and reaches the full zoom at the end.
- **Zoom** — the magnification at the end: 0 = no zoom (no movement), 50 = 1.5×, 100 = 2.0×.
- **Reverse** — starts at the full zoom and zooms out over the song.

The cinematic transform is applied before the interactive pan/zoom, so the two systems remain fully independent and can be used together.

---

## Preferences

**Edit → Preferences** has two tabs:

- **Graphics** — **Shading** of the 3D scene: **Rasterized** (fast, direct lighting) or **Ray traced** (path tracing with shadows and reflections, slower). This setting belongs to the application.
- **Audio Bands** — the band edges and hit detection of the open project ([Audio bands](#audio-bands)), saved with the project.

---

## Export

The resolution, frame rate, quality, and audio bitrate are set in the right panel before export. Export is available from **File → Export Video...** and produces an H.264 MP4 with AAC audio, encoded with the FFmpeg libraries.

| Setting | Options |
|---|---|
| Resolution | 720p (1280×720) · 1080p (1920×1080) · 2K (2560×1440) · 4K (3840×2160) · Square (1080×1080) · Portrait 4:5 (1080×1350) · Vertical 9:16 (1080×1920) |
| Frame rate | 24 · 30 · 60 fps |
| Quality | High (CRF 18) · Medium (CRF 23) · Low (CRF 28) |
| Audio bitrate | 192k · 128k · 96k |

Wave Warp, Displacement Warp, Perlin Warp, Zoom Pulse, Hue Shift, Glitch and Glow fade in over the first 0.5 seconds and out over the last 0.5 seconds of playback and of the export, to mask the spectral features produced by zero-padded FFT windows at the start and end of the song. The other effects do not fade.

---

## Projects

**File → Save Project** and **Save Project As...** write the project to a JSON file, and **Open Project...** reads it back. A project keeps every setting of the right panel and the timeline: the clips and their trims and fades, shuffle, the order and settings of every effect with its audio inputs, masks and automation lanes, the audio bands, the layers, Model Depth settings, the HUD, the 3D assets with their transforms, shading, materials and visibility, the environment, the lights, the 3D effects, the particle effects, the splat scenes, the 3D camera and its field of view, and the export settings.

External files are kept by their location, not copied: the song, the pictures and videos, the layer clips, the LUT's `.cube` file and reference picture, the 3D models and splat scenes, and the HUD's text file. A file that has moved is reported in the status bar when the project is opened. The Model Depth maps are found again in the cache by the clip and the depth settings. Settings of the application, such as **Edit → Preferences → Graphics** and **Depth → ONNX Runtime**, are not part of a project.

---

## Prerequisites

### Arch Linux

```bash
sudo pacman -S meson ninja qt6-base qt6-multimedia qt6-shadertools vulkan-headers \
               vulkan-icd-loader libsndfile fftw ffmpeg nlohmann-json zlib zstd
```

For NVIDIA GPUs, also install `nvidia-utils`. If the driver was updated recently, reboot before running — a kernel/userspace version mismatch causes Vulkan to silently find no physical device (`nvidia-smi` will report the mismatch).

### Ubuntu / Debian (24.04+)

Ubuntu 24.04 ships Qt 6.4.2, which is too old (Qt 6.9 or later is required). Install Qt 6.9 via [aqtinstall](https://github.com/miurahr/aqtinstall), then install the system dependencies:

```bash
pip install aqtinstall
aqt install-qt linux desktop 6.9.3 -m qtmultimedia qtshadertools
export PATH="$HOME/Qt/6.9.3/gcc_64/bin:$PATH"
export CMAKE_PREFIX_PATH="$HOME/Qt/6.9.3/gcc_64"

sudo apt install meson ninja-build libvulkan-dev libsndfile1-dev libfftw3-dev \
                 libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev \
                 nlohmann-json3-dev zlib1g-dev libzstd-dev libxcb-cursor0
```

### Fedora

```bash
sudo dnf install meson ninja-build qt6-qtbase-devel qt6-qtbase-private-devel \
                 qt6-qtmultimedia-devel qt6-qtshadertools-devel vulkan-headers vulkan-loader-devel \
                 libsndfile-devel fftw-devel ffmpeg-devel json-devel zlib-devel libzstd-devel
```

`ffmpeg-devel` comes from the [RPM Fusion](https://rpmfusion.org/Configuration) free repository. Export encodes with x264, which Fedora's own `ffmpeg-free` does not include. `qt6-qtbase-private-devel` provides the Qt RHI headers.

---

## Download

Pre-built binaries are available on the [Releases](../../releases) page.

### Linux (AppImage)

Download `kaos-reactor-<version>-linux-x86_64.AppImage`, then:

```bash
chmod +x kaos-reactor-*-linux-x86_64.AppImage
./kaos-reactor-*-linux-x86_64.AppImage
```

No installation is required. The AppImage is self-contained and runs on Ubuntu 24.04 and later (and compatible distros with glibc 2.39+).

### Windows

1. Download `kaos-reactor-<version>-windows-x86_64.zip` from the [latest release](https://github.com/kwehage/kaos-reactor/releases/latest).
2. Right-click the zip and choose **Extract All...**. The program does not run from inside the zip.
3. Run `kaos-reactor.exe` in the extracted folder.

No installer is needed: the folder contains every required DLL, and deleting the folder removes the program. The `…-third-party-sources.tar` file on the release page holds the source code of the bundled libraries, which their licenses require to be offered; it is not needed to run kaos-reactor (see `licenses/SOURCE_OFFER.txt` in the folder).

Windows may show a SmartScreen warning ("Windows protected your PC") the first time an unsigned executable runs. Click **More info → Run anyway** to proceed.

---

## Build

```bash
git clone https://github.com/kwehage/kaos-reactor.git
cd kaos-reactor
meson setup builddir
meson compile -C builddir
```

When [GoogleTest](https://github.com/google/googletest) is installed (`gtest` on Arch, `libgtest-dev` on Ubuntu, `gtest-devel` on Fedora), the build also compiles the tests in `test/`, which run with:

```bash
meson test -C builddir
```

The project test opens a window offscreen, gives it a song, pictures, a LUT reference, 3D assets, particle effects, layer clips and a HUD text file, sets every control to a value other than its default, saves the project, opens it in a second window and checks that every control has the same value and that every external file is named in the project. `-Dtests=disabled` leaves the tests out.

The build compiles GLSL shaders to Qt shader bundles (`.qsb`) and embeds them into the binary as Qt resources. The resulting binary is self-contained and can be copied or installed anywhere without separate shader files.

---

## Run

```bash
./builddir/kaos-reactor
```

| Option | Description |
|---|---|
| `--audio`, `--image`, `--video` *path* | Load a song, picture or video at startup |
| `--project` *path* | Open a project |
| `--asset` *path* | Load a 3D asset or Gaussian splat scene |
| `--onnxruntime` *path* | ONNX Runtime library, or a directory holding one, for Model Depth in this run (instead of **Depth → ONNX Runtime**) |
| `--export` *path.mp4* | Export once everything has loaded, then quit |
| `--orbit` *degrees* | While exporting, turn the 3D camera about its target this many degrees per second |
| `--raster` | Rasterized instead of ray-traced shading |
| `--profile` | Print the GPU time of the 3D frame (and of the splat sort) every 120 frames |

---

## Supported formats

| Type | Formats |
|---|---|
| Audio | WAV · FLAC · MP3 · OGG · AIFF, or the audio track of a video file |
| Image | PNG · JPEG · BMP · TIFF |
| Video | MP4 · MKV · AVI · MOV · WebM · WMV (decoded with the FFmpeg libraries) |
| 3D | glTF · GLB · OBJ · Gaussian splats: PLY (plain or compressed) · SPLAT · SPZ |
| Export | MP4 (H.264 + AAC) |

---

## License

Copyright (c) 2026 Kristopher Wehage

kaos::reactor is free software: you can redistribute it and/or modify it under the terms of the [GNU General Public License](LICENSE) as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version. It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

Third-party components keep their own licenses. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
