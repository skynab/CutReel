# CutReel: showcase assets

Material for a product page in the style of the Audacity 4 and REAPER sites: a
hero shot, a short pitch, then a set of feature sections that each pair a
headline with a small screenshot.

The full shots, the motion clips and most tiles were taken on 2026-12-24 from
CutReel 0.7.2 (`dev` @ 0b2e6d1) on Windows 10, dark theme. The tiles marked
"0.7.2 @ 8c156d2" in the index below are older and show the earlier demo
footage. All the footage is synthetic, drawn by ffmpeg (a sunset over drifting
hills, a neon grid, a Mandelbrot zoom, an aurora, and a music bed), so nothing in
it needs a licence or credit. `capture/make_footage.py` draws it again.

- `full/`: four whole-window shots, 1920×1017, the window's client area (no OS title bar)
- `tiles/`: twenty crops of individual panels at native size, no scaling
- `motion/`: six short clips, each as an MP4 (H.264, native size) and a GIF
- Logo/icon: `resources/branding/CutReel-512.png` (also 256, 128, 64…)

The pointer in the motion clips is painted in afterwards (see Re-capturing), so it
is the same plain arrow in every clip.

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
| `full/01-edit-workspace.png` | **Use this as the hero.** Edit workspace: media bin, the sunset with the "CutReel" title on the program monitor, the full Inspector, and a four-track timeline (titles, picture, linked sound, music bed). |
| `motion/workspaces.gif` / `.mp4` | A moving alternative: Edit → Color → Audio → Deliver → Edit while the cut plays. It ends where it starts, so the GIF loops cleanly. |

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

**Assets:** `tiles/workspace-switcher.png`, then the four `full/` shots as a carousel or tabbed gallery. Motion: `motion/workspaces.gif`.

### 2. A timeline built for cutting
Three-point editing, with picture and sound linked, plus a full tool palette.
- Select, blade, trim, slip, hand and zoom tools
- Linked A/V, sync locks, and snap guides that show where an edit will land
- A blade that previews its cut before it makes it
- Multi-select with grouped undo, markers, waveforms on audio clips
- Nesting, multicam (angles, sync, switching), subclips, match frame

**Assets:** `tiles/timeline.png` (wide), `tiles/timeline-tools.png` (a thin strip you can use as an accent). Motion: `motion/timeline-blade.gif` (blade tool, a cut, then a ripple delete that closes the gap).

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

**Assets:** `tiles/program-monitor.png`. Motion: `motion/playback-titles.gif` (the program monitor playing the open, about 30 fps as captured).

### 5. Colour grading
Primary wheels, curves, secondaries and LUTs, arranged as a grade chain.
- Lift/gamma/gain wheels, temperature, tint and saturation
- Grade chain: Primary → Curves → Secondary → Look
- Tone curves, including hue-vs-hue, hue-vs-sat and sat-vs-luma
- HSL qualifier with a mask view, .cube LUTs in and out, vignette
- Colour management: log and HDR footage, wide gamuts, tone mapping
- Shot matching, comparison view, gallery
- Chroma and luma keying with spill suppression

**Assets:** `tiles/color-wheels.png`, `tiles/grade-chain.png`, `tiles/shot-strip.png`, `full/02-color-workspace.png`. Motion: `motion/color-grade.gif` (warmth, levels, tint and saturation dragged in, with the parade following live).

### 6. Scopes
Waveform, RGB parade, vectorscope and histogram, with peak, black level and saturation shown as numbers.

**Assets:** `tiles/scope-parade.png` (the strongest of the four), `tiles/scope-waveform.png`, `tiles/scope-vector.png`, `tiles/scope-histogram.png`, all of the graded sunset. These would work as a 2×2 grid. `motion/color-grade.gif` shows the parade moving.

### 7. Audio mixing
A mixer with per-track EQ and compression, loudness metering and stems.
- Channel strips with pan, faders, mute/solo and live meters
- Parametric EQ and compressor on each track, and on each clip
- EBU R128 loudness measurement and normalisation
- Audio roles/stems (dialogue, music, effects) and auto-ducking
- 5.1-to-stereo fold-down that keeps the dialogue
- Sync detection by timecode or by ear, and music remix to fit a length on the beat

**Assets:** `tiles/mixer.png`, `tiles/channel-strip.png`, `tiles/loudness-stems.png`, `full/03-audio-workspace.png` (captured during playback, so the meters are live). Motion: `motion/audio-mixer.gif` (the music fader ridden down and back, then A1 muted, meters live).

