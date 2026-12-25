"""Drive a running CutReel for screen recordings, without touching the real mouse.

Clicks and drags are posted straight to CutReel's window, the way click.ps1
does it, so the real cursor stays where the person at the desk left it. The
recording is ffmpeg's gfxcapture (Windows.Graphics.Capture) of the main
window, and the pointer is painted on afterwards from a log of the moves.
Edits and editor actions go through the scripting socket (ADR-015): turn on
Tools > Allow Scripts to Connect first.

Coordinates are the main window's client area, the same pixels still() and
the takes have, so a point read off a still can be used as it is.

    from director import App, Mouse, Recorder, finish
    app = App()
    with Recorder("take.mkv", app) as rec:
        mouse = Mouse(app, rec)
        mouse.click(800, 400)
    finish("take.mkv", "clip-name", out_dir)
"""

import ctypes
import ctypes.wintypes as wt
import json
import math
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2]
sys.path.insert(0, str(REPO / "clients" / "python"))

from cutreel_script import Session, frames  # noqa: E402

user32 = ctypes.windll.user32
dwmapi = ctypes.windll.dwmapi

WM_MOUSEMOVE, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK = 0x200, 0x201, 0x202, 0x203
WM_RBUTTONDOWN, WM_RBUTTONUP = 0x204, 0x205
WM_MOUSEWHEEL = 0x20A
WM_KEYDOWN, WM_KEYUP, WM_CHAR = 0x100, 0x101, 0x102
MK_LBUTTON, MK_RBUTTON = 1, 2

EnumProc = ctypes.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
user32.ChildWindowFromPointEx.restype = wt.HWND
user32.ChildWindowFromPointEx.argtypes = [wt.HWND, wt.POINT, wt.UINT]
user32.PostMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]


def _pid(name="cutreel.exe"):
    out = subprocess.run(["tasklist", "/FI", f"IMAGENAME eq {name}", "/FO", "CSV", "/NH"],
                         capture_output=True, text=True).stdout
    for line in out.splitlines():
        parts = [p.strip('"') for p in line.split('","')]
        if len(parts) > 1 and parts[0].lower() == name:
            return int(parts[1])
    raise RuntimeError("CutReel is not running")


class App:
    """The running CutReel's main window."""

    def __init__(self):
        self.pid = _pid()
        self.hwnd = self.biggest()

    def windows(self):
        found = []

        def each(h, _):
            pid = wt.DWORD()
            user32.GetWindowThreadProcessId(h, ctypes.byref(pid))
            if pid.value == self.pid and user32.IsWindowVisible(h):
                found.append(h)
            return True

        user32.EnumWindows(EnumProc(each), 0)
        return found

    def biggest(self):
        def area(h):
            r = wt.RECT()
            user32.GetWindowRect(h, ctypes.byref(r))
            return (r.right - r.left) * (r.bottom - r.top)

        return max(self.windows(), key=area)

    def frame(self):
        r = wt.RECT()
        dwmapi.DwmGetWindowAttribute(wt.HWND(self.hwnd), 9, ctypes.byref(r), ctypes.sizeof(r))
        return r

    def screen(self, x, y):
        pt = wt.POINT(int(x), int(y))
        user32.ClientToScreen(self.hwnd, ctypes.byref(pt))
        return pt.x, pt.y

    def target(self, x, y, top=None):
        """The deepest native window under a client point, and the point in its client."""
        sx, sy = self.screen(x, y)
        h = top or self.hwnd
        while True:
            pt = wt.POINT(sx, sy)
            user32.ScreenToClient(h, ctypes.byref(pt))
            child = user32.ChildWindowFromPointEx(h, pt, 1)
            if not child or child == h:
                return h, pt
            h = child

    def client(self, h, x, y):
        sx, sy = self.screen(x, y)
        pt = wt.POINT(sx, sy)
        user32.ScreenToClient(h, ctypes.byref(pt))
        return pt


