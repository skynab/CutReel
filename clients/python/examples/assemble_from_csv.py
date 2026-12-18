"""Assemble a cut from a list of shots.

    python assemble_from_csv.py shots.csv cut.cutreel [--rate 25] [--size 1920x1080]

shots.csv has a header and three columns: path, in and out, the last two in
seconds from the start of the file. Each shot is laid after the last: its
picture on V1, its sound on A1, the two linked when a file has both. The whole
assembly is one transaction, so it lands as one undo step or not at all, and
the project is written only if every shot went in.
"""

import argparse
import csv
import os
import sys
from fractions import Fraction

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from cutreel_script import Session, frames, seconds  # noqa: E402


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("shots", help="CSV of path,in,out (seconds)")
    parser.add_argument("project", help="the .cutreel file to make; must not exist yet")
    parser.add_argument("--rate", default="25", help="sequence frame rate (default 25)")
    parser.add_argument("--size", default="1920x1080", help="sequence size (default 1920x1080)")
    parser.add_argument("--name", default="Assembly", help="sequence name")
    args = parser.parse_args()

    width, height = (int(n) for n in args.size.lower().split("x"))
    with open(args.shots, newline="", encoding="utf-8") as f:
        shots = list(csv.DictReader(f))

    with Session(args.project, new=True, save=True) as cut:
        with cut.transaction():
            sequence = cut.call("sequences.create", name=args.name, rate=args.rate,
                                width=width, height=height)["sequence"]
            picture = cut.call("tracks.add", sequence=sequence, kind="video",
                               name="Picture")["track"]
            sound = cut.call("tracks.add", sequence=sequence, kind="audio",
                             name="Sound")["track"]

            imported = {}
            playhead = 0
            for shot in shots:
                path = shot["path"]
                if path not in imported:
                    imported[path] = cut.call("media.import", path=path)
                media = imported[path]

                start = Fraction(shot["in"])
                length = seconds(Fraction(shot["out"]) - start, args.rate)
                placed = []
                for has, track in ((media["hasPicture"], picture), (media["hasSound"], sound)):
                    if has:
                        placed.append(cut.call("clips.place", sequence=sequence, track=track,
                                               media=media["id"],
                                               at=frames(playhead, args.rate),
                                               sourceIn=seconds(start, args.rate),
                                               duration=length)["clip"])
                if len(placed) == 2:
                    cut.call("clips.link", sequence=sequence, clips=placed)
                playhead += length["frames"]

        described = cut.call("project.describe")
    cut_sequence = described["sequences"][0]
    print(f"{args.project}: {len(shots)} shots, "
          f"{cut_sequence['duration']['frames']} frames at {cut_sequence['rate']} fps")
    return 0


if __name__ == "__main__":
    sys.exit(main())
