# Licence texts

The full text of every licence CutReel's binaries are distributed under or
depend on. `../THIRD-PARTY.md` is the index: it says which component is under
which of these, who holds the copyright, and why the combined work is GPL-3.0.
This directory is only the texts themselves.

| File | Applies to |
|---|---|
| `GPL-3.0.txt` | **The licence the CutReel binaries are conveyed under.** Also Qt's LGPL-3.0 supplements it |
| `LGPL-3.0.txt` | Qt 6 — read together with `GPL-3.0.txt`, which it modifies |
| `GPL-2.0.txt` | The version x264, x265 and GPL-enabled FFmpeg name. All three are "or later", which is what allows the GPL-3.0 above |
| `FFmpeg.md` | FFmpeg's own statement of which of its parts are under what |
| `SDL2.txt` | SDL2 (Zlib licence, with its copyright notice) |
| `nlohmann-json.txt` | nlohmann/json (MIT, with its copyright notice) |
| `zlib.txt` | zlib (Zlib licence, with its copyright notice) |
| `ICU.txt` | ICU 73.2, which Qt's Linux binaries carry and so the `.deb` does: Unicode's licence, and the terms of the dictionaries and code ICU includes. From `icu4c/LICENSE` at ICU's tag `release-73-2` |
| `spdx/` | The code inside Qt: the standard text of each licence it is under, by SPDX identifier. See below |

CutReel's own source code is Apache-2.0; that text is `../LICENSE`, not here,
because it is the licence of this repository rather than of something vendored
into it.

Every file here is a verbatim copy of the text the upstream project, or for
`spdx/` the SPDX project, publishes. They are copied in rather than fetched at
build time so that a package can be built, and its licence obligations checked,
without a network. The program carries them too, compiled in, and shows them
under Help ▸ Third-Party Licences.

## `spdx/`

The standard texts of the licences Qt's bundled code is under: FreeType's FTL,
libjpeg's IJG, libpng's, the Unicode licence, MIT, the BSD licences, MPL-2.0
and the rest, one file per SPDX identifier, named `<identifier>.txt`.
`../THIRD-PARTY.md` says which component is under which, under "Inside Qt",
with each component's copyright lines: a standard text is a template, and
where it says `<year>` or `<owner>`, those lines are what it means.

They are copied verbatim from the SPDX License List data, release 3.29.0
(<https://github.com/spdx/license-list-data>, the `text/` directory at tag
`v3.29.0`). A licence Qt starts naming after an upgrade needs its file added
here from the same place; `scripts/qt_attributions.py` lists any that are
missing, and the core tests fail until they are present.

## `bundled/`, in a Linux or macOS package

Not in the repository. When a `.deb` or `.dmg` is built,
`scripts/bundled_notices.py` writes the licence file of each package the
program's libraries were copied from: Ubuntu's
`/usr/share/doc/<package>/copyright`, or the licence files of the Homebrew
keg. On Linux they are here, in `bundled/`, and `BUNDLED.md` beside
`THIRD-PARTY.md` says which library came from which package and where its
source is. In the macOS bundle both are in `cutreel.app/Contents/Resources`.
