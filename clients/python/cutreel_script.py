"""Drive a CutReel project from Python.

Headless, against a project file:

    from cutreel_script import Session, frames

    with Session("cut.cutreel", new=True, save=True) as cut:
        sequence = cut.call("sequences.create", name="Cut", rate="25",
                            width=1920, height=1080)["sequence"]
        ...

Or live, against the project open in the editor, once Tools > Allow Scripts to
Connect is on:

    with Session.connect() as cut:
        print(cut.call("project.describe"))

A render runs as a job and says how it is going as it goes; `render` waits
for it to finish:

    with Session.connect() as cut:
        cut.render(sequence, "cut.mov", on_progress=lambda p: print(p["framesDone"]))

Either way it is JSON-RPC 2.0, one request a line. The methods, their
parameters and their errors are the catalogue's, not this module's:
`cut.call("api.methods")` lists them, and core/tests/script/contract.json in
the repository is the copy a version promises. This module only carries
requests, so it does not change when the catalogue grows.

Standard library only, so it can be copied next to a script and used as is.
"""

from __future__ import annotations

import collections
import contextlib
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
from fractions import Fraction
from typing import Any, Callable, Iterator, Optional

__all__ = ["Session", "ScriptError", "frames", "seconds", "find_executable", "socket_path"]

DEFAULT_SOCKET = "cutreel-scripts"


class ScriptError(Exception):
    """A request the editor answered with an error.

    `code` is the contract's name for it -- "not-found", "invalid-params" and
    so on -- and is what a script should test; `message` is for a person.
    """

    def __init__(self, method: str, code: str, message: str) -> None:
        super().__init__(f"{method}: {message} ({code})")
        self.method = method
        self.code = code
        self.message = message


def frames(count: int, rate: Any) -> dict:
    """A time: `count` frames at `rate`, which may be 25, "25" or "30000/1001"."""
    return {"frames": int(count), "rate": str(rate)}


def seconds(value: Any, rate: Any) -> dict:
    """A time `value` seconds in, on the nearest frame of `rate`.

    The editor refuses a time that falls between frames rather than rounding
    it; rounding is a decision, so it is made here, in the open.
    """
    rate_fraction = Fraction(str(rate))
    count = round(Fraction(str(value)) * rate_fraction)
    return frames(count, rate)


def find_executable() -> str:
    """Where cutreel-script is: $CUTREEL_SCRIPT if set, otherwise the PATH."""
    named = os.environ.get("CUTREEL_SCRIPT")
    if named:
        return named
    found = shutil.which("cutreel-script")
    if found is None:
        raise FileNotFoundError(
            "cutreel-script is not on the PATH; set CUTREEL_SCRIPT to where it is")
    return found


def socket_path(name: Optional[str] = None) -> str:
    """Where the editor listens for scripts, as this platform names it.

    `name` defaults to $CUTREEL_SOCKET, then to "cutreel-scripts" -- the same
    order the editor reads them in. On Windows it is a named pipe; elsewhere a
    socket, unless `name` is already a full path: in this account's runtime
    folder on Linux, where the temporary folder is shared by every account,
    and in the temporary folder otherwise.
    """
    name = name or os.environ.get("CUTREEL_SOCKET") or DEFAULT_SOCKET
    if os.name == "nt":
        return name if name.startswith("\\\\") else "\\\\.\\pipe\\" + name
    if os.path.isabs(name):
        return name
    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if sys.platform.startswith("linux") and runtime:
        return os.path.join(runtime, name)
    return os.path.join(tempfile.gettempdir(), name)


class _Process:
    """Requests carried to a cutreel-script process over its stdin and stdout."""

    def __init__(self, args: list) -> None:
        # stderr is left alone: it is where the tool talks to a person.
        self._process = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def send(self, data: bytes) -> None:
        assert self._process.stdin is not None
        self._process.stdin.write(data)
        self._process.stdin.flush()

    def receive(self) -> bytes:
        assert self._process.stdout is not None
        return self._process.stdout.readline()

    def close(self) -> int:
        assert self._process.stdin is not None
        self._process.stdin.close()
        return self._process.wait()

    def abandon(self) -> int:
        self._process.kill()
        return self._process.wait()


class _Stream:
    """Requests carried to the editor over its local socket."""

    def __init__(self, path: str) -> None:
        self._buffer = b""
        if os.name == "nt":
            # A named pipe opens like a file. Unbuffered, so a read returns
            # what has arrived rather than waiting to fill a block.
            self._pipe = open(path, "r+b", buffering=0)
            self._socket = None
        else:
            self._socket = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            self._socket.connect(path)
            self._pipe = None

    def send(self, data: bytes) -> None:
        if self._socket is not None:
            self._socket.sendall(data)
        else:
            self._pipe.write(data)

    def receive(self) -> bytes:
        while b"\n" not in self._buffer:
            chunk = self._socket.recv(65536) if self._socket is not None else self._pipe.read(65536)
            if not chunk:
                break
            self._buffer += chunk
        line, newline, rest = self._buffer.partition(b"\n")
        self._buffer = rest
        return line + newline

    def close(self) -> int:
        # The editor undoes a transaction left open, so closing is never
        # keeping half of one.
        (self._socket or self._pipe).close()
        return 0

    def abandon(self) -> int:
        return self.close()


