# CutReel: showcase assets

Material for a product page in the style of the Audacity 4 and REAPER sites: a
hero shot, a short pitch, then a set of feature sections that each pair a
headline with a small screenshot.

All captures are from CutReel 0.7.2 (`dev` @ 8c156d2) on Windows 10, dark theme.
The demo footage is synthetic (ffmpeg gradients, a Mandelbrot zoom, cellular
automata), so nothing in it needs a licence or credit.

- `full/`: four whole-window shots, 1920×1018, with the OS title bar removed
- `tiles/`: twenty crops of individual panels at native size, no scaling
- Logo/icon: `resources/branding/CutReel-512.png` (also 256, 128, 64…)

---

## Pitch

**CutReel: a free, open-source non-linear video editor.**
Edit, colour, mix and deliver from one window. Built in C++20 on Qt 6 and
FFmpeg, and composited on the GPU. Runs on Windows, macOS and Linux.

Short variants:
- *Cut. Grade. Mix. Deliver.*
- *A real NLE, no subscription.*
- *Four workspaces, one timeline.*

---

## Hero

| File | What it shows |
|---|---|
| `full/01-edit-workspace.png` | **Use this as the hero.** Edit workspace: media bin, a Mandelbrot frame on the program monitor with a title over it, the full Inspector, and a four-track timeline (titles, picture, linked sound, music bed). |

---

## Feature sections

Each section gives a headline, a sentence of copy, the bullet points behind it
and the assets to use.

### 1. Four workspaces, one project
Edit, Color, Audio and Deliver each bring up the panels that job needs, and
every panel docks, tabs and floats.
- Workspace switcher in the header, plus menus and a status line
- Dockable panels: drag a panel out, tab it, or float it
- Remappable hotkeys and an action manager

**Assets:** `tiles/workspace-switcher.png`, then the four `full/` shots as a carousel or tabbed gallery.

### 2. A timeline built for cutting
Three-point editing, with picture and sound linked, plus a full tool palette.
- Select, blade, trim, slip, hand and zoom tools
- Linked A/V, sync locks, and snap guides that show where an edit will land
- A blade that previews its cut before it makes it
- Multi-select with grouped undo, markers, waveforms on audio clips
- Nesting, multicam (angles, sync, switching), subclips, match frame

**Assets:** `tiles/timeline.png` (wide), `tiles/timeline-tools.png` (a thin strip you can use as an accent)

### 3. An Inspector that fits the clip
Every parameter is a slider and a value side by side, and every one can be keyframed.
- Motion, crop, opacity and blend modes, all keyframable with stopwatches
- Different controls for titles, shapes, adjustment layers and speed
- Pin to clip, Auto-reframe (vertical/square), Stabilise, Speed/Reverse, Time remap, Freeze frame
- Masks: shapes, Bezier pen tool, and mask tracking

**Assets:** `tiles/inspector.png` (tall; works next to the copy)

### 4. GPU playback
The compositor runs on the GPU through Qt RHI (D3D, Metal or Vulkan).
- On a 1080p59.94 timeline the GPU path holds the playhead at 0 frames of offset with no audio underruns
- Render cache, proxies (create or attach), and smart rendering that copies untouched segments at export
- Source and program monitors, with burn-in and safe-area guides

**Assets:** `tiles/program-monitor.png`

### 5. Colour grading
Primary wheels, curves, secondaries and LUTs, arranged as a grade chain.
- Lift/gamma/gain wheels, temperature, tint and saturation
- Grade chain: Primary → Curves → Secondary → Look
- Tone curves, including hue-vs-hue, hue-vs-sat and sat-vs-luma
- HSL qualifier with a mask view, .cube LUTs in and out, vignette
- Colour management: log and HDR footage, wide gamuts, tone mapping
- Shot matching, comparison view, gallery
- Chroma and luma keying with spill suppression

**Assets:** `tiles/color-wheels.png`, `tiles/grade-chain.png`, `tiles/shot-strip.png`, `full/02-color-workspace.png`

### 6. Scopes
Waveform, RGB parade, vectorscope and histogram, with peak, black level and saturation shown as numbers.

**Assets:** `tiles/scope-parade.png` (the strongest of the four), `tiles/scope-waveform.png`, `tiles/scope-vector.png`, `tiles/scope-histogram.png`. These would work as a 2×2 grid.

