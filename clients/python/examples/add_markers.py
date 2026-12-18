"""Add markers to a sequence from a list.

    python add_markers.py cut.cutreel markers.csv [--sequence sequence-1]

markers.csv has a header and the columns seconds, name and, optionally, note.
Each marker lands on the frame nearest its time. They go in as one transaction,
and the project is saved only if every one of them did.
"""

import argparse
import csv
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from cutreel_script import Session, seconds  # noqa: E402


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("project", help="the .cutreel file to add markers to")
    parser.add_argument("markers", help="CSV of seconds,name[,note]")
    parser.add_argument("--sequence", help="which sequence; default the one it opens on")
    args = parser.parse_args()

    with open(args.markers, newline="", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))

    with Session(args.project, save=True) as cut:
        described = cut.call("project.describe")
        wanted = args.sequence or described["activeSequence"]
        matches = [s for s in described["sequences"] if s["id"] == wanted]
        if not matches:
            raise SystemExit(f"{args.project} has no sequence {wanted}")
        sequence = matches[0]

        with cut.transaction():
            for row in rows:
                marker = cut.call("markers.add", sequence=sequence["id"],
                                  at=seconds(row["seconds"], sequence["rate"]),
                                  name=row["name"])["marker"]
                if row.get("note"):
                    cut.call("markers.update", sequence=sequence["id"], marker=marker,
                             note=row["note"])

        after = cut.call("project.describe")
    count = sum(len(s["markers"]) for s in after["sequences"] if s["id"] == sequence["id"])
    print(f"{args.project}: {len(rows)} markers added to {sequence['name']}, {count} in all")
    return 0


if __name__ == "__main__":
    sys.exit(main())
