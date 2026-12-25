"""The showcase stills and motion clips, one function a scene.

    python scenes.py <work folder> <scene>...     (scenes: see SCENES below)

<work folder> holds the footage (media/), the project (Showreel.cutreel) and
the takes; make_footage.py and make_project.py fill it. Finished files go to
docs/showcase/full, tiles and motion.

Every scene starts CutReel afresh on the project, so one scene's edits and
panel sizes never leak into the next. The project file itself is never saved.
"""

import ctypes
import ctypes.wintypes as wt
import subprocess
import sys
import time
from pathlib import Path

from director import (App, Mouse, Recorder, VK_BACK, VK_END, connect, finish, frames, grab, key, steady, still,
                      type_text, user32)

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
SHOWCASE = HERE.parent
QT_BIN = Path.home() / "devtools" / "Qt" / "6.9.3" / "msvc2022_64" / "bin"
EXE = REPO / "build" / "windows-release" / "bin" / "cutreel.exe"

WORK = Path(sys.argv[1]) if len(sys.argv) > 1 else None
PROJECT = WORK / "Showreel.cutreel" if WORK else None
TAKES = WORK / "takes" if WORK else None
MOTION = SHOWCASE / "motion"

# Where a delivery would land: a folder every Windows machine has and that
# names nobody, since the default is the home folder.
DELIVER_TO = r"C:\Users\Public\Videos"

# The workspace switcher moves left in Deliver, whose header has no frame-size picker.
TABS = {"edit": 830, "color": 884, "audio": 946, "deliver": 1014}
TABS_IN_DELIVER = {"edit": 781, "color": 836, "audio": 898, "deliver": 965}

CLIPS = {"sunset": "clip-9", "neon": "clip-12", "fractal": "clip-15", "aurora": "clip-18"}


class Session:
    def __init__(self):
        self.app = None
        self.workspace = "edit"

    def fresh(self):
        """Close the CutReel this script opened, if it runs, and open the project anew.

        Only a process whose id this script wrote down is closed, so a CutReel
        somebody is working in is left alone (and App() would then find two)."""
        mine = WORK / "cutreel.pid"
        if mine.exists():
            subprocess.run(["taskkill", "/PID", mine.read_text().strip(), "/F"], capture_output=True)
            time.sleep(1.0)
        PROJECT.with_name(PROJECT.name + ".autosave").unlink(missing_ok=True)
        env = dict(__import__("os").environ)
        env["PATH"] = str(QT_BIN) + ";" + env["PATH"]
        log = open(WORK / "cutreel.log", "w")  # what --quiet says instead of dialogs
        proc = subprocess.Popen([str(EXE), str(PROJECT), "--quiet"], cwd=str(REPO), env=env,
                                stdout=log, stderr=subprocess.STDOUT,
                                creationflags=subprocess.DETACHED_PROCESS)
        mine.write_text(str(proc.pid))
        for _ in range(60):
            time.sleep(0.5)
            try:
                self.app = App()
                if self.app.frame().right - self.app.frame().left > 1000:
                    break
            except (RuntimeError, ValueError):
                pass
        time.sleep(3)
        subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                        str(HERE / "menu.ps1"), "-Menu", "Tools", "-Item", "Allow Scripts to Connect"],
                       check=True, capture_output=True)
        self.app = App()
        self.mouse = Mouse(self.app, None, 1000, 1005)
        self.mouse.click(1000, 1005, 0.05)  # leaves the menu bar
        self.workspace = "edit"
        with connect() as c:
            c.run_action("zoom-fit")
        time.sleep(2)
        return self

    def tab(self, name):
        table = TABS_IN_DELIVER if self.workspace == "deliver" else TABS
        return table[name], 61

    def go(self, name, mouse=None, seconds=0.5):
        x, y = self.tab(name)
        (mouse or self.mouse).click(x, y, seconds)
        self.workspace = name

    def settle(self, seconds=1):
        """Park the pointer out of the way and let the thumbnail cache catch up."""
        self.mouse.jump(1000, 1005)
        time.sleep(seconds)
        if not steady(self.app, timeout=12):
            print("  (the window kept changing)")

    def deliver_to(self, folder=DELIVER_TO, name="showreel"):
        """Point Deliver at a folder through its Browse dialog: the field is read-only."""
        self.go("deliver", seconds=0.05)
        time.sleep(1)
        self.mouse.click(1440, 298, 0.05)
        dialog = None
        for _ in range(20):
            time.sleep(0.25)
            for h in self.app.windows():
                b = ctypes.create_unicode_buffer(64)
                user32.GetWindowTextW(h, b, 64)
                if b.value == "Deliver to":
                    dialog = h
            if dialog:
                break
        time.sleep(0.8)
        found = {}
        proc = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)

        def each(h, _):
            c = ctypes.create_unicode_buffer(64)
            t = ctypes.create_unicode_buffer(64)
            user32.GetClassNameW(h, c, 64)
            user32.GetWindowTextW(h, t, 64)
            if c.value == "Edit" and user32.IsWindowVisible(h):
                found.setdefault("edit", h)
            if c.value == "Button" and t.value == "Select Folder":
                found["ok"] = h
            return True

        user32.EnumChildWindows(dialog, proc(each), 0)
        send = user32.SendMessageW
        send.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPVOID]
        send(found["edit"], 0x000C, 0, ctypes.c_wchar_p(folder))  # WM_SETTEXT
        time.sleep(0.3)
        send(found["ok"], 0x00F5, 0, None)  # BM_CLICK
        time.sleep(1)
        self.mouse.click(588, 298, 0.05)
        key(self.app, VK_END)
        for _ in range(12):
            key(self.app, VK_BACK)
        type_text(self.app, name)
        self.mouse.click(1700, 500, 0.05)
        time.sleep(0.5)