def _lparam(pt):
    return ((pt.y & 0xFFFF) << 16) | (pt.x & 0xFFFF)


def ease(t):
    return 0.5 - 0.5 * math.cos(math.pi * t)


class Mouse:
    """A pointer that exists only in posted messages and in the recording."""

    def __init__(self, app, recorder=None, x=960, y=540):
        self.app = app
        self.recorder = recorder
        self.x, self.y = x, y
        self.held = None  # the native window a press went to: it keeps the drag
        self.right = False
        self.shown = True
        self._tell()

    def _tell(self):
        if self.recorder:
            self.recorder.note(self.x, self.y, (1 if self.shown else 0) | (2 if self.held else 0))

    def _post(self, msg, wparam):
        if self.held:
            h, pt = self.held, self.app.client(self.held, self.x, self.y)
        else:
            h, pt = self.app.target(self.x, self.y)
        user32.PostMessageW(h, msg, wparam, _lparam(pt))
        return h

    def _buttons(self):
        return (MK_RBUTTON if self.right else MK_LBUTTON) if self.held else 0

    def show(self, on=True):
        self.shown = on
        self._tell()

    def jump(self, x, y):
        self.x, self.y = x, y
        self._post(WM_MOUSEMOVE, self._buttons())
        self._tell()

    def move(self, x, y, seconds=0.5, curve=True, hz=60):
        """Glide to a point. hz is how many moves are posted a second: Windows
        merges a real mouse's moves when the program falls behind, but posted
        ones queue up, so a control that does heavy work on every move (a
        grade, which re-renders the frame and its scopes) needs fewer."""
        x0, y0 = self.x, self.y
        steps = max(1, int(seconds * hz))
        start = time.perf_counter()
        for i in range(1, steps + 1):
            t = ease(i / steps) if curve else i / steps
            self.x, self.y = x0 + (x - x0) * t, y0 + (y - y0) * t
            self._post(WM_MOUSEMOVE, self._buttons())
            self._tell()
            delay = start + i * seconds / steps - time.perf_counter()
            if delay > 0:
                time.sleep(delay)

    def down(self, right=False):
        self.right = right
        self.held = self._post(WM_RBUTTONDOWN if right else WM_LBUTTONDOWN, MK_RBUTTON if right else MK_LBUTTON)
        self._tell()
        time.sleep(0.05)

    def up(self):
        h = self.held
        pt = self.app.client(h, self.x, self.y)
        user32.PostMessageW(h, WM_RBUTTONUP if self.right else WM_LBUTTONUP, 0, _lparam(pt))
        self.held = None
        self.right = False
        self._tell()
        time.sleep(0.05)

    def click(self, x=None, y=None, seconds=0.45, hold=0.12, right=False):
        if x is not None:
            self.move(x, y, seconds)
            time.sleep(0.08)
        self.down(right)
        time.sleep(hold)
        self.up()

    def double(self, x=None, y=None, seconds=0.45):
        self.click(x, y, seconds, hold=0.04)
        time.sleep(0.04)
        h = self._post(WM_LBUTTONDBLCLK, MK_LBUTTON)
        time.sleep(0.04)
        user32.PostMessageW(h, WM_LBUTTONUP, 0, _lparam(self.app.client(h, self.x, self.y)))

    def drag(self, x, y, seconds=0.8, x0=None, y0=None, settle=0.15, hz=60):
        if x0 is not None:
            self.move(x0, y0, 0.45)
            time.sleep(0.1)
        self.down()
        time.sleep(settle)
        # A few pixels first, so the drag threshold is crossed the way a hand crosses it.
        self.move(self.x + (4 if x >= self.x else -4), self.y, 0.08, curve=False)
        self.move(x, y, seconds, hz=hz)
        time.sleep(settle)
        self.up()

    def wheel(self, clicks, x=None, y=None):
        if x is not None:
            self.move(x, y, 0.4)
        sx, sy = self.app.screen(self.x, self.y)
        h, _ = self.app.target(self.x, self.y)
        for _ in range(abs(clicks)):
            delta = 120 if clicks > 0 else -120
            user32.PostMessageW(h, WM_MOUSEWHEEL, (delta & 0xFFFF) << 16, ((sy & 0xFFFF) << 16) | (sx & 0xFFFF))
            time.sleep(0.06)


