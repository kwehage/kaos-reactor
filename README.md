# kaos::reactor

kaos::reactor turns a piece of music and a still image or video into a music-reactive video,
intended as the visual that accompanies a track published on social media. It is not a
general-purpose video editor: there is no timeline to assemble and no animation to keyframe.
An audio file and an image are dropped onto the application, a combination of GPU-accelerated
audio-reactive effects is enabled, the result is previewed at once with the playback scrubber,
and a finished MP4 is exported. Audio analysis and rendering run locally and in real time. When
feedback is switched on for several effects at once, each reads the others' output from the
frame before, and the effects compound into complex, continually changing patterns.

kaos::reactor is free and open source software, licensed under the GPL-3.0-or-later (see [License](#license)).
Development can be supported through the Buy Me a Coffee link below. Bug reports and feature
requests are welcome on the [GitHub issues page](https://github.com/kwehage/kaos-reactor/issues).

[![Buy Me A Coffee](https://img.buymeacoffee.com/button-api/?text=Buy%20me%20a%20coffee&emoji=%E2%98%95&slug=kwehage&button_colour=FFDD00&font_colour=000000&font_family=Cookie&outline_colour=000000&coffee_colour=ffffff)](https://www.buymeacoffee.com/kwehage)

![kaos::reactor](doc/kaos_reactor.png)

---

## Table of Contents

- [How it works](#how-it-works)
- [Effects](#effects)
  - [Audio bands](#audio-bands)
  - [UV warp effects](#uv-warp-effects)
  - [Colour effects](#colour-effects)
  - [Glow, texture, and atmosphere](#glow-texture-and-atmosphere)
  - [Hypnotic patterns](#hypnotic-patterns)
  - [Stained Glass](#stained-glass)
  - [Amp Shake](#amp-shake)
  - [Watercolor](#watercolor)
  - [Masks, gradient map and blending](#masks-gradient-map-and-blending)
  - [LUT](#lut)
  - [Layers](#layers)
  - [Datamosh](#datamosh)
  - [Pixel Sort](#pixel-sort)
  - [Slit-Scan](#slit-scan)
  - [Model Depth](#model-depth)
  - [Depth effects](#depth-effects)
  - [GPU depth (optional)](#gpu-depth-optional)
  - [HUD](#hud)
  - [3D scenes](#3d-scenes)
  - [Branches (particle effect)](#branches-particle-effect)
  - [Gaussian Splats](#gaussian-splats)
  - [Cinematic Zoom](#cinematic-zoom)
- [Export](#export)
- [Preferences](#preferences)
- [Prerequisites](#prerequisites)
  - [Arch Linux](#arch-linux)
  - [Ubuntu / Debian (24.04+)](#ubuntu--debian-2404)
  - [Fedora](#fedora)
- [Download](#download)
  - [Linux (AppImage)](#linux-appimage)
  - [Windows](#windows)
- [Build](#build)
- [Run](#run)
  - [Trimming, fades and clip audio](#trimming-fades-and-clip-audio)
  - [Shuffle](#shuffle)
- [Supported formats](#supported-formats)
- [License](#license)

---

## How it works

kaos::reactor analyzes the audio offline before playback begins. It runs a 2048-point FFT at 60 fps hops and measures eight sources per frame: five frequency bands (**Lows**, **Low-mids**, **Mids**, **High-mids**, **Highs**), the **Full** spectrum, its **Brightness** (spectral centroid) and its **Change** (spectral flux). Each source has a level and two kinds of events, found by one detector for all of them: **hits** (quick rises of the source) and **accents** (hits far above the hits around them, such as the band coming back in after a stop). Every audio input of every effect picks its source, level, hits or accents (see [Audio bands](#audio-bands)); the values are packed into a GPU uniform buffer each frame and drive the shaders that apply the effects in real time to the source image.

The timeline scrubber previews any moment of the audio-visual sync before committing to an export. Export pipes raw RGBA frames to ffmpeg via stdin, muxing the original audio into the final MP4.

---

## Effects

The examples below all start from the same photograph, shown here without effects. Each example is one frame of a short export with a song, taken where the effect shows clearly:

<img src="doc/effects/original.jpg" width="320" alt="original">

All effects are off by default. Enable any combination with the checkboxes under **2D EFFECTS** in the right panel. The effects sit in two lists, **Warps** (which move where the picture is read from) and **Color** (which change the colours read); within each list they run from top to bottom, and dragging an effect changes its place.

Each enabled effect exposes two sliders:

- **Intensity** — how strongly the effect reacts to the audio.
- **Feedback** — controls what the effect reads as its source. At 0 it reads the base image; at 1 it reads the output of the previous rendered frame; in between it blends the two. Setting feedback above 0 causes an effect to feed back on its own output across frames, producing accumulation and self-reinforcing loops. UV warp effects with feedback zoom or distort the previous frame rather than the source image, which creates infinite tunnel and liquid-metal effects. Colour and texture effects with feedback apply to the previous frame's colours, which causes saturation, brightness, glows, and similar effects to accumulate over time.

The **Trails** effect is complementary to per-effect feedback: rather than changing what an effect reads, Trails blends the final rendered output with the previous frame using an audio-reactive decay — trails fade faster when the audio is louder. The decay prevents runaway accumulation and gives the feedback loop a natural rhythm. Trails and per-effect feedback can be combined freely.

### Audio bands

**How the song is measured.** Sixty times a second, kaos::reactor measures eight sources: five frequency bands (**Lows**, **Low-mids**, **Mids**, **High-mids**, **Highs**), the **Full** signal, its **Brightness** and its **Change**. Each source gives a **level**, which varies smoothly, and two kinds of events, **hits** and **accents**. In musical terms, Lows follows the kick and the bass, Mids the voice and most instruments, Highs the cymbals and the air; Full is the whole song; Brightness rises when the sound turns brighter rather than louder; and Change spikes on any new sound, even a quiet one, so its hits come thick and fast.

- **Levels.** The level of a band is the energy of the song between the band's edges, from a 2048-point spectrum (the square root of the summed power, so that it follows loudness). The Full level is the loudness of the whole signal, Brightness is the spectral centroid (where the sound's weight lies along the frequencies), and Change is the spectral flux (how much the spectrum grew since the frame before). Each source is then scaled by its own loudest moment in the song, so every level runs from 0 to 1. A level therefore says how loud a band is compared with the rest of the same song, not compared with the other bands: a quiet hi-hat track still reaches 1 in Highs at its loudest point.
- **Hits.** For each band, the song is band-pass filtered between the band's edges and an envelope follows it (2 ms to rise, 50 ms to fall). The **rise** is how much the envelope grew, in log level, over the last 1/30 second. A hit is a peak of the rise that is at least the **Hit level** share of the strongest rise within two thirds of a second around it, comes at least the **Hit gap** after the previous hit, and occurs while the band is not silent (above 3% of its loudest). Brightness and Change find their hits from the rise of their own level. Each hit also has a **strength**, compared with the source's typical strong hit (the 90th percentile), which some effects use to scale their response.
- **Accents.** An accent is a rise far above the rises around it (more than 1.5 standard deviations above their mean within a third of a second, plus a margin), at least a quarter of a second after the last accent: typically a band coming back in after a stop, or the first hit of a drop. Accents have no settings.

**The settings.** **Edit → Preferences → Audio Bands** holds a table with one row per source:

| Column | Range | What it sets |
|---|---|---|
| **From** | 10–22000 Hz | The lower edge of a band, which is also the upper edge of the band below it. **Top of Highs**, under the table, is the upper edge of Highs. The edges always stay in order, at least 10 Hz apart. Full covers the whole range from the lower edge of Lows to the top of Highs; Brightness and Change have no edges. |
| **Hit gap** | 10–2000 ms | The shortest time between two hits of the source. A longer gap ignores hits that follow too closely, for example the second stroke of a flam or a fast hi-hat pattern. |
| **Hit level** | 5–100% | How strong a rise must be, as a share of the strongest rise within two thirds of a second, to count as a hit. Lower values find more hits, including quiet notes; higher values keep only the strongest. |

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

The settings belong to the open project and are saved with it. After an edit, the song is analysed again once the settings have been left unchanged for 0.6 seconds, and every effect follows the new levels and hits at once.

**Adjusting the bands to a song.**

- To isolate the kick drum, set the **From** of Low-mids to just above the kick (often 100–120 Hz), so that Lows holds the kick alone and the bass guitar moves into Low-mids.
- To have an effect follow the snare, use Mids or High-mids hits, whichever band holds the snare's crack in that mix, and raise the band's **Hit gap** so that ghost notes do not count.
- For one hit per beat, set the **Hit gap** of the source to a little less than the time between beats (for example 400 ms at 120 BPM, where beats are 500 ms apart).
- If an effect reacts too often, raise **Hit level**; if it misses quiet passages, lower it.
- In dense music, such as metal, Full hits fall almost anywhere: Lows or Low-mids hits follow the drums more closely.

**Spin.** Under the table, **Pace** (the Full level by default) and **Push** (Full hits) set what speeds up every spin and flow: Hypnosis, Hypno Rings, the tunnels, mask flow, the gradient cycle and layer spin. Like the inputs of the effects, both can be given another source.

**What the effects receive.** Every effect lists its audio inputs under **Audio** in its panel: for each, a **source**, its **Level**, **Hit** or **Accent**, and an amount (0–200%). A Level input passes the level times the amount. A Hit or Accent input gives a pulse of the amount that decays after each event (with a time constant of about 0.12 s for most inputs, or the effect's own **Hit Decay** or **Pulse Decay** slider in Bad TV, Hypnosis, Hypno Rings and Checker Tunnel), or a flash on the event's frame only, depending on the input; a Level picked for a pulse makes it follow the level instead. Event inputs (Datamosh's Trigger, Strip Offset's Step, Pixel Sort's Break, the HUD's Count, ...) take hits or accents only, and can be **Off**.

The tables below name the default audio input of each effect; every one can be changed in the effect's **Audio** rows.

### UV warp effects

These distort the sampling coordinates before the image is read. The **Warp Scale** slider at the top of the effects panel is a global frequency multiplier that applies to Wave Warp, Displacement Warp, Perlin Warp, and Polar Warp simultaneously — higher values produce finer, more textural distortion.

| Example | Effect | What it reacts to |
|---|---|---|
| <img src="doc/effects/wave-warp.jpg" width="200" alt="wave warp"> | **Wave Warp** | Sinusoidal UV distortion driven by lows |
| <img src="doc/effects/displacement-warp.jpg" width="200" alt="displacement warp"> | **Displacement Warp** | Independent X/Y sinusoidal displacement driven by lows |
| <img src="doc/effects/perlin-warp.jpg" width="200" alt="perlin warp"> | **Perlin Warp** | Smooth noise-field distortion driven by mids |
| <img src="doc/effects/barrel-lens.jpg" width="200" alt="barrel lens"> | **Barrel Lens** | Radial lens distortion — lows pushes edges outward |
| <img src="doc/effects/ripple.jpg" width="200" alt="ripple"> | **Ripple** | Radial sine waves emanating from center, driven by lows |
| <img src="doc/effects/polar-warp.jpg" width="200" alt="polar warp"> | **Polar Warp** | Converts to polar coordinates and perturbs radius by angle, driven by mids |
| <img src="doc/effects/kaleidoscope.jpg" width="200" alt="kaleidoscope"> | **Kaleidoscope** | Folds the frame into 6 mirrored segments; rotation speed scales with intensity |
| <img src="doc/effects/pixelate.jpg" width="200" alt="pixelate"> | **Pixelate** | UV quantization — lows pulses the block size |
| <img src="doc/effects/zoom-pulse.jpg" width="200" alt="zoom pulse"> | **Zoom Pulse** | Radial zoom with the Full level, jumping on Full hits |
| <img src="doc/effects/twist.jpg" width="200" alt="twist"> | **Twist** | Rotates the picture more the farther it lies from the centre, with the Full level, and twists further on Full hits |
| <img src="doc/effects/shatter.jpg" width="200" alt="shatter"> | **Shatter** | Cuts the frame into a grid of shards (more shards at higher Intensity) that drift apart with the Full level and fly apart on hits |
| <img src="doc/effects/mirror.jpg" width="200" alt="mirror"> | **Mirror** | Reflects the picture across an axis through the centre; the axis turns with Brightness, and the reflection snaps in on hits |
| <img src="doc/effects/tunnel.jpg" width="200" alt="tunnel"> | **Tunnel** | Zooms toward the centre with the Full level, jumps forward on hits, and turns with Brightness |
| <img src="doc/effects/strip-offset.jpg" width="200" alt="strip offset"> | **Strip Offset** | Cuts the frame into horizontal or vertical strips (**Strips**: 4 to 64); on each hit some jump sideways, further with louder lows (**React**) |
| <img src="doc/effects/depth-parallax.jpg" width="200" alt="depth parallax"> | **Depth Parallax** | A 2.5D camera move over the depth ([Depth effects](#depth-effects)) |

**Fractal warps** displace the picture along the shape of a fractal, so its outline appears drawn in the image itself. Each has **Intensity** (how far the picture is displaced), **Feedback** and **Scale** (how much of the fractal fills the frame).

| Example | Effect | What it does |
|---|---|---|
| <img src="doc/effects/julia-set.jpg" width="200" alt="julia set"> | **Julia Set** | The Julia set of the constant set by **C Real** and **C Imag**; the constant circles with the Full level, so the shape changes with the music |
| <img src="doc/effects/burning-ship.jpg" width="200" alt="burning ship"> | **Burning Ship** | The Burning Ship fractal; the Full level zooms into it |
| <img src="doc/effects/newton-fractal.jpg" width="200" alt="newton fractal"> | **Newton Fractal** | The basins of Newton's method for the three cube roots of one, which pull the picture into a three-fold symmetric pattern; it reacts to the music only through automation of its sliders |

### Colour effects

| Example | Effect | What it reacts to |
|---|---|---|
| <img src="doc/effects/hue-shift.jpg" width="200" alt="hue shift"> | **Hue Shift** | Rotates image hue with Brightness |
| <img src="doc/effects/saturation.jpg" width="200" alt="saturation"> | **Saturation** | Pumps colour saturation with the Full level |
| <img src="doc/effects/brightness.jpg" width="200" alt="brightness"> | **Brightness** | Flashes luminance on Full hits, scales with the Full level |
| <img src="doc/effects/posterize.jpg" width="200" alt="posterize"> | **Posterize** | Quantizes colours to fewer levels as Change rises |
| <img src="doc/effects/solarize.jpg" width="200" alt="solarize"> | **Solarize** | Inverts pixels above a brightness threshold that the Full level lowers (Sabattier effect) |
| <img src="doc/effects/duotone.jpg" width="200" alt="duotone"> | **Duotone** | Remaps the image to two complementary hues turned by Brightness — the palette shifts with frequency content |
| <img src="doc/effects/channel-swap.jpg" width="200" alt="channel swap"> | **Channel Swap** | Rotates R→G→B colour channels on Full and Change hits |
| <img src="doc/effects/invert.jpg" width="200" alt="invert"> | **Invert** | Inverts the colours; **Intensity** mixes the inverted picture in |
| <img src="doc/effects/greyscale.jpg" width="200" alt="greyscale"> | **Greyscale** | Removes the colour; **Contrast** flattens (below 100) or strengthens (above 100) the grey tones |

### Glow, texture, and atmosphere

| Example | Effect | What it reacts to |
|---|---|---|
| <img src="doc/effects/glow.jpg" width="200" alt="glow"> | **Glow** | Multi-sample bloom driven by the Full level |
| <img src="doc/effects/edge-glow.jpg" width="200" alt="edge glow"> | **Edge Glow** | Sobel edge detection — edges expand and brighten with lows and hits |
| <img src="doc/effects/emboss.jpg" width="200" alt="emboss"> | **Emboss** | Directional relief highlight driven by highs; angle rotates slowly over time |
| <img src="doc/effects/erode-dilate.jpg" width="200" alt="erode dilate"> | **Erode / Dilate** | Morphological effect — loud audio dilates (grows) bright regions, quiet audio erodes (shrinks) them |
| <img src="doc/effects/scanlines.jpg" width="200" alt="scanlines"> | **Scanlines** | Horizontal darkening bands; depth pulses with lows |
| <img src="doc/effects/vignette.jpg" width="200" alt="vignette"> | **Vignette** | Edge darkening that pulses with the Full level |
| <img src="doc/effects/chroma-split.jpg" width="200" alt="chroma split"> | **Chroma Split** | Radial R/B channel separation driven by highs and Change hits |
| <img src="doc/effects/film-grain.jpg" width="200" alt="film grain"> | **Film Grain** | Temporal noise scaled by Change |
| <img src="doc/effects/glitch.jpg" width="200" alt="glitch"> | **Glitch** | Row-shift chromatic aberration on hits and Change hits |
| <img src="doc/effects/pixel-melt.jpg" width="200" alt="pixel melt"> | **Pixel Melt** | Pixelates the image, then smears random blocks down the screen; smears run faster with loudness and hits |
| <img src="doc/effects/edge-bleed.jpg" width="200" alt="edge bleed"> | **Edge Bleed** | Edges in the image run down the screen like wet paint; runs flow faster with loudness and hits |
| <img src="doc/effects/depth-fog.jpg" width="200" alt="depth fog"> | **Depth Fog** | Fog that thickens with distance ([Depth effects](#depth-effects)) |
| <img src="doc/effects/bad-tv.jpg" width="200" alt="bad tv"> | **Bad TV** | Analogue television interference: rolling, tearing lines, snow and colour bleed. **Reactivity** sets how far the Full level drives it (0 constant), **Hit** how much reception each Full hit loses, and **Hit Decay** how long the picture takes to recover |
| <img src="doc/effects/voronoi.jpg" width="200" alt="voronoi"> | **Voronoi** | Breaks the picture into a mosaic of cells, each filled with the colour at its seed. **Density** sets the number of cells, **Edge** the darkness of the borders between them, and **Motion** how fast the seeds drift and how strongly the music moves them. **Points** places the seeds at random or on features of the picture (**Image (raw)**, or **Image (composite)** for the picture with the effects before it) |
| <img src="doc/effects/trails.jpg" width="200" alt="trails"> | **Trails** | Blends each frame with the one before, so moving parts leave trails; loud passages clear them faster ([Effects](#effects)) |

> **Note:** Glitch and Chroma Split share the texture sampling stage. When both are enabled, Glitch takes priority since it already includes its own channel split.

### Hypnotic patterns

Three Color effects lay a moving pattern over the picture and warp the picture with it. Each has **Intensity**, **Feedback**, a pattern-strength slider (0 shows only the warped picture, 100 deep black bands), a **Speed** that the music accelerates (see **Pace** and **Push** in [Audio bands](#audio-bands)), a **Pulse** that each Full hit sets off and a **Pulse Decay** for how long the pulse takes to fade (0.05 to 1 s).

<img src="doc/effects/hypnosis.jpg" width="260" alt="hypnosis"> <img src="doc/effects/hypno-rings.jpg" width="260" alt="hypno rings"> <img src="doc/effects/checker-tunnel.jpg" width="260" alt="checker tunnel">

- **Hypnosis** — a spiral of **Arms**, wound as tightly as **Twist**, that spins over the picture and swirls it; hits throb the spiral and the Lows level makes it breathe. **Bands** is the pattern strength.
- **Hypno Rings** — concentric **Rings**, each turning about its own off-centre axis (**Offset**) at its own rate, so the rings slide through one another; **Drift** makes the centre wander and **Seed** picks another set of axes. Hits expand the rings. **Bands** is the pattern strength.
- **Checker Tunnel** — a checkerboard tunnel that streams toward the viewer: **Segments** checks around it, **Depth** rows along it, **Twist** spirals them, **Curve** bends the tunnel and **Fog** darkens its far end. Hits bulge the walls and the Lows level makes them breathe. **Checks** is the pattern strength.

### Stained Glass

Turns the finished picture into a window lit from behind (at the end of the Color list in **2D EFFECTS**). A lamp behind the picture shines through its light areas, dark areas block it like leading, and the coloured beams carry on into smoke in front of the picture. It works in 2D and both 3D render modes, and is included in exports.

<img src="doc/effects/stained-glass.jpg" width="320" alt="stained glass">

Drag it to choose where it sits in the effect order: effects above it change the window the light shines through, effects below it change the lit picture, beams and smoke. It can also be dragged into the Warps list, so warps below it bend the beams. It starts out last.

- **Light** — directional (parallel, like the sun) or spot. Set its position, pan, tilt, cone, softness, colour and brightness. **Music** sets how far loudness and hits drive the brightness.
- **Glass** — **Threshold** is how light an area must be to let light through, **Tint** how strongly the picture colours the beams, **Backlight** how much the picture is lit only from behind.
- **Smoke** — a simulated gas: hot smoke pours in below the frame, rises, curls, cools and thins out, and casts shadows down the beams. Set its colour, density, rise, turbulence, fade and wind, plus an even **Haze**. **Music** sets how far lows, loudness, highs and hits push it around.

It works best with pictures that have strong light and dark areas; the Voronoi effect with **Edge** turned up makes any picture look leaded.

### Amp Shake

Films the picture with a camera that the music rattles, like a phone next to a very loud amp (at the end of the Color list in **2D EFFECTS**). It follows the song's actual low-frequency waveform rather than a hit or loudness level. The picture is exposed row by row from the top, so a low note bends it into waves instead of only moving it, and each row blurs along the path it took. It needs a song loaded, works in 2D and both 3D render modes, and is included in exports.

<img src="doc/effects/amp-shake.jpg" width="320" alt="amp shake">

Like Stained Glass, it can be dragged anywhere in Color or Warps: effects above it are shaken, effects below it are applied to the shaken picture.

- **Intensity** — how far the loudest notes throw the picture.
- **Ripple** — 0 shakes the picture as one solid piece; higher bends it into more, tighter waves.
- **Blur** — motion blur along the shake.
- **Angle** — direction of the shake: 0 is sideways, 90 up and down.
- **Resonance** — 0 follows all of the low end; higher makes the camera ring on certain notes and hold still on others.

### Watercolor

Repaints the picture or video in watercolor (in the Color list in **2D EFFECTS**). Each frame is simplified into washes that seed wet paint, which then keeps flowing and bleeding; lows stirs it, and hits drop water and color into it. Works in 2D and both 3D render modes, and is included in exports. Drag it anywhere in Color or Warps: it paints everything above it.

<img src="doc/effects/watercolor.jpg" width="320" alt="watercolor">

- **Brush** — size of the washes.
- **Wetness** — how far paint flows and bleeds.
- **Follow** — how quickly the paint catches up with the picture. Raise it for fast video.
- **Blooms** — spots of the picture's own colors that burst open on hits.
- **Edges**, **Paper**, **Pigment** — dried rims, paper texture, strength of the paint.
- **Coverage** — how much of the paper is painted. Automate it from 0 to 100 to have the picture paint itself in.
- **Music** — how much the song drives it.

### Masks, gradient map and blending

A mask is a region of the frame, such as a circle, the bright parts of the picture or the distant part of the scene. An effect limited to a mask applies only inside it, or only outside it. Three masks are available, and any number of effects can share one.

**Using a mask:**

1. In **2D EFFECTS**, tick **Masks** to open the mask settings. The checkbox only shows the settings; the masks work whether it is ticked or not.
2. Under **Mask 1**, pick a **Shape** (listed below) and set its controls, for example **Centre X/Y** and **Radius** for a circle, or **Luma Low** and **Luma High** for a key or a depth range.
3. Set **Show** to **Mask 1** to see the mask over the dimmed picture while adjusting it, or to **All** to see every mask in its own tint. Set **Show** back to **Off** when done; the overlay never appears in exports.
4. Open the effect to be limited and set its **Mask** row: **Mask** to **Mask 1**, **Invert** to apply the effect outside the mask instead of inside, **Blend** for how the effect combines with the picture under it, and **Opacity** for how much of it shows.
5. Raise **Softness** for a gradual edge, and **React** to make the music swell and pulse the mask.

For example, Pixel Sort limited to a Model Depth mask with Luma Low at 45 and Luma High at 60 sorts only the background, and Glitch limited to an inverted Circle leaves a calm centre surrounded by noise.

<img src="doc/effects/mask-circle.jpg" width="320" alt="mask circle"> <img src="doc/effects/mask-portal.jpg" width="320" alt="mask portal">

*Left: Invert limited to a Circle mask. Right: Pixel Sort limited to a Portal mask.*

Each mask has a **Shape**:

- **Portal** — an organic blob whose rim flows and swells; **Noise** sets how ragged the rim is, **Lobes** how many bulges it has, **Flow** how fast they move.
- **Circle**, **Ring** — at **Centre X/Y** with **Radius**; a ring is **Width** wide.
- **Luma Key** — the parts of the picture between **Luma Low** and **Luma High** (the sky, the fog, a light source); hits open the key wider.
- **Luma Depth** — a pseudo-depth for scenes where haze grows with distance (fog, mist, aerial perspective): the brightness smoothed over a wide area (**Softness** widens it), near at **Luma Low** and far at **Luma High**; **Invert** for dark distances. Keying by it puts an effect only into the distance or only onto the foreground, and as the **Gradient Map** source it colours by depth (**Spread** bends the ramp). It is an estimate from brightness, not measured depth: a bright object up close reads as far.
- **Model Depth** — depth from the Depth Anything V2 Small model, computed once per clip ([Model Depth](#model-depth)), near at **Luma Low** and far at **Luma High**; **Softness** feathers it. Unlike Luma Depth it tells a near trunk from the fog behind it, and as the **Gradient Map** source it colours by depth. On a clip whose depth has not been computed the mask is empty, and the status bar says so.
- **Image Edges** — near the edges in the picture, **Width** wide.
- **Frame Edge** — a band around the border of the frame.

**Softness** feathers the edge, and **React** sets how much the lows swells the shape and hits pulse it. **Show** draws one mask over the dimmed picture while setting it up, or **All** of them at once, each in its own tint (Mask 1 pink, Mask 2 cyan, Mask 3 amber) with a line along its edge.

Every colour effect and warp has a **Mask** row: **Mask** picks the mask it applies inside (**Invert** for outside), **Blend** how it combines with the picture under it (**Normal**, **Screen**, **Add**, **Multiply**, **Difference**, **Overlay**, **Soft Light**) and **Opacity** how much of it shows. Invert with a soft mask makes a soft inversion; a masked warp bends only the inside of the mask. The stage effects (Watercolor, Datamosh, Pixel Sort, Slit-Scan, Stained Glass, Amp Shake, Depth of Field) have the same row: the stage's result is blended over the picture before it through the mask, so with a Model Depth mask Pixel Sort can sort only the background. **3D Effects → Scene over the picture** is the row for the whole 3D scene (objects, splats, particles, branches and fluid together), blended over the picture behind it.

| Example | Effect | What it does |
|---|---|---|
| <img src="doc/effects/gradient-map.jpg" width="200" alt="gradient map"> | **Gradient Map** | Recolours the picture through a gradient of up to eight stops: a preset (**Heat Map**, **Infrared**, **Ember**, **Ice**, **Toxic**, **Dusk**) or **Stops** typed as `#rrggbb@position`, comma separated. **Source** picks along it by the brightness or by the distance from a mask edge (**Spread** sets how far it reaches, **Luma** how much the picture textures it). **Cycle** scrolls the colours with the music; **React** sets how far hits push them. Duotone is unchanged. |
| <img src="doc/effects/lut.jpg" width="200" alt="lut"> | **LUT** | Grades the colours through a lookup table, loaded from a `.cube` file or matched to a reference picture ([LUT](#lut)) |
| <img src="doc/effects/mask-glow.jpg" width="200" alt="mask glow"> | **Mask Glow** | A halo around a mask's edge with a thin chromatic, iridescent rim: **Glow**, **Glow Reach**, **Fringe**, **Glow Hue** and **Glow Sat** in the mask's settings. The lows and hits swell it by the mask's **React**. |

### LUT

A LUT (lookup table) is a colour grade stored as a table: for every input colour it gives the output colour. kaos::reactor uses a 3D LUT, a cube of 33 × 33 × 33 entries indexed by red, green and blue, and blends between the entries for the colours in between. Any grade that changes colours independently of where they are in the frame (a film look, teal-and-orange, a bleach bypass, a faded print) can be stored this way and applied to any picture in one step.

<img src="doc/effects/lut.jpg" width="320" alt="lut">

A `.cube` file is the common text format for such a table, introduced by Adobe and read by nearly every video, photo and colour grading program (DaVinci Resolve, Premiere Pro, Final Cut Pro, OBS, Photoshop, ffmpeg's `lut3d` filter). A `.cube` file is used to apply the same grade in several programs, to share a look, or to use one of the many published film-emulation LUTs.

The **LUT** effect (in the Color list of **2D EFFECTS**) applies a LUT to the picture. **Intensity** mixes the graded picture in. A LUT comes from one of two places:

- **Load .cube** reads a `.cube` file made elsewhere.
- **A reference picture** builds the LUT inside kaos::reactor, with no other program: the colours of the picture move toward those of the reference.

**Making a LUT from a reference picture:**

1. Enable **LUT** and open its panel.
2. Drop a picture on the LUT panel, from the file manager or from the media box, or pick one with **Reference picture…**. For a video, frames from across the whole video are used.
3. kaos::reactor matches the media frame showing now to the reference, in the Oklab colour space: the lightness by its distribution (so the shadows, midtones and highlights take the reference's levels), and the colour, at each lightness, by its mean and spread (so the tint and the saturation follow the reference). The panel shows the reference, and the frame before and after.
4. **Match** sets how far the colours move toward the reference, and **Re-match** matches again to the frame showing now, for example after moving the playhead to a more typical frame.
5. **Save .cube…** writes the table as a `.cube` file, so the same grade can be loaded in another program or another project.

The project keeps the `.cube` path, or the matched table and a small copy of the reference picture.

### Layers

Two overlay layers (**Layers** in **2D EFFECTS**) draw images or videos over the main media. **Layers** switches both on and off, like any effect's checkbox, and each layer has its own checkbox as well; a layer draws only while both are on. Turning a layer on shows its lane under the media lane; drop images or videos on it from the staging box, and move, trim and fade its clips as on the media lane. Each layer has:

- **Place** — **Below Effects**: the layer joins the picture before the warps and colour effects, so they apply to it. **Over Effects**: drawn over them. Datamosh and the other stage effects apply to both.
- **Fit** — **Fill** covers the frame at zoom 100; **Fit** shows all of the layer.
- **Blend** and **Opacity** — as for an effect; **Screen** drops a dark background (fire, smoke, light leaks).
- **Mask** — shows the layer only inside a mask (**Invert** for outside), e.g. another video inside a portal.
- **Centre X/Y**, **Zoom**, **Rotate**, **Spin** — framing; Spin turns it continuously, faster with louder music.
- **React** — how much the lows and hits pulse its opacity and size.

Overlapping clips on a layer's lane cut half way through the overlap. Layer videos are decoded frame by frame for their time, so exports match the preview.

### Datamosh

Plays the picture as a video that has lost its keyframes (in the Color list in **2D EFFECTS**). Every frame is coded the way a video encoder codes a P-frame: a motion vector for each macroblock and a quantised residual for what the motion cannot explain. The frames are then decoded onto a picture that is no longer refreshed. Works in 2D and both 3D render modes, and is included in exports. Drag it anywhere in Color or Warps: it moshes everything above it, so warps, feedback and video above it supply the motion.

<img src="doc/effects/datamosh.jpg" width="320" alt="datamosh">

A mosh starts on a hit, smears for a while, then the clean picture returns. The controls come in five groups:

- **Trigger** — **Start on** picks the hits that start a mosh, from any band (Lows or Low-mids hits suit dense music such as metal, where Full hits are irregular and Change hits fire almost every frame). **Probability** is the chance that a hit starts one; a new mosh waits until the last is over. **Also start on** adds more hits. **Mosh between clips** melts one clip on the timeline (or a shuffle jump) into the next instead of cutting; with Start on set to Off, only those moshes happen. **Refresh** brings the clean picture back now.
- **Duration** — **Seconds** or **Beats**. In seconds, louder hits last longer, and **Loud parts extend it** keeps it going through a build or a drop. In beats, it lasts so many of the **Beats from** hits, and **End on downbeat** runs it on to the first beat of the next bar. **Loudness sets size** sets how much the loudness at the hit makes the mosh longer, stronger and blockier.
- **Smear** — **Style**: **Melt into next picture** (the old picture is dragged along by the new motion and melts into it), **Bloom** (one moment's motion repeats, so the picture smears further and further) or **Both** (each mosh does one or the other; with Also start on, those hits bloom and the others melt). **Smear strength** sets how far the picture is dragged, **Block size** the size of its blocks, **Bleed-through** how much of the new picture shows through, **Fresh blocks** how often single blocks of the new picture pop in, **Compression** how blocky and blurred the colour gets, and **Drift** moves the picture by itself with the music, so still pictures smear too.
- **Accents** — while a mosh runs, each **Motion Surge** hit (Full hits by default) jolts the smear in a new direction, and each **Slam** (Lows accents by default: the band slamming back in after a stop) shoves it hardest; the slider sets how hard. Each **Block Jitter** hit (Change hits by default) shakes the blocks.
- **Recovery** — **Return**: how the clean picture comes back (and how the next clip arrives): **Snap** (all at once, the default), **Melt** (in blobs, colour first), **Pull Apart** (torn open from a point), **Wipe** (wiped across a growing smear), **Blocks** (block by block), **Glitch** (a burst of scrambled blocks) or **Random**. **Return time** is the share of the mosh spent on it.

### Pixel Sort

Along every row or column (**Along**), runs of pixels whose brightness, hue, saturation or Model Depth (**Sort By**) lies between **Low** and **High** are sorted by it (**Order**: ascending or descending), so they streak into smooth ramps while the rest of the picture stays where it is. **Length** caps the runs, as a share of the line, by breaking them at random. **Music** sets how far the lows and hits widen the range and lengthen the runs, and each hit breaks the runs up anew. **Amount** mixes the sorted picture in. A stage effect like Datamosh: it sorts everything above it in Color or Warps. It needs compute shaders; without them the picture passes through unsorted.

<img src="doc/effects/pixel-sort.jpg" width="320" alt="pixel sort">

### Slit-Scan

Time displacement: each part of the picture shows it a different time ago, so anything that moves bends and drags across the frame. **Delay By** sets which parts lag: **Rows** (the top is now and the bottom is **Delay** ago, up to a second), **Columns**, **Radial** (the centre is now), **Brightness** (bright parts lag), **Waves** (moving bands, **Waves** of them) or **Depth** (far parts lag, from the Model Depth map). **Direction** swaps which end is now, and **Music** sets how much the lows and hits deepen the delay. A stage effect: it works on everything above it, and on a still picture only where something above it moves (a warp, a layer, feedback).

<img src="doc/effects/slit-scan.jpg" width="320" alt="slit scan">

### Model Depth

Model Depth estimates how far away each part of the picture is with [Depth Anything V2 Small](https://github.com/DepthAnything/Depth-Anything-V2), run through [ONNX Runtime](https://onnxruntime.ai). It is computed once per clip, before playing or exporting, and then read back with the clip, so exports are reproducible.

1. **Depth → Download Depth Model** shows the model's licence (Apache-2.0) and downloads it (99 MB) into `~/.cache/kaos-reactor/models/depth-anything-v2-small.onnx` (on Windows `%LOCALAPPDATA%\kaos-reactor\cache\models\`). The file is the onnx-community export of the official weights, pinned to [revision 4472b73](https://huggingface.co/onnx-community/depth-anything-v2-small/tree/4472b7362082ad9968fee890ca0f1e5aca36b93d), and is checked against its sha256 (`afb6a5c2…1a0df10c`). On a machine without network access, download [`onnx/model.onnx`](https://huggingface.co/onnx-community/depth-anything-v2-small/resolve/4472b7362082ad9968fee890ca0f1e5aca36b93d/onnx/model.onnx) elsewhere and pick it with **Depth → Use a Downloaded Depth Model**. Only the Small model is accepted: Depth Anything V2 Base, Large and Giant are licensed CC-BY-NC-4.0 (non-commercial) and are refused.
2. **Depth → Compute Model Depth** computes the depth of every clip on the media timeline that has none yet, in the background. Its window says what runs while it works: the model and the size it sees, the ONNX Runtime version and the device (the GPU by name, or the CPU and its threads, and why not the GPU), each step as it happens (loading ONNX Runtime and the model, warming up), and the clip and frame it is on with the time left; **Cancel** stops it. When it finishes, the same window summarizes what was computed: the clips, frames and model runs, the total time and the time per frame, the model and the device it ran on, the size of the depth maps, the folder they were saved in, and any clip that failed. **Model runs** sets how often the model runs (every frame, or 15, 10 or 5 times a second; the frames between are blended from the depth either side), **Detail** the size the model sees (364, 518 or 756 pixels on the shorter side; 518 is what it was trained at), and **Smoothing** how much each depth map is blended with the one before, which takes out the frame-to-frame flicker of a single-picture model. The settings are saved in the project.
3. Pick **Model Depth** as a mask's **Shape**, turn on a [depth effect](#depth-effects), or pick **Depth** as Pixel Sort's **Sort By** or Slit-Scan's **Delay By**. Without a computed depth map these say **Compute Model Depth first** in their panel and do nothing (the depth effects can use **Luma Depth**, the picture's smoothed brightness, instead).

The depth of each clip is a lossless grey video (white far) in `~/.cache/kaos-reactor/depth/`, named after the clip, about 3 MB per second of video. Changing the clip file or a setting computes it again.

Times on the 12 s, 854×480 fog forest test clip (360 frames), Normal detail:

| | Per model run | Every frame | 10 per second |
|---|---|---|---|
| CPU (Intel Core i9-14900K, bundled ONNX Runtime) | 480 ms | about 3 min | 62 s |
| GPU (NVIDIA RTX 5060 Ti, CUDA) | 50–60 ms | 22 s | 13 s |

The CPU and GPU results differ by less than 0.1 of 255 grey levels.

### Depth effects

Each reads the Model Depth map (or, with **Depth: Luma Depth**, the picture's smoothed brightness, bright being far) and has the usual automation lanes, audio inputs and Mask row.

<img src="doc/effects/depth-fog.jpg" width="260" alt="depth fog"> <img src="doc/effects/depth-parallax.jpg" width="260" alt="depth parallax"> <img src="doc/effects/depth-of-field.jpg" width="260" alt="depth of field">

**Luma Depth or Model Depth.** Luma Depth needs no model: it guesses that bright is far, which holds where haze, fog or sky grows with distance, and it is soft, with no edges between near and far. A bright object up close reads as far, and Depth Parallax cannot tell a near thing from what is behind it. Model Depth measures the scene, with sharp edges around objects; use it wherever the depth has been computed, and Luma Depth for a quick look or to key an effect on brightness on purpose.

- **Depth Fog** (Color) — fog of a **Colour** that begins at the **Start** depth and is thickest at **End**, as thick as **Density**; **Low Lying** thins it toward the top of the frame. Audio: **Thicken** (a Lows level by default) and **Roll In** (on each hit the fog comes nearer), by **Music**.
- **Depth Parallax** (Warps) — the picture is displaced by its depth as a virtual camera moves: **Motion** **Push In** (in and back), **Orbit** or **Sway**, at **Speed**; **Intensity** is the amount. Near things cover what is behind them; the gap they uncover is filled with the surface behind them, stretched, never black. **Edges**: **Zoom In** (the default) zooms only enough to keep the frame's edges covered, **Stretch** stretches the edge pixels. Audio: **Deepen** and **Pulse** (the camera lunges in on each hit), by **Music**.
- **Depth of Field** (a stage effect) — a lens blur that grows with the distance from the **Focus** depth: **Blur** is the aperture (up to 3.5% of the height), **Near / Far** blurs one side more than the other, and **Pick Focus** then a click on the picture focuses on what is under the pointer. The blur gathers only what can reach each pixel, so a sharp foreground keeps its edges against a blurred background and a blurred foreground spreads over what is behind it. Audio: **Rack** pulls the focus to **Rack To** on each hit, by **Music**.

### GPU depth (optional)

kaos-reactor comes with the CPU-only ONNX Runtime. When a GPU-enabled ONNX Runtime and NVIDIA's CUDA libraries are installed, it uses the GPU instead, about 8× faster, with no rebuild: install them, then restart kaos-reactor. It looks, in this order, for

1. the location set in **Depth → ONNX Runtime** (a directory holding the library, or an unpacked release);
2. an ONNX Runtime GPU release unpacked in `~/.local/share/kaos-reactor/onnxruntime-gpu/` (on Windows `%LOCALAPPDATA%\kaos-reactor\onnxruntime-gpu\`);
3. the system's ONNX Runtime (`/usr/lib/libonnxruntime.so.1` and the like);
4. the CPU-only ONNX Runtime it comes with.

It then tries CUDA (and on Windows DirectML), and if that fails, it runs on the CPU. The window shown when Compute Model Depth finishes, and the status bar, say which was used; **Depth → ONNX Runtime** shows which library was loaded. Run from a terminal, kaos-reactor also prints a line such as

```
Model Depth runs on CUDA (ONNX Runtime 1.32.0 from /home/me/.local/share/kaos-reactor/onnxruntime-gpu/onnxruntime-linux-x64-gpu_cuda13-1.32.0/lib/libonnxruntime.so.1, user GPU directory)
```

or, without a working GPU runtime, `Model Depth runs on the CPU (...): ` and the reason, for example the CUDA library that could not be found.

NVIDIA's CUDA and cuDNN libraries and Microsoft's DirectML are proprietary, so kaos-reactor cannot ship them: they are installed separately, under NVIDIA's and Microsoft's licences.

**What matches what.** The ONNX Runtime 1.32.0 CUDA 13 release (`onnxruntime-linux-x64-gpu_cuda13-1.32.0.tgz`, `onnxruntime-win-x64-gpu_cuda13-1.32.0.zip`) needs the CUDA 13 runtime libraries (cudart, cuBLAS, cuFFT, cuRAND, nvJitLink), cuDNN 9 for CUDA 13, an NVIDIA driver of the R580 branch or newer, and a GPU of the Turing generation (GeForce 16/RTX 20) or newer. For older GPUs or drivers, the CUDA 12 release (`…-gpu_cuda12-1.32.0`) needs CUDA 12.8 or a later 12.x and cuDNN 9 for CUDA 12. See Microsoft's [CUDA requirements table](https://onnxruntime.ai/docs/execution-providers/CUDA-ExecutionProvider.html#requirements) and NVIDIA's [CUDA release notes](https://docs.nvidia.com/cuda/cuda-toolkit-release-notes/) for the driver versions. Tested with ONNX Runtime 1.32.0 (CUDA 13), CUDA 13.5 libraries, cuDNN 9.29 and driver 620.85 on an RTX 5060 Ti.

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

**Building from source.** `meson setup builddir` uses the system's ONNX Runtime headers if there are any, else downloads Microsoft's CPU-only release (pinned, with its sha256) and installs its library with kaos-reactor. For development, `-Ddepth_gpu=cuda` also downloads Microsoft's CUDA 13 release as a meson subproject and looks there first; it is never installed or packaged, and it still needs the CUDA and cuDNN libraries above. Release packages are built with `-Ddepth_gpu=none`, and their packaging step fails if any CUDA, cuDNN, TensorRT, DirectML or ONNX Runtime GPU provider library is in the package.

### HUD

A heads-up display drawn over the finished picture, after every effect, and included in exports (**HUD** in **2D EFFECTS**). **Text** chooses what it types:

<img src="doc/effects/hud.jpg" width="320" alt="hud">

- **Text** — the text block edited in the panel, typed out line by line (**Typing**); it waits at the end and starts again.
- **C++ code** — kaos-reactor's own source, scrolling like a terminal: passages of 18 to 60 lines from its files, each after a comment naming the file and line, with the indentation kept and keywords, literals and comments told apart in the HUD's colours. The sources are embedded in the program when it is built, so installed copies show them too.
- **Alien glyphs** — an invented script, scrolling like a terminal: an alphabet of 40 to 80 glyphs drawn from strokes on a small grid at one stroke weight on one baseline, words of one to eight glyphs from a lexicon in which some words and some glyphs come back far more often than others, sentence marks, lines of varied length and paragraphs. It copies no existing script or font.

For code and glyphs **Seed** picks the passages, or the alphabet and its words; the same seed gives the same text in the preview and in every export. Both type on without end at the **Typing** speed, and each hit adds a burst of characters set by **Music**. The choice and the seed are saved with the project; projects without them show the text block.

**Readouts** adds a time code, bars for the loudness and the low, mid and high bands, and the hit count. **Marks** draws "+" marks in the corners, or a grid of them (**Grid**); **Frame** draws corner brackets; **Lines** draws rules beside and under the text. **Flicker** sets how often the HUD dims or drops out for a frame, and **Music** how much hits flash it and shove lines of text sideways. **Text Size**, **Text X/Y** and **Opacity** place it. The text is set in Liberation Mono, bundled under the SIL Open Font License (`third_party/fonts`).

### 3D scenes

The right panel's 3D sections add a 3D scene in front of the picture, drawn with the effects and included in exports. **Edit → Preferences → Graphics** chooses rasterized or ray-traced shading ([Preferences](#preferences)).

- **3D ASSETS** — **Load Asset...** (or **File → Open 3D Asset...**, or drag and drop) adds models (`.gltf`, `.glb`, `.obj`) and [Gaussian splat scenes](#gaussian-splats) (`.ply`, `.splat`, `.spz`). **Load Particle Effect...** adds a particle effect, and the **Environment** entry holds the **Sky** (sun elevation, azimuth and intensity), the **Clouds & Fog** and the **Floor**. Each asset has Position, Rotation and Scale, an eye icon to hide it, and **Remove**.
- **Particle effects** — 29 kinds, each a field of GPU particles that the music drives: **Dust**, **Plasma**, **Gravity Wells**, **Nebula**, **Cloud/Fog**, **Fire**, **Smoke**, **Rain**, **Snow**, **Lightning**, **Plasma Arc**, **Wormhole**, **Black Hole**, **Ice Plumes**, **Galaxy**, **Aurora**, **Electron**, **Solar Plasma**, **Wave Surface**, **Magnetic Dipole**, **Liquid**, [Branches](#branches-particle-effect), and particles that follow the strange attractors **Lorenz**, **Rössler**, **Aizawa**, **Thomas**, **Halvorsen**, **Dadras** and **Chen-Lee**. Each sets its spawn rate, lifetime, speed and size; the music sets their turbulence and drift (Full level), field strength and spawn rate (Lows level), bursts (Full hits) and fine ripples (Highs level).
- **LIGHTS** — two directional lights, each with a direction (**Elevation** and **Azimuth**), a colour and an **Intensity**.
- **3D EFFECTS** — what the music does to the scene: **Pulse** swells the models on each hit, **Displacement** pushes their surfaces out by the spectrum, **Camera Shake** jolts the camera on hits, **Emissive** makes the models glow on hits, **Roughness** makes the surfaces glossy with the Highs level, and **Fill Light** brightens the second directional light. **Scene over the picture** is the scene's Mask row ([Masks](#masks-gradient-map-and-blending)).

### Branches (particle effect)

**3D ASSETS → Load Particle Effect → Branches** grows a tree out of points of light (shown in the 3D render modes). Tips feel their way forward, avoid space that is already taken, split and die; nothing follows a preset path. The music sets how fast they grow and how often they split, and hits throw the branches out into veils.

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

- **Scale Pulse** — the splats swell with the lows and on hits.
- **Opacity** — overall opacity. **Opacity React** fades quiet passages and fills in loud ones.
- **Breathing** — the spectrum pushes the scene outward in shells: low notes move the middle, high notes the edges.
- **Scatter** — hits throw the splats apart; they drift back between hits.
- **Color Shift** — the hue follows the brightness of the sound, and hits flash it brighter.

Scenes, their settings and the 3D camera are saved with the project. A scene of 2 million splats adds about 6 ms per 1080p frame on an RTX 5060 Ti.

### Cinematic Zoom

A separate camera-movement effect that runs independently of the audio-reactive effects and the manual pan/zoom controls. It animates purely over the length of the clip — no audio reactivity.

Enable the **Cinematic Zoom** checkbox to reveal two controls:

- **Frame picker** — a grid showing the export frame aspect ratio. Click or drag anywhere inside it to place a crosshair marking the target center point. At the start of the clip the view is exactly where it was set with the mouse; by the end it has smoothly zoomed in and panned so the selected point is centered.
- **Zoom slider** — controls how much magnification is added by the final frame. 0 = pan only (no zoom), 50 = 1.5× zoom, 100 = 2.0× zoom.

The cinematic transform is applied before the interactive pan/zoom, so the two systems remain fully independent and can be used together.

---

## Preferences

**Edit → Preferences** has two tabs:

- **Graphics** — **Shading** of the 3D scene: **Rasterized** (fast, direct lighting) or **Ray traced** (path tracing with shadows and reflections, slower). This setting belongs to the application.
- **Audio Bands** — the band edges and hit detection of the open project ([Audio bands](#audio-bands)), saved with the project.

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

Windows may show a SmartScreen warning ("Windows protected your PC") the first time an unsigned executable runs. Click **More info → Run anyway** to proceed.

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

### Shuffle

**SHUFFLE → Enable shuffle** sets the media timeline aside and jumps between the staged images and videos with the music: on each **Switch On** hit, or after a time without one. **Random** jumps to a random item; otherwise the items play in the order listed, looping.

- **Sensitivity** — how small a change in the music triggers a jump (0 never jumps on hits).
- **Min Time** — the longest an item stays without a hit (at 100, only hits cause a jump).
- **Start Offset** — where a video starts: at 100 anywhere in it, at 0 from its beginning. A video that reaches its end before the next jump moves on to the next item.
- **Speed Rand** — a random playback speed for each clip, from 0.25× to 4×; **Speed Link** ties the speed to the loudness of the music.
- **Glitch** — brief flashes of a random moment elsewhere in the same video; **Glitch Len** caps their length (40 ms to 1 s) and **Glitch Link** ties how often they occur to the loudness of the music.

---

## Supported formats

| Type | Formats |
|---|---|
| Audio | WAV · FLAC · MP3 · OGG · AIFF |
| Image | PNG · JPEG · BMP · TIFF |
| 3D | glTF · GLB · OBJ · Gaussian splats: PLY (plain or compressed) · SPLAT · SPZ |
| Export | MP4 (H.264 + AAC, via ffmpeg) |

---

## License

Copyright (c) 2026 Kristopher Wehage

kaos::reactor is free software: you can redistribute it and/or modify it under the terms of the [GNU General Public License](LICENSE) as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version. It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

Third-party components keep their own licenses. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
