"""Build the showcase project from the footage make_footage.py draws.

    python make_project.py <footage folder> <project.cutreel>

The four shots go end to end on V1 with their sound on A1, the music bed runs
under them on A2, and three titles sit on V2. cutreel-cut lays the clips down,
so the cut is made the way the program makes one; this script only moves the
music to its own track and adds the titles, which cutreel-cut has no flags for.
"""

import json
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
CUT = REPO / "build" / "windows-release" / "bin" / "cutreel-cut.exe"
SHOTS = ["sunset_hills", "neon_grid", "fractal_zoom", "aurora"]
RATE = "25"

# (text, start frame, length in frames, point size, centre y, typed on)
TITLES = [
    ("CutReel", 12, 170, 150.0, -230.0, True),
    ("Cut · Grade · Mix · Deliver", 215, 160, 84.0, -300.0, False),
    ("Free and open source", 615, 170, 84.0, -300.0, True),
]


def span(start, length):
    return {"duration": {"frames": length, "rate": RATE}, "start": {"frames": start, "rate": RATE}}


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    footage, project = Path(sys.argv[1]), Path(sys.argv[2])
    media = [str(footage / f"{name}.mp4") for name in SHOTS] + [str(footage / "music_bed.wav")]
    subprocess.run([str(CUT), str(project), *media], check=True)

    doc = json.loads(project.read_text(encoding="utf-8"))
    seq = doc["sequences"][0]
    ids = [doc["activeSequence"]]
    for m in doc["media"]:
        ids.append(m["id"])
    for track in seq["videoTracks"] + seq["audioTracks"]:
        ids.append(track["id"])
        ids += [c["id"] for c in track["clips"]] + [c.get("link", 0) for c in track["clips"]]
    next_id = max(ids) + 1

    def new_id():
        nonlocal next_id
        next_id += 1
        return next_id - 1

    # The music landed at the end of A1; give it a track of its own from the top.
    a1 = seq["audioTracks"][0]
    music = next(c for c in a1["clips"] if c["name"] == "music_bed.wav")
    a1["clips"].remove(music)
    music.pop("link", None)
    music["timelineRange"]["start"]["frames"] = 0
    seq["audioTracks"].append({"clips": [music], "id": new_id(), "kind": "audio", "locked": False,
                               "muted": False, "name": "A2"})

    titles = []
    for text, start, length, size, centre_y, typed in TITLES:
        clip = {
            "enabled": True,
            "graphic": {"kind": "text", "text": text, "pointSize": size, "bold": True,
                        "width": 1600.0, "height": 260.0, "centreY": centre_y},
            "id": new_id(),
            "name": text,
            "source": 0,
            "sourceRange": span(0, length),
            "timelineRange": span(start, length),
        }
        if typed:
            clip["animation"] = {"textReveal": [
                {"time": {"frames": 0, "rate": RATE}, "value": 0.0},
                {"time": {"frames": 45, "rate": RATE}, "value": 1.0},
            ]}
        titles.append(clip)
    seq["videoTracks"].append({"clips": titles, "id": new_id(), "kind": "video", "locked": False,
                               "muted": False, "name": "V2"})
    seq["name"] = "Main cut"
    project.write_text(json.dumps(doc, indent=2), encoding="utf-8")
    print(f"{project}: {len(SHOTS)} shots, music on A2, {len(titles)} titles on V2")


if __name__ == "__main__":
    main()