### 8. Titles and text
- Titles, lower thirds and captions (SRT/WebVTT, with burn-in)
- Title animations: fade, slide, type-on
- Motion graphics templates, and responsive timing so intros and outros survive a trim
- Text-based editing: delete words from the transcript and the cut follows

**Assets:** `tiles/title-presets.png` (small); the hero shot also shows a title on the monitor and on the V2 track. Motion: `motion/playback-titles.gif` opens on a title typing itself on.

### 9. Delivery
A dedicated Deliver workspace with presets, full encoder settings and a render queue.
- H.264, H.265 and ProRes presets
- Smart render: copy where nothing changed
- Graphics exported with alpha
- Size, bit-rate and duration estimates before you render

**Assets:** `tiles/deliver-settings.png`, `tiles/deliver-presets.png`, `tiles/render-queue.png`, `full/04-deliver-workspace.png`. Motion: `motion/deliver-render.gif` (add to queue, start, progress to Done; played at 6× speed).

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

| Tile | Size | Section | Taken |
|---|---|---|---|
| workspace-switcher.png | 255×34 | 1 | 0.7.2 @ 8c156d2 |
| timeline.png | 1920×232 | 2 | 0b2e6d1 |
| timeline-tools.png | 460×28 | 2 | 0.7.2 @ 8c156d2 |
| inspector.png | 578×658 | 3 | 0b2e6d1 |
| program-monitor.png | 877×658 | 4 | 0b2e6d1 |
| color-wheels.png | 646×620 | 5 | 0b2e6d1 (with the grade applied) |
| grade-chain.png | 655×360 | 5 | 0.7.2 @ 8c156d2 |
| shot-strip.png | 593×66 | 5 | 0b2e6d1 |
| scope-parade / waveform / vector / histogram.png | 645×333 | 6 | 0b2e6d1 |
| mixer.png | 597×525 | 7 | 0b2e6d1 |
| channel-strip.png | 322×520 | 7 | 0.7.2 @ 8c156d2 |
| loudness-stems.png | 646×525 | 7 | 0b2e6d1 |
| title-presets.png | 655×280 | 8 | 0.7.2 @ 8c156d2 |
| deliver-settings.png | 1222×560 | 9 | 0b2e6d1 |
| deliver-presets.png | 276×250 | 9 | 0b2e6d1 |
| render-queue.png | 384×905 | 9 | 0b2e6d1 (a finished job) |
| media-bin.png | 437×390 | 11 | 0b2e6d1 |

## Motion index

Each clip is in `motion/` twice: `<name>.mp4` (H.264, native size, no sound) and
`<name>.gif`. The MP4s are far smaller and sharper, so use them wherever the page
can play video, and keep the GIFs for READMEs and places that only take images.

| Clip | MP4 | GIF | Length | What it shows | Section |
|---|---|---|---|---|---|
| workspaces | 1920×1018 | 960×509, 1.1 MB | 15.5 s | Edit → Color → Audio → Deliver → Edit while the cut plays; loops cleanly | 1 |
| timeline-blade | 1200×240 | 1200×240, 0.1 MB | 11.8 s | Blade tool, a cut through the neon shot and its sound, Select, ripple delete | 2 |
| playback-titles | 876×658 | 600×451, 2.2 MB | 12.0 s | The program monitor playing the open: a title types itself on, then the cut to the grid | 4, 8 |
| color-grade | 1920×622 | 960×311, 0.5 MB | 16.9 s | Color workspace: warmth, levels, tint and saturation dragged in; monitor and parade follow | 5, 6 |
| audio-mixer | 602×526 | 602×526, 0.3 MB | 14.6 s | Mixer during playback: the music fader down and back, then A1 muted | 7 |
| deliver-render | 1038×380 | 1038×380, 0.3 MB | 15.4 s | Add to queue, Start render, progress to Done, at 6× speed | 9 |

---

## Known gaps and suggested reshoots

- **Real footage.** The synthetic clips look clean, but real footage reads better as
  "video editor", especially for scopes and grading. Any clips would do: point
  `make_project.py` at them and run the scenes again.
- **The vectorscope and histogram** are faint on this frame. Parade and waveform are fine.
- **The hue pucks on the colour wheels are not in the grade clip.** When it was
  shot, the rings were drawn a quarter turn away from what the pucks did (see
  below), so the clip uses the level bars and sliders instead. The wheels are
  fixed now: reshoot the clip with the pucks. Retake `tiles/color-wheels.png` too,
  since the same grade now puts its pucks a quarter turn round from where that
  tile shows them.
