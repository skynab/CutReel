# ADR-015: Scripting is a JSON protocol, and only its catalogue is promised

**Status:** accepted; phase 1 implemented
**Date:** 2026-12-17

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
minor number when the change only adds, the major number otherwise.

**Values on the wire are the contract's own.**

- Ids are opaque strings such as `"clip-42"`. Clients compare them and hand them
  back; they never parse them.
- Times are rational, `{"frames": 1001, "rate": "30000/1001"}`, never seconds as
  a float (ADR-001). A time that falls between two of the sequence's frames is
  refused, not rounded. Rounding a cut is a decision, so a script makes it,
  where it can be seen.
- Errors carry a name from a fixed list (`not-found`, `invalid-params`,
  `invalid-state`, ...) in `data.code`, beside the JSON-RPC number.

**Scripts run in their own process.** The first transport is `cutreel-script`, a
headless tool that reads requests from stdin and answers on stdout. The app
will listen on a local socket, off by default, once the headless contract has
proved itself. No interpreter ships with the program. Python is served by a
small client in `clients/python/` using only the standard library, and any
other language can write the same JSON lines. An embedded language stays
possible later, as another way into the same catalogue rather than a second
contract.

**Every scripted edit is undoable.** Outside a transaction each call is its own
undo step, even an edit that would merge during a drag. `transaction.begin` and
`commit` fold several calls into one step; `abort`, or input that ends inside a
transaction, undoes everything since `begin`.

## Consequences

- `Operations.h`, the model and the file format stay free to change. A change
  that breaks a method is caught by that method's tests and fixed in its
  handler, not passed on to scripts.
- An out-of-process script costs a round trip per call. That is nothing for
  edits and far too much for work per frame, which is why per-frame callbacks
  are not part of this design.
- The program ships no interpreter runtime, so there is nothing extra to package,
  sign or notarise on three platforms. A script that crashes cannot take the app
  down with it.
- A transaction that both imports media and edits a sequence is two undo steps
  today: a project edit and a sequence edit do not fold into one. `abort` takes
  back both. Making it one step is phase 2's work, before the app's socket
  ships.
- Sequences had no operation that created them; `edit::makeAddSequence` was
  added for `sequences.create`.

The design and the phases after this one are in the scripting proposal agreed
on 2026-12-17.
