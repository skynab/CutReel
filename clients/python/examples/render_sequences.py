"""Render every sequence of a project, each to a file of its own.

    python render_sequences.py cut.cutreel out/ [--ext .mp4] [--live]

Each sequence goes to <out>/<its name><ext>, and an existing file is replaced.
Headless by default; with --live, the project open in the editor is rendered
instead, and the editor stays usable while it does.
"""

import argparse
import os
import re
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from cutreel_script import ScriptError, Session  # noqa: E402


def file_name(name: str) -> str:
    """A sequence's name, made safe to be a file's."""
    return re.sub(r'[\\/:*?"<>|]+', "_", name).strip() or "sequence"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("project", nargs="?", help="the .cutreel file; not with --live")
    parser.add_argument("out", help="the folder to render into")
    parser.add_argument("--ext", default=".mov", help="the container, .mov or .mp4")
    parser.add_argument("--live", action="store_true", help="render what the editor has open")
    args = parser.parse_args()
    if args.live == (args.project is not None):
        parser.error("give a project, or --live, not both")

    os.makedirs(args.out, exist_ok=True)
    cut = Session.connect() if args.live else Session(args.project)
    failed = 0
    # Closed by hand rather than by `with`: headless, a failed render makes
    # cutreel-script end saying so, which `with` would raise about, and each
    # failure has been said already.
    try:
        for sequence in cut.call("project.describe")["sequences"]:
            if sequence["duration"]["frames"] == 0:
                print(f"{sequence['name']}: empty, skipped")
                continue
            target = os.path.join(args.out, file_name(sequence["name"]) + args.ext)

            def progress(said: dict, name: str = sequence["name"]) -> None:
                print(f"\r{name}: {said['framesDone']} / {said['framesTotal']} frames",
                      end="", flush=True)

            try:
                done = cut.render(sequence["id"], target, replace=True, on_progress=progress)
            except ScriptError as error:
                print(f"\r{sequence['name']}: {error.message} ({error.code})")
                failed += 1
                continue
            how = "copied" if done["copied"] else "re-encoded"
            print(f"\r{sequence['name']}: {done['framesEncoded']} frames, {how}, "
                  f"in {done['path']}")
    finally:
        cut.close()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
