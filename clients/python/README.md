# Scripting CutReel from Python

`cutreel_script.py` runs `cutreel-script` and talks to it: one JSON-RPC 2.0
request a line, one reply a line. It uses only the standard library, so it can
be copied next to a script and used as it is.

```python
from cutreel_script import Session, frames

with Session("cut.cutreel", new=True, save=True) as cut:
    with cut.transaction():
        sequence = cut.call("sequences.create", name="Cut", rate="25",
                            width=1920, height=1080)["sequence"]
        track = cut.call("tracks.add", sequence=sequence, kind="video")["track"]
        media = cut.call("media.import", path="A001.mov")
        cut.call("clips.place", sequence=sequence, track=track, media=media["id"],
                 at=frames(0, 25), duration=frames(50, 25))
```

The methods are the catalogue's, not this module's. `cut.call("api.methods")`
lists them, and `core/tests/script/contract.json` is the copy this version
promises. A refused call raises `ScriptError`, whose `code` is the contract's
name for what went wrong.

With `save=True` the project is written when the session closes, and only if
every call succeeded. A script that fails halfway, in the editor or in Python,
leaves the file as it was.

`cutreel-script` is found on the `PATH`, or wherever `CUTREEL_SCRIPT` says.

## Examples

Run from the repository root:

```
python clients/python/examples/assemble_from_csv.py clients/python/examples/shots.csv cut.cutreel
python clients/python/examples/add_markers.py cut.cutreel clients/python/examples/markers.csv
```

The first lays a list of shots end to end, with picture and sound linked. The
second adds markers from a list of times. Each runs as one transaction.

Why scripting works this way is in `docs/adr/0015-scripting-is-a-json-protocol.md`.