- **No hover effects in the motion clips**, such as the blade's preview line or
  hover highlights. The clicks are posted to the window, so the real cursor stays
  elsewhere, and Windows tells CutReel the pointer has left after every move.
  Getting them would mean driving the real mouse.
- **No curve editor close-up.** It sits low in the Inspector and is small at this
  window size. To get one, enlarge the Inspector or float it.
- **No macOS or Linux shots.** Every capture is Windows.
- **Light theme**, if the site wants one: not captured.

## Things the captures turned up in the program

- **Colour wheels: the ring and the puck disagreed by 90°** (fixed after these
  captures). `addHueStops` in `app/ColorWheel.cpp` draws red at the top
  (`QConicalGradient` from 90°), which matches the vectorscope, but `deviationOf`
  in `app/ColorPalette.cpp` put red at the right. Dragging the puck to the orange
  part of the ring gave green; to the cyan part, magenta. The puck now follows
  the ring. Saved grades are unchanged, because a grade is stored as channel
  values, not puck positions.
- **Edit's layout changed after visiting another workspace** (fixed alongside these
  captures, uncommitted as of 2026-12-24). The tabs rebuilt the default arrangement
  on every click, while launch restored the saved one before the window had its
  size. Each workspace now comes back as it was left; the Layout menu and Reset
  Panels give the default, which now really is three fifths monitor, two fifths
  timeline.
- **The Levels panel's picture (Audio workspace) sat still during playback** (fixed
  the same way). It is not drawn while playing, since a CPU composite costs about
  half a second a frame here, so it now dims and says "Updates when playback
  stops", and catches up on the stop. It also no longer runs off the bottom of a
  wide column. The mixer clip is still cropped to the mixer, which reads better.
- **The render queue read "1 min left" for the whole of a short render**, from 8%
  to 100% (fixed after these captures). The estimate was rounded to whole minutes
  with a floor of one; under a minute it now counts in seconds, so the
  `render-queue.png` tile, which shows a finished job, is still right.
- **Rendering was slow here** (fixed after these captures): the last eight
  seconds of the cut took about 90 seconds, and the whole 32 seconds about four
  minutes (H.264 preset, four-core machine, with a screen recording running at
  the same time). It was the Windows build, not the recording: the whole cut now
  renders in 1 min 15 s where it took 4 min 20 s with nothing else running
  (PLAN.md, Phase 8v).

## Re-capturing

Everything is scripted in `capture/`. On Windows, with the release build current:

1. `python make_footage.py <work>/media` draws the footage (about 15 minutes on four cores).
2. `python make_project.py <work>/media <work>/Showreel.cutreel` builds the project
   with cutreel-cut and adds the music track and titles.
3. `python scenes.py <work> still_edit still_audio still_deliver grade still_scopes
   workspaces blade mixer playback deliver still_tiles` takes everything. Each scene
   starts CutReel afresh on the project and never saves it. Run a single scene the
   same way.

How it works (`director.py`):
- Frames come from ffmpeg's `gfxcapture` (Windows.Graphics.Capture) on the main
  window. It sees the GPU monitor, works when other windows cover CutReel, and
  sends a frame only when the picture changes; the finished clips are made
  constant-rate. Menus and other separate windows are not in it.
- Clicks, drags and keys are posted to CutReel's window, so the real mouse and
  keyboard are left alone. Moves are logged, and the pointer is painted from that
  log when the MP4 and GIF are made. Qt reads modifier keys and dock-splitter drags
  from the real devices, so those cannot be driven this way.
- Edits, the playhead and editor actions (play, zoom, tools, ripple delete) go
  through the scripting socket (ADR-015). `scenes.py` turns on Tools > Allow Scripts
  to Connect with `menu.ps1`.
- Deliver's folder defaults to the home folder, which names the account. The scenes
  set it to `C:\Users\Public\Videos` through the Browse dialog first.
  The deliver scene renders the last eight seconds there and deletes the file afterwards.

The older helpers are still here: `pw.ps1` grabs the window with `PrintWindow`
(fine for a still, but too slow for motion: with the CPU busy, one grab took up
to five seconds), and `click.ps1` and `uia.ps1` click and switch tabs. Launch `cutreel.exe` with the Qt `bin` directory on `PATH`.