def key(app, vk, char=None):
    """Post one keystroke to CutReel's main window. No modifiers: Qt reads those
    from the real keyboard."""
    user32.PostMessageW(app.hwnd, WM_KEYDOWN, vk, 1)
    if char:
        user32.PostMessageW(app.hwnd, WM_CHAR, ord(char), 1)
    time.sleep(0.03)
    user32.PostMessageW(app.hwnd, WM_KEYUP, vk, 0xC0000001)


POINTER_PS = r"""
Add-Type -AssemblyName System.Drawing
$pts = @(@(0,0),@(0,19),@(4.5,14.8),@(7.8,22.2),@(10.6,21),@(7.4,13.8),@(13.6,13.8))
function Poly($dx, $dy) { ,($pts | % { New-Object System.Drawing.PointF ($_[0] + $dx), ($_[1] + $dy) }) }
$b = New-Object System.Drawing.Bitmap 24, 28
$g = [System.Drawing.Graphics]::FromImage($b); $g.SmoothingMode = 'AntiAlias'
$g.FillPolygon((New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(80,0,0,0))), (Poly 2.5 3))
$g.FillPolygon([System.Drawing.Brushes]::White, (Poly 1 1))
$pen = New-Object System.Drawing.Pen ([System.Drawing.Color]::Black), 1.2; $pen.LineJoin = 'Round'
$g.DrawPolygon($pen, (Poly 1 1)); $b.Save($args[0]); $g.Dispose()
$r = New-Object System.Drawing.Bitmap 40, 40
$g = [System.Drawing.Graphics]::FromImage($r); $g.SmoothingMode = 'AntiAlias'
$g.FillEllipse((New-Object System.Drawing.SolidBrush ([System.Drawing.Color]::FromArgb(90,150,120,255))), 2, 2, 35, 35)
$g.DrawEllipse((New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(210,175,150,255)), 2), 2, 2, 35, 35)
$r.Save($args[1]); $g.Dispose()
"""


def pointer_images(folder):
    """The painted pointer: an arrow whose tip is at (1, 1), and a press ring
    centred at (20, 20)."""
    folder = Path(folder)
    arrow, ring = folder / "pointer.png", folder / "pointer-ring.png"
    if not arrow.exists() or not ring.exists():
        folder.mkdir(parents=True, exist_ok=True)
        script = folder / "pointer.ps1"
        script.write_text(POINTER_PS)
        subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(script),
                        str(arrow), str(ring)], check=True)
    return arrow, ring


def type_text(app, text, gap=0.03):
    """Type into whatever has the focus.

    WM_CHAR alone: Qt makes text from a posted WM_KEYDOWN as well, so sending
    both types every character twice, and a key-down cannot carry Shift."""
    for ch in text:
        user32.PostMessageW(app.hwnd, WM_CHAR, ord(ch), 1)
        time.sleep(gap)


VK_BACK, VK_TAB, VK_RETURN, VK_ESCAPE, VK_END, VK_HOME, VK_DELETE = 8, 9, 13, 27, 35, 36, 46


