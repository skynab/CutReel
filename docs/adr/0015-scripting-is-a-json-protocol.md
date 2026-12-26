# ADR-015: Scripting is a JSON protocol, and only its catalogue is promised

**Status:** accepted; phases 1 to 3 implemented
**Date:** 2026-12-17, phase 3 on 2026-12-18

## Context

Every change to a project already goes through one path: an edit operation
builds a command and the undo stack executes it. Scripting has to reach that
path from outside the C++ code, and whatever it reaches becomes a contract.
Scripts are written against it and break when it moves.

The obvious things to expose are the wrong ones. `edit/Operations.h` has 87
operations and changes most weeks; the model's classes change with it; the
`.cutreel` file is versioned for the program's own sake, not for scripts. Any
of the three, published, freezes what the program most needs to keep moving.

There was also a choice of how scripts run: an interpreter built into the app
(Lua, Python, JavaScript) or a separate process that talks to it.

## Decision

**A script talks JSON-RPC 2.0 to a catalogue of methods, and the catalogue is
the whole of the contract.** It lives in `script/` (`zaro::script`, Qt-free like
core). Each method has a name such as `clips.place`, declared parameters, a
result shape and the API version it arrived in. Handlers build commands from
`Operations.h`, so a scripted edit is the same edit a hand would make, but
nothing about the operations shows through. `api.methods` lists the catalogue,
and `core/tests/script/contract.json` is the checked-in copy a version promises.
A test compares the two. Changing the catalogue means refreshing that copy
(`cutreel-script --contract`) and raising the version in the same commit: the
minor number when the change only adds, the major number otherwise. A
parameter added to a method that already existed carries a `since` of its own,
so a script can tell what an older editor would refuse.

**Values on the wire are the contract's own.**

- Ids are opaque strings such as `"clip-42"`. Clients compare them and hand them
  back; they never parse them.
- Times are rational, `{"frames": 1001, "rate": "30000/1001"}`, never seconds as
  a float (ADR-001). A time that falls between two of the sequence's frames is
  refused, not rounded. Rounding a cut is a decision, so a script makes it,
  where it can be seen.
- Errors carry a name from a fixed list (`not-found`, `invalid-params`,
  `invalid-state`, ...) in `data.code`, beside the JSON-RPC number.

**Scripts run in their own process.** There are two ways to reach the
catalogue, and they share every line of it:

- `cutreel-script`, a headless tool that reads requests from stdin and answers
  on stdout, against a project file.
- The open project in the editor, over a local socket (`app::ScriptServer`): a
  named pipe on Windows, a socket elsewhere, called `cutreel-scripts` unless
  `CUTREEL_SOCKET` says otherwise. On Linux the socket goes in the account's
  runtime folder rather than `/tmp`, which every account shares.

The socket is off until Tools > Allow Scripts to Connect turns it on, and that
item stays ticked while scripts can connect. Only this user's account can
connect, and only one script at a time: two would share one undo history.
`project.open` and `project.save` are not offered there, because the window
owns the file.

No interpreter ships with the program. Python is served by a small client in
`clients/python/` using only the standard library, and any other language can
write the same JSON lines. An embedded language stays possible later, as
another way into the same catalogue rather than a second contract.

**While a script's transaction is open, the editor takes no hand edits.** A
window-modal notice says a script is busy. An edit made by hand then would land
in the script's undo step, and an abort would take it away. The notice's Stop
the Script button aborts the transaction, and the script hears about it when it
next commits. A script that disconnects mid-transaction is aborted the same
way.

**Every scripted edit is undoable.** Outside a transaction each call is its own
undo step, even an edit that would merge during a drag. `transaction.begin` and
`commit` fold several calls into one step; `abort`, or input that ends inside a
transaction, undoes everything since `begin`.

**A render is a job, and says how it goes in notifications.** `render.start`
copies the project, queues a render of it and answers at once with a job id.
The session renders on a thread of its own, one job at a time, while the
script goes on calling. `render.progress` (at most ten a second) and
`render.finished` arrive as JSON-RPC notifications, and `render.status` and
`render.cancel` look after a job. Both transports write every line on one
thread, after the reply in hand, so a job is never heard of before the reply
that started it. The library links no encoder: the host hands it a renderer,
the export dialog's own (`zaro::script_render`). A render is written beside
the file it was asked for and moved over it only once complete, so a failed
or cancelled one leaves nothing that looks finished and takes nothing away. It
will not write over a file unless the call says `replace`. What the file is
follows its name, as it does for every caller of the renderer: a `.wav` is the
sound alone. A name with a frame number in it, which makes a picture sequence,
is refused: a file per frame cannot all be moved into place at once, so a
render stopped halfway would leave half a sequence that looks delivered.
`role` renders one role's sound alone, a stem, and `alpha` keeps the picture's
transparency; a file that cannot hold it fails the job, naming its codec,
because only the encoder knows what a codec can carry. `bitDepth` (1.5) asks
for bits a channel under the same rule: a depth no picture is written at is
refused before the job is queued, and one the file's codec cannot hold fails
the job, naming the codec. A
failed render fails the script, as a failed request does. Ending input waits for every
render headless; a script that disconnects from the editor takes its renders
with it.

**The editor's actions are reachable, but only some.** `actions.run` runs an
action by its keymap id, as its keystroke would: at the playhead, on the
selection. Only an action marked `scriptable` in the action catalogue can be
run. It must open no dialog, menu or progress window, write no file a call
did not name, leave the window and the project in place, and not walk the
undo history, which inside a transaction would take apart the script's own
step. 47 of the 88 qualify. Anything one of them would have said in a message
box is returned to the script instead. The ids of the scriptable ones are part
of the contract, so taking one off the list is a breaking change. Only the
editor has actions; headless, `actions.run` is refused.

An action acts where the playhead is and on what is selected, so a script
puts both there first: `editor.setPlayhead` and `editor.select`, with
`editor.describe` to read them, the playhead in the sequence's frames as its
clips' times are. The playhead goes on one of the shown
sequence's frames, from the first to the last with a picture, or is refused;
selected clips must be in that sequence. These change no project, so they make
no undo step. Like actions, they are the editor's alone.

## Consequences

- `Operations.h`, the model and the file format stay free to change. A change
  that breaks a method is caught by that method's tests and fixed in its
  handler, not passed on to scripts.
- An out-of-process script costs a round trip per call. That is nothing for
  edits and far too much for work per frame, which is why per-frame callbacks
  are not part of this design.
- The program ships no interpreter runtime, so there is nothing extra to package,
  sign or notarise on three platforms. A script that crashes cannot take the app
  down with it. The app links Qt Network for `QLocalServer`, and for nothing
  that talks to another machine.
- A transaction that both imports media and edits a sequence is one undo step,
  like any other: `CommandStack::Group` keeps edits it cannot merge side by side
  inside its one step, so a project edit and a sequence edit no longer split it.
- Sequences had no operation that created them; `edit::makeAddSequence` was
  added for `sequences.create`.
- The contract now lists notifications and the scriptable action ids beside
  the methods and errors. Marking an action scriptable is a minor version;
  unmarking one is a major.
- `cutreel-script` links Qt Gui, for the font engine a render draws titles
  with. It makes a `QGuiApplication` only when a script first renders.

The design and the phases after this one are in the scripting proposal agreed
on 2026-12-17.