S = Session()


def take(name):
    return TAKES / f"{name}.mkv"


# --- stills -------------------------------------------------------------------

def still_edit():
    S.fresh()
    with connect() as c:
        c.call("editor.select", clips=[CLIPS["sunset"]])
        c.call("editor.setPlayhead", at=frames(80, 25))
    S.settle(5)
    still(S.app, SHOWCASE / "full" / "01-edit-workspace.png")


def still_audio():
    S.fresh()
    S.go("audio", seconds=0.05)
    with connect() as c:
        c.call("editor.select", clips=[CLIPS["sunset"]])
        c.call("editor.setPlayhead", at=frames(240, 25))
        S.settle(5)
        c.run_action("play-pause")
        time.sleep(2.6)
        # Just after the pause rather than during playback: the Levels picture
        # is held (and says so) while playing, and brought up to date on the
        # stop, which takes about half a second; the meters are still falling.
        c.run_action("play-pause")
        time.sleep(0.6)
        still(S.app, SHOWCASE / "full" / "03-audio-workspace.png")


def still_deliver():
    S.fresh()
    S.deliver_to()
    S.settle(1)
    still(S.app, SHOWCASE / "full" / "04-deliver-workspace.png")


def grade(m):
    """The showcase grade, dragged in by hand."""
    # The level bars and sliders only, not the hue pucks: the pucks' rings
    # are drawn a quarter turn off from what they do (see the notes in
    # SHOWCASE.md), so a puck on orange would turn the picture green.
    # Ten moves a second: each one re-grades the frame and its scopes.
    m.drag(420, 488, 1.2, x0=330, y0=488, hz=10)    # Temperature: warmer
    time.sleep(1.0)
    m.drag(156, 262, 0.8, x0=172, y0=262, hz=10)    # Lift level: deeper shadows
    time.sleep(1.0)
    m.drag(192, 431, 0.8, x0=172, y0=431, hz=10)    # Gain level: brighter highlights
    time.sleep(1.0)
    m.drag(312, 520, 0.7, x0=330, y0=520, hz=10)    # Tint: off the magenta
    time.sleep(1.0)
    m.drag(372, 552, 0.8, x0=330, y0=552, hz=10)    # Saturation: a little richer
    time.sleep(0.6)


# --- motion -------------------------------------------------------------------

def scene_grade():
    """Colour: a teal-and-orange grade dragged in by hand, scopes following."""
    S.fresh()
    S.go("color", seconds=0.05)
    with connect() as c:
        c.call("editor.select", clips=[CLIPS["sunset"]])
        c.call("editor.setPlayhead", at=frames(190, 25))
    S.mouse.click(1428, 104, 0.05)  # Scopes, in place of the grade chain
    S.settle(2)
    with Recorder(take("grade"), S.app) as rec:
        m = Mouse(S.app, rec, 430, 640)
        time.sleep(0.8)
        grade(m)
        m.move(470, 640, 0.6)
        time.sleep(1.4)
    still(S.app, SHOWCASE / "full" / "02-color-workspace.png")
    finish(take("grade"), "color-grade", MOTION, crop=(0, 88, 1920, 622), gif_width=960)