### 7. Audio mixing
A mixer with per-track EQ and compression, loudness metering and stems.
- Channel strips with pan, faders, mute/solo and live meters
- Parametric EQ and compressor on each track, and on each clip
- EBU R128 loudness measurement and normalisation
- Audio roles/stems (dialogue, music, effects) and auto-ducking
- 5.1-to-stereo fold-down that keeps the dialogue
- Sync detection by timecode or by ear, and music remix to fit a length on the beat

**Assets:** `tiles/mixer.png`, `tiles/channel-strip.png`, `tiles/loudness-stems.png`, `full/03-audio-workspace.png` (captured during playback, so the meters are live)

### 8. Titles and text
- Titles, lower thirds and captions (SRT/WebVTT, with burn-in)
- Title animations: fade, slide, type-on
- Motion graphics templates, and responsive timing so intros and outros survive a trim
- Text-based editing: delete words from the transcript and the cut follows

**Assets:** `tiles/title-presets.png` (small); the hero shot also shows a title on the monitor and on the V2 track

### 9. Delivery
A dedicated Deliver workspace with presets, full encoder settings and a render queue.
- H.264, H.265 and ProRes presets
- Smart render: copy where nothing changed
- Graphics exported with alpha
- Size, bit-rate and duration estimates before you render

**Assets:** `tiles/deliver-settings.png`, `tiles/deliver-presets.png`, `tiles/render-queue.png`, `full/04-deliver-workspace.png`

### 10. Works with other editors
Cuts move both ways between CutReel and other editors.
- OpenTimelineIO
- FCP7 XML for Premiere Pro
- FCPXML for Final Cut Pro
- Command-line tools: `cutreel-otio`, `cutreel-premiere`, `cutreel-finalcut`, `cutreel-render`, `cutreel-probe`

**Assets:** none; this section is text only, or use logos of the formats

### 11. Project management
- Autosave and crash recovery, project versions you can jump between
- Relink, consolidate, transcode on ingest
- Shared projects with an advisory lock and read-only mode
- Review comments and a list to send
- Media browser, metadata search, scene-edit detection

**Assets:** `tiles/media-bin.png`

---

## Footer / download strip
- Windows installer (.exe), macOS (.dmg), Linux (.deb) on the GitHub releases page
- Free and open source: source is Apache-2.0, distributed binaries are GPL-3.0 (see `THIRD-PARTY.md`)
- A "Donate" button is already in the app header; the site could link to the same place

---

## Tile index

| Tile | Size | Section |
|---|---|---|
| workspace-switcher.png | 255×34 | 1 |
| timeline.png | 1260×230 | 2 |
| timeline-tools.png | 460×28 | 2 |
| inspector.png | 425×660 | 3 |
| program-monitor.png | 855×660 | 4 |
| color-wheels.png | 655×600 | 5 |
| grade-chain.png | 655×360 | 5 |
| shot-strip.png | 570×64 | 5 |
| scope-parade / waveform / vector / histogram.png | 655×335 | 6 |
| mixer.png | 580×455 | 7 |
| channel-strip.png | 322×520 | 7 |
| loudness-stems.png | 655×525 | 7 |
| title-presets.png | 655×280 | 8 |
| deliver-settings.png | 1222×560 | 9 |
| deliver-presets.png | 276×250 | 9 |
| render-queue.png | 384×905 | 9 |
| media-bin.png | 445×390 | 11 |

---

## Known gaps and suggested reshoots

- **Real footage.** The synthetic clips look clean, but real footage reads better as
  "video editor", especially for scopes and grading. Any clips would do; reuse the
  layout above.
- **The vectorscope and histogram** are faint on this frame. Parade and waveform are fine.
- **No curve editor close-up.** It sits low in the Inspector and is small at this
  window size. To get one, enlarge the Inspector or float it.
- **No macOS or Linux shots.** Every capture is Windows.
- **Light theme**, if the site wants one: not captured.

## Re-capturing

`capture/` holds the PowerShell helpers used for these shots:
- `pw.ps1`: captures the window with `PrintWindow`, which also picks up the GPU monitor
- `click.ps1`: posts clicks straight to CutReel's window, without moving the real cursor
- `uia.ps1` / `menu.ps1`: switch tabs and run menu items through UI Automation

Launch `cutreel.exe` with the Qt and vcpkg `bin` directories on `PATH`.
