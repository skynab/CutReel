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

## The open project

`Session.connect()` talks to the editor instead, and edits whatever project it
has open. Turn on Tools > Allow Scripts to Connect first.

```python
with Session.connect() as cut:
    sequence = cut.call("project.describe")["activeSequence"]
    with cut.transaction():
        cut.call("markers.add", sequence=sequence, at=frames(50, 25), name="Look here")
```

Each call, or each transaction, is one step in the editor's undo history.
While a transaction is open the editor takes no edits by hand, and its notice
can stop the script, which undoes what the transaction had done. One script
connects at a time. `project.open` and `project.save` are the editor's to do,
so they are refused here.

The editor listens at `cutreel-scripts`: a named pipe on Windows, a socket in
the account's runtime folder on Linux, and in the temporary folder on macOS.
Set `CUTREEL_SOCKET` to choose another name, for both the editor and the
script.

The editor's own actions can be run too, the ones that ask nothing first:

```python
with Session.connect() as cut:
    print([a["id"] for a in cut.call("actions.list")["actions"]])
    print(cut.run_action("match-shot"))  # what it would have said in a box
```

An action works as its keystroke would, at the playhead and on the selection.
What it would have shown in a message box comes back as a list instead. A
script puts both where it wants them first:

```python
with Session.connect() as cut:
    cut.call("editor.setPlayhead", at=frames(120, 25))
    cut.run_action("add-title")              # a title at frame 120
    cut.call("editor.select", clips=["clip-42"])
    cut.run_action("title-fade-in")
    print(cut.call("editor.describe"))       # sequence, playhead, selection
```

The playhead goes on a frame of the sequence the editor shows, or is refused;
`editor.select` with no clips clears the selection.

## Rendering

A render runs as a job. The script can carry on while it does, and the editor
stays usable. `render` starts one and waits for it to finish:

```python
done = cut.render(sequence, "cut.mov", end=frames(250, 25),
                  on_progress=lambda p: print(p["framesDone"], "/", p["framesTotal"]))
print(done["framesEncoded"], "frames,", "copied" if done["copied"] else "re-encoded")
```

The options are `render.start`'s: `start`, `end`, `audio`, `copy`,
`videoCodec`, `audioCodec`, `bitRate`, `width`, `height`, and `replace`,
without which an existing file is refused. A render that fails or is called
off raises `ScriptError` and leaves no file behind, and a file it would have
replaced stays as it was. Headless, the tool waits for every render before it
exits; a script that disconnects from the editor stops its renders.

What is written follows the file's name: `mix.wav` is the sound alone, with no
picture drawn. A picture sequence -- a name like `shot_%06d.png` -- is refused
with `unsupported`, because its frames cannot all be moved into place at once;
the Deliver workspace makes those.

Since 1.4, `role` renders one role's sound alone, a stem: the mix with every
other role left out, through the same faders and processing. `alpha=True`
keeps the transparency, so a graphic over nothing is clear rather than black.
Only ProRes in a `.mov` can hold it here, and asking any other file for it
fails the render with a message that names the codec. A stem per role, beside
the mix; a role nothing carries comes out silent, the same length as the rest:

```python
for role in ("dialogue", "music", "effects", "ambience"):
    cut.render(sequence, f"mix_{role}.wav", role=role)
cut.render(sequence, "titles.mov", alpha=True, audio=False)
```

Since 1.5, `bitDepth` asks for bits a channel for the picture; without it a
file gets its codec's own depth. A `.mov` is ProRes, which is 10 bits already.
`bitDepth=10` on an `.mp4` asks for H.264 High 10, where this build's x264 can
write it. Few phones and no web browser play High 10. A depth the file's codec
cannot hold fails the render with a message that names the codec, the same as
`alpha`; one no picture is written at, such as 9, is refused before anything
starts:

```python
cut.render(sequence, "master.mov")                 # 10-bit ProRes
cut.render(sequence, "high10.mp4", bitDepth=10)    # H.264 High 10
```

`api.methods` gives a parameter that came later than its method a `since` of
its own, so a script can tell that `role` and `alpha` need 1.4 or later, and
`bitDepth` 1.5.

For more than one at a time, call `render.start` yourself and read
`cut.notification()` for the `render.progress` and `render.finished` that
follow.

## Examples

Run from the repository root:

```
python clients/python/examples/assemble_from_csv.py clients/python/examples/shots.csv cut.cutreel
python clients/python/examples/add_markers.py cut.cutreel clients/python/examples/markers.csv
```

```
python clients/python/examples/render_sequences.py cut.cutreel renders/
```

The first lays a list of shots end to end, with picture and sound linked. The
second adds markers from a list of times. Each runs as one transaction. The
third renders every sequence to a file of its own; with `--live` instead of a
project, it renders what the editor has open.

Why scripting works this way is in `docs/adr/0015-scripting-is-a-json-protocol.md`.