def scene_workspaces():
    """Edit, Color, Audio, Deliver and back, while the cut plays: loops cleanly."""
    S.fresh()
    S.deliver_to()
    with connect() as c:
        c.call("editor.select", clips=[CLIPS["sunset"]])
        c.call("editor.setPlayhead", at=frames(0, 25))
        # One visit each first, so filmstrips at every workspace's timeline
        # width are already cached and no panel is drawing for the first time.
        for name in ("color", "audio", "edit"):
            S.go(name, seconds=0.05)
            S.settle(2)
        with Recorder(take("workspaces"), S.app) as rec:
            m = Mouse(S.app, rec, 1150, 330)
            time.sleep(0.4)
            c.run_action("play-pause")
            time.sleep(1.8)
            for name, hold in (("color", 2.2), ("audio", 2.2), ("deliver", 2.0), ("edit", 1.6)):
                S.go(name, mouse=m, seconds=0.55)
                time.sleep(hold)
            c.run_action("play-pause")
            time.sleep(0.3)
    finish(take("workspaces"), "workspaces", MOTION, gif_width=960, gif_fps=12)


def scene_blade():
    """The timeline: a blade that shows its cut first, then a ripple delete."""
    S.fresh()
    with connect() as c:
        c.call("editor.setPlayhead", at=frames(300, 25))
        c.run_action("zoom-in")
        c.run_action("zoom-in")
        S.settle(2)
        with Recorder(take("blade"), S.app) as rec:
            m = Mouse(S.app, rec, 760, 990)
            time.sleep(0.6)
            m.click(258, 771, 0.7)            # Blade tool
            time.sleep(0.3)
            m.move(470, 884, 0.7)
            m.move(845, 884, 1.6)             # the cut line follows the blade
            time.sleep(0.4)
            m.click()
            time.sleep(0.8)
            m.click(226, 771, 0.8)            # back to Select
            time.sleep(0.3)
            m.click(950, 884, 0.8)            # the piece after the cut
            time.sleep(0.7)
            c.run_action("ripple-delete")
            time.sleep(0.5)
            m.move(1000, 990, 0.8)
            time.sleep(1.4)
    finish(take("blade"), "timeline-blade", MOTION, crop=(170, 755, 1200, 240), gif_width=1200)


def scene_mixer():
    """Audio: the music fader ridden down under the picture and back, meters live."""
    S.fresh()
    S.go("audio", seconds=0.05)
    with connect() as c:
        c.call("editor.select", clips=[CLIPS["sunset"]])
        c.call("editor.setPlayhead", at=frames(150, 25))
        S.settle(2)
        with Recorder(take("mixer"), S.app) as rec:
            m = Mouse(S.app, rec, 1100, 420)
            time.sleep(0.3)
            c.run_action("play-pause")
            time.sleep(1.4)
            m.drag(812, 440, 1.2, x0=812, y0=347, hz=20)    # A2, the music, down
            time.sleep(1.6)
            m.drag(812, 352, 1.0, x0=812, y0=440, hz=20)    # and back up
            time.sleep(1.2)
            m.click(684, 509, 0.5)                          # mute A1
            time.sleep(1.6)
            m.click(684, 509, 0.3)
            m.move(1100, 420, 0.6)
            time.sleep(1.0)
            c.run_action("play-pause")
    finish(take("mixer"), "audio-mixer", MOTION, crop=(660, 90, 602, 526), gif_width=602, gif_fps=12)


