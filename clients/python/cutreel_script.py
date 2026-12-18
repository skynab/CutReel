"""Drive a CutReel project from Python.

    from cutreel_script import Session, frames

    with Session("cut.cutreel", new=True, save=True) as cut:
        sequence = cut.call("sequences.create", name="Cut", rate="25",
                            width=1920, height=1080)["sequence"]
        ...

A Session runs `cutreel-script` and talks JSON-RPC 2.0 to it, one request a
line over its stdin and stdout. The methods, their parameters and their errors
are the catalogue's, not this module's: `cut.call("api.methods")` lists them,
and core/tests/script/contract.json in the repository is the copy a version
promises. This module only carries requests, so it does not change when the
catalogue grows.

Standard library only, so it can be copied next to a script and used as is.
"""

from __future__ import annotations

import contextlib
import json
import os
import shutil
import subprocess
from fractions import Fraction
from typing import Any, Iterator, Optional

__all__ = ["Session", "ScriptError", "frames", "seconds", "find_executable"]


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


class Session:
    """One script's conversation with one project.

    `project` is the .cutreel file to open. With `new`, it is a file to be made:
    the project starts empty and is written there when saved. With `save`, the
    project is saved when the session closes -- but only if every request
    succeeded, so a script that fails halfway leaves the file as it was.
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
        # stderr is left alone: it is where the tool talks to a person.
        self._process = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self._next_id = 0
        self.returncode: Optional[int] = None

    def call(self, method: str, **params: Any) -> Any:
        """Ask for one method and return its result, or raise ScriptError."""
        self._next_id += 1
        request = {"jsonrpc": "2.0", "id": self._next_id, "method": method}
        if params:
            request["params"] = params
        line = json.dumps(request, ensure_ascii=False) + "\n"
        assert self._process.stdin is not None and self._process.stdout is not None
        self._process.stdin.write(line.encode("utf-8"))
        self._process.stdin.flush()
        answer = self._process.stdout.readline()
        if not answer:
            raise ScriptError(method, "closed", "cutreel-script ended without answering")
        reply = json.loads(answer.decode("utf-8"))
        if "error" in reply:
            error = reply["error"]
            code = error.get("data", {}).get("code", "unknown")
            raise ScriptError(method, code, error.get("message", ""))
        return reply["result"]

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
        """End the session and say how cutreel-script finished: 0 if every
        request succeeded (and, with `save`, the project was saved)."""
        if self.returncode is None:
            assert self._process.stdin is not None
            self._process.stdin.close()
            self.returncode = self._process.wait()
        return self.returncode

    def __enter__(self) -> "Session":
        return self

    def abandon(self) -> None:
        """End the session without saving, whatever `save` said."""
        if self.returncode is None:
            self._process.kill()
            self.returncode = self._process.wait()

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