class Recorder:
    """ffmpeg's gfxcapture on CutReel's main window for the length of a with-block.

    Windows.Graphics.Capture sees the window's client area as DWM composes it,
    GPU monitor included, even when other windows cover it. It sends a frame
    only when the picture changes, so the take is variable-rate; finish()
    makes it constant. Separate windows (menus, tooltips, floating panels) are
    not in it.

    The pointer is not drawn here. Mouse moves are logged against the time of
    the take's first frame, and finish() paints the pointer from that log.
    """

    def __init__(self, out, app, fps=30):
        self.out = Path(out)
        self.app = app
        self.fps = fps
        self.log = []
        self.first = None

    def offset(self):
        """Where the take's pixels start in the director's coordinates: both
        are the client area, so nowhere else. Kept in the log for takes from
        other sources."""
        return 0, 0

    def __enter__(self):
        self.out.parent.mkdir(parents=True, exist_ok=True)
        source = (f"gfxcapture=hwnd={self.app.hwnd}:capture_cursor=0:max_framerate={self.fps},"
                  "hwdownload,format=bgra,showinfo")
        self.proc = subprocess.Popen(
            ["ffmpeg", "-hide_banner", "-y", "-f", "lavfi", "-i", source,
             "-c:v", "utvideo", "-pix_fmt", "gbrp", str(self.out)],
            stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        self.lines = []
        started = threading.Event()

        def read():
            for raw in self.proc.stderr:
                line = raw.decode(errors="replace")
                if self.first is None and "n:   0 " in line:
                    self.first = time.perf_counter()
                    started.set()
                if "Parsed_showinfo" not in line:
                    self.lines.append(line)

        self.reader = threading.Thread(target=read, daemon=True)
        self.reader.start()
        if not started.wait(10):
            self.proc.kill()
            raise RuntimeError("gfxcapture gave no frame:\n" + "".join(self.lines))
        self.capture_offset = self.offset()
        return self

    def elapsed(self):
        return time.perf_counter() - self.first

    def note(self, x, y, flags):
        if self.first is not None:
            self.log.append((round(self.elapsed(), 4), int(x), int(y), flags))

    def __exit__(self, *exc):
        self.length = self.elapsed()
        try:
            self.proc.stdin.write(b"q")
            self.proc.stdin.flush()
        except OSError:
            pass
        self.proc.wait(30)
        self.reader.join(5)
        meta = {"length": self.length, "offset": self.capture_offset, "pointer": self.log}
        self.out.with_suffix(".json").write_text(json.dumps(meta))
        print(f"take {self.out.name}: {self.length:.1f}s, {len(self.log)} pointer moves")
        return False


def ffmpeg(*args):
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", *map(str, args)], check=True)


def grab(app, crop=None):
    """The client area's pixels as raw bytes, for comparing two moments."""
    vf = f",crop={crop[2]}:{crop[3]}:{crop[0]}:{crop[1]}" if crop else ""
    return subprocess.run(
        ["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
         f"gfxcapture=hwnd={app.hwnd}:capture_cursor=0,hwdownload,format=bgra{vf}",
         "-frames:v", "1", "-f", "rawvideo", "-"], capture_output=True, check=True).stdout


def steady(app, crop=None, timeout=30, every=1.5):
    """Wait until a region stops changing: the thumbnail cache fills on a worker
    thread, so filmstrips land a while after any zoom or layout change."""
    last = grab(app, crop)
    deadline = time.time() + timeout
    while time.time() < deadline:
        time.sleep(every)
        now = grab(app, crop)
        if now == last:
            return True
        last = now
    return False


def still(app, out, crop=None):
    """One frame of the main window's client area as a PNG; crop is (x, y, w, h)."""
    Path(out).parent.mkdir(parents=True, exist_ok=True)
    vf = f",crop={crop[2]}:{crop[3]}:{crop[0]}:{crop[1]}" if crop else ""
    ffmpeg("-f", "lavfi", "-i", f"gfxcapture=hwnd={app.hwnd}:capture_cursor=0,hwdownload,format=bgra{vf}",
           "-frames:v", "1", "-update", "1", out)
    return out


def _pointer_commands(meta, fps, start, end, path):
    """A sendcmd script that puts the painted pointer where the log says, each frame."""
    log = meta["pointer"]
    ox, oy = meta["offset"]
    lines, i = [], 0
    n = int(round((end - start) * fps))
    for k in range(n + 1):
        t = start + k / fps
        while i + 1 < len(log) and log[i + 1][0] <= t:
            i += 1
        if not log or log[0][0] > t:
            x = y = -999
            flags = 0
        else:
            _, x, y, flags = log[i]
            x, y = x - ox, y - oy
        shown, pressed = flags & 1, flags & 2
        ax, ay = (x - 1, y - 1) if shown else (-999, -999)
        rx, ry = (x - 20, y - 20) if shown and pressed else (-999, -999)
        lines.append(f"{k / fps:.4f} overlay@arrow x {ax}, overlay@arrow y {ay}, "
                     f"overlay@ring x {rx}, overlay@ring y {ry};")
    Path(path).write_text("\n".join(lines) + "\n")


def finish(master, name, out_dir, *, start=0.0, end=None, crop=None, fps=30, gif_width=960, gif_fps=15,
           mp4_width=None, colours=256, pointer=True, speed=1.0, dither="sierra2_4a"):
    """Make the shareable files from a take: an H.264 MP4 and a GIF.

    start and end are seconds into the take. crop is (x, y, w, h) in the take's
    pixels, applied after the pointer is painted. speed above 1 plays the take
    faster, for something slow such as a render. dither is paletteuse's: an
    ordered one ("bayer:bayer_scale=3") keeps a GIF of moving gradients far
    smaller than error diffusion does. The MP4 keeps full size
    unless mp4_width says otherwise; the GIF is scaled to gif_width.
    """
    master = Path(master)
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    meta = json.loads(master.with_suffix(".json").read_text())
    end = end if end is not None else meta["length"]
    arrow, ring = pointer_images(master.parent)
    commands = master.with_name(f"{name}.cmd")
    _pointer_commands(meta if pointer else {"pointer": [], "offset": (0, 0)}, fps, start, end, commands)
    cmd_path = str(commands).replace("\\", "/").replace(":", "\\:")

    # Constant rate first, held past the last change so the take runs its full length.
    graph = (f"[0:v]fps={fps},tpad=stop_mode=clone:stop_duration=30,trim=start={start}:end={end},"
             f"setpts=PTS-STARTPTS,sendcmd=f='{cmd_path}'[v];"
             "[v][2:v]overlay@ring=x=-999:y=-999:shortest=1[v1];"
             "[v1][1:v]overlay@arrow=x=-999:y=-999:shortest=1")
    if speed != 1.0:
        graph += f",setpts=PTS/{speed},fps={fps}"
    if crop:
        graph += f",crop={crop[2]}:{crop[3]}:{crop[0]}:{crop[1]}"
    inputs = ["-i", master, "-loop", "1", "-i", arrow, "-loop", "1", "-i", ring]

    mp4 = out_dir / f"{name}.mp4"
    scale = f",scale={mp4_width}:-2:flags=lanczos" if mp4_width else ",pad=ceil(iw/2)*2:ceil(ih/2)*2"
    ffmpeg(*inputs, "-filter_complex", graph + scale, "-c:v", "libx264", "-preset", "slow", "-crf", "18",
           "-pix_fmt", "yuv420p", "-movflags", "+faststart", "-an", mp4)

    gif = out_dir / f"{name}.gif"
    ffmpeg(*inputs, "-filter_complex",
           graph + f",fps={gif_fps},scale={gif_width}:-1:flags=lanczos,split[a][b];"
           f"[a]palettegen=max_colors={colours}:stats_mode=diff[p];"
           f"[b][p]paletteuse=dither={dither}:diff_mode=rectangle", gif)
    for f in (mp4, gif):
        print(f"{f.name}: {f.stat().st_size / 1e6:.2f} MB")
    return mp4, gif


def connect():
    return Session.connect()