def scene_deliver():
    """Deliver: queue the last eight seconds and render them, played at six times speed."""
    out = Path(DELIVER_TO) / "showreel.mp4"
    out.unlink(missing_ok=True)
    S.fresh()
    with connect() as c:
        c.call("editor.setPlayhead", at=frames(600, 25))
    S.deliver_to()
    S.mouse.click(136, 969, 0.05)  # Range: to end, the last eight seconds, so the wait is short
    S.settle(1)
    button = (1706, 46, 98, 32)    # "Start render", which reads "Stop render" while one runs
    idle = grab(S.app, button)
    with Recorder(take("deliver"), S.app) as rec:
        m = Mouse(S.app, rec, 1200, 520)
        time.sleep(0.8)
        m.click(1640, 62, 0.8)     # Add to queue
        time.sleep(1.2)
        m.click(1755, 62, 0.6)     # Start render
        time.sleep(1.0)
        m.move(1700, 300, 0.8)
        # Done when the file is there and CutReel has let go of it: Windows
        # refuses to rename a file another process still has open.
        deadline = time.time() + 600
        while time.time() < deadline:
            time.sleep(1)
            try:
                if out.exists():
                    probe = out.with_suffix(".probe")
                    out.rename(probe)
                    probe.rename(out)
                    break
            except OSError:
                pass
        # And the queue has marked it done: the button goes back to Start render.
        deadline = time.time() + 60
        while grab(S.app, button) != idle and time.time() < deadline:
            time.sleep(0.5)
        time.sleep(2.0)
    finish(take("deliver"), "deliver-render", MOTION, crop=(880, 40, 1038, 380), gif_width=1038, gif_fps=12,
           speed=6.0)
    out.unlink(missing_ok=True)


def still_scopes():
    """The other three scopes on the graded frame; the parade comes with the grade scene."""
    S.fresh()
    S.go("color", seconds=0.05)
    with connect() as c:
        c.call("editor.select", clips=[CLIPS["sunset"]])
        c.call("editor.setPlayhead", at=frames(190, 25))
    S.mouse.click(1428, 104, 0.05)
    S.settle(1)
    grade(Mouse(S.app, None, 430, 640))
    for name, x in (("parade", 1350), ("vector", 1509), ("histogram", 1669), ("waveform", 1828)):
        S.mouse.click(x, 135, 0.05)
        S.settle(1.5)
        still(S.app, SHOWCASE / "tiles" / f"scope-{name}.png", crop=(1268, 122, 645, 333))


# Crops of the full shots: (still, x, y, w, h).
TILES = {
    "program-monitor": ("01-edit-workspace", 452, 90, 877, 658),
    "timeline": ("01-edit-workspace", 0, 758, 1920, 232),
    "inspector": ("01-edit-workspace", 1336, 90, 578, 658),
    "media-bin": ("01-edit-workspace", 8, 90, 437, 390),
    "color-wheels": ("02-color-workspace", 8, 90, 646, 620),
    "shot-strip": ("02-color-workspace", 667, 565, 593, 66),
    "mixer": ("03-audio-workspace", 662, 90, 597, 525),
    "loudness-stems": ("03-audio-workspace", 8, 90, 646, 525),
    "deliver-settings": ("04-deliver-workspace", 276, 83, 1222, 560),
    "deliver-presets": ("04-deliver-workspace", 0, 88, 276, 250),
}


def still_tiles():
    """Crop the tiles out of the full shots, and the render queue out of the deliver take."""
    from director import ffmpeg
    for name, (shot, x, y, w, h) in TILES.items():
        ffmpeg("-i", SHOWCASE / "full" / f"{shot}.png", "-vf", f"crop={w}:{h}:{x}:{y}",
               "-update", "1", "-frames:v", "1", SHOWCASE / "tiles" / f"{name}.png")
    if take("deliver").exists():
        ffmpeg("-sseof", "-0.2", "-i", take("deliver"), "-vf", "crop=384:905:1506:84", "-update", "1",
               "-frames:v", "1", SHOWCASE / "tiles" / "render-queue.png")


def scene_playback():
    """The program monitor playing the open: a title types on, then the cut to the grid."""
    S.fresh()
    with connect() as c:
        c.call("editor.setPlayhead", at=frames(0, 25))
        S.settle(2)
        with Recorder(take("playback"), S.app):
            time.sleep(0.5)
            c.run_action("play-pause")
            time.sleep(10.6)
            c.run_action("play-pause")
            time.sleep(0.4)
    finish(take("playback"), "playback-titles", MOTION, crop=(452, 90, 877, 658), gif_width=600, gif_fps=12,
           dither="bayer:bayer_scale=3")


SCENES = {name[len("scene_"):] if name.startswith("scene_") else name: fn
          for name, fn in dict(globals()).items()
          if callable(fn) and (name.startswith("still_") or name.startswith("scene_"))}


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__ + "\nscenes: " + " ".join(SCENES))
    for name in sys.argv[2:]:
        print(f"--- {name}", flush=True)
        SCENES[name]()