class Session:
    """One script's conversation with one project.

    `Session(project)` runs cutreel-script on a .cutreel file. With `new`, it is
    a file to be made: the project starts empty and is written there when
    saved. With `save`, the project is saved when the session closes -- but only
    if every request succeeded, so a script that fails halfway leaves the file
    as it was.

    `Session.connect()` talks to the editor instead, and edits whatever project
    it has open.
    """

    def __init__(self, project: Optional[str] = None, *, new: bool = False,
                 save: bool = False, executable: Optional[str] = None) -> None:
        args = [executable or find_executable()]
        if project is not None:
            args.append(project)
        if new:
            args.append("--new")
        if save:
            args.append("--save")
        self._start(_Process(args))

    @classmethod
    def connect(cls, name: Optional[str] = None) -> "Session":
        """A session with the project open in the editor.

        The editor has to be allowing scripts, and takes one at a time: a
        second gets a ScriptError with the code "invalid-state".
        """
        session = cls.__new__(cls)
        session._start(_Stream(socket_path(name)))
        return session

    def _start(self, transport) -> None:
        self._transport = transport
        self._next_id = 0
        self._heard: collections.deque = collections.deque()
        self.returncode: Optional[int] = None

    def _line(self, method: str) -> dict:
        answer = self._transport.receive()
        if not answer:
            raise ScriptError(method, "closed", "the editor ended the session without answering")
        return json.loads(answer.decode("utf-8"))

    def call(self, method: str, **params: Any) -> Any:
        """Ask for one method and return its result, or raise ScriptError.

        Notifications that arrive while it waits -- a render's progress -- are
        kept for `notification`, in the order they came."""
        self._next_id += 1
        request = {"jsonrpc": "2.0", "id": self._next_id, "method": method}
        if params:
            request["params"] = params
        self._transport.send((json.dumps(request, ensure_ascii=False) + "\n").encode("utf-8"))
        while True:
            reply = self._line(method)
            if "id" in reply:
                break
            self._heard.append(reply)
        if "error" in reply:
            error = reply["error"]
            code = error.get("data", {}).get("code", "unknown")
            raise ScriptError(method, code, error.get("message", ""))
        return reply["result"]

    def notification(self) -> dict:
        """The next notification: one kept while a call waited, or the next
        to arrive. Blocks until there is one. Each is a dict with "method" and
        "params"; the catalogue's contract lists them."""
        if self._heard:
            return self._heard.popleft()
        while True:
            line = self._line("notification")
            if "id" not in line:
                return line

    def render(self, sequence: str, path: str, *,
               on_progress: Optional[Callable[[dict], None]] = None, **options: Any) -> dict:
        """Render `sequence` to `path` and wait for it to finish.

        `options` are render.start's: start, end, audio, videoCodec, bitRate,
        width, height, replace, since 1.4 role (one role's sound alone, a stem)
        and alpha (keep the transparency), and since 1.5 bitDepth (bits a
        channel for the picture). `on_progress` is given each
        render.progress's params. Returns render.finished's params when the
        render is done, and raises ScriptError with the render's own error code
        when it failed or was called off.

        The path is made absolute here, because the editor does not run where
        the script does. Notifications about other renders are kept for
        `notification`.
        """
        job = self.call("render.start", sequence=sequence, path=os.path.abspath(path),
                        **options)["job"]
        others = []
        try:
            while True:
                said = self.notification()
                params = said.get("params", {})
                if params.get("job") != job:
                    others.append(said)
                elif said["method"] == "render.progress":
                    if on_progress is not None:
                        on_progress(params)
                elif said["method"] == "render.finished":
                    if params["state"] == "done":
                        return params
                    error = params.get("error") or {"code": "cancelled",
                                                    "message": "the render was called off"}
                    raise ScriptError("render.start", error["code"], error["message"])
        finally:
            self._heard.extendleft(reversed(others))

    def run_action(self, action: str) -> list:
        """Run one of the editor's actions, as its keystroke would, and return
        what it said: a list of {title, text, warning}. Only the editor has
        actions; `call("actions.list")` says which a script may run."""
        return self.call("actions.run", action=action)["messages"]

    @contextlib.contextmanager
    def transaction(self) -> Iterator[None]:
        """Everything inside is one undo step, kept only if nothing raises."""
        self.call("transaction.begin")
        try:
            yield
        except BaseException:
            self.call("transaction.abort")
            raise
        self.call("transaction.commit")

    def close(self) -> int:
        """End the session. Headless, says how cutreel-script finished: 0 if
        every request succeeded (and, with `save`, the project was saved)."""
        if self.returncode is None:
            self.returncode = self._transport.close()
        return self.returncode

    def abandon(self) -> None:
        """End the session without saving, whatever `save` said."""
        if self.returncode is None:
            self.returncode = self._transport.abandon()

    def __enter__(self) -> "Session":
        return self

    def __exit__(self, kind, value, traceback) -> None:
        if kind is not None:
            # The script failed in Python, not in the editor: every request may
            # have succeeded, so the tool would save. Half a script's work is
            # not what anybody asked to keep.
            self.abandon()
            return
        code = self.close()
        if code != 0:
            raise RuntimeError(f"cutreel-script finished with exit code {code}")
