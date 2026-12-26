#!/usr/bin/env python3
"""Say what the Linux and macOS packages carry from the machine that built them.

The .deb copies into lib/cutreel every library the program links that is not
the machine's own: Ubuntu's FFmpeg and SDL2, and the several dozen codec,
network and format libraries they link in turn. The .dmg copies Homebrew's
into cutreel.app/Contents/Frameworks the same way. THIRD-PARTY.md cannot list
them, because they are whatever that distribution or Homebrew built on the day.
Each is under its own licence, and most of those licences ask for their notice
to go with the binary.

So this runs when the package is built, after the libraries are copied in. It
asks the package manager which package each one came from, copies that
package's licence file in beside it, and writes BUNDLED.md: a table in
THIRD-PARTY.md's own format, which Help > Third-Party Licences reads and lists.

    bundled_notices.py linux --libdir <...>/usr/lib/cutreel --doc <...>/usr/share/doc/CutReel
    bundled_notices.py macos --frameworks <...>/cutreel.app/Contents/Frameworks \\
                             --doc <...>/cutreel.app/Contents/Resources

On Linux, dpkg names the package. Its licence is /usr/share/doc/<package>/
copyright, and its source is the distribution's source package, at the version
installed. On macOS, the file's keg in Homebrew's Cellar names the formula.
Its licence is the LICENSE, COPYING and similar files the keg carries, and the
SPDX expression the formula declares. Its source is the formula's source
archive and the formula itself, which holds any patches.

Qt's own libraries are skipped: THIRD-PARTY.md lists Qt, and what is inside it.
So is the ICU that Qt's Linux binaries carry beside Qt Core, when no package
owns it: THIRD-PARTY.md lists that too. A file no package owns is listed as not
identified. It is not an error, so that
a package can still be built, but `--strict` makes it one, and CI warns.
"""

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

LICENCE_NAMES = re.compile(r"^(licen[cs]e|copying|copyright|notice|unlicense)", re.IGNORECASE)
NOTICE = "BUNDLED.md"
TEXTS = "licenses/bundled"


def run(*command):
    """A command's output, or None when it fails or is not there.

    dpkg-query -S is the exception: it fails when any one of its patterns
    matches nothing, and still prints what the others matched, so its output
    is kept whatever the exit status."""
    try:
        result = subprocess.run(command, capture_output=True, text=True, errors="replace")
    except OSError:
        return None
    if result.returncode == 0 or command[:2] == ("dpkg-query", "-S"):
        return result.stdout
    return None


def is_qt(name):
    """Qt's own libraries and frameworks, which THIRD-PARTY.md already lists."""
    return bool(re.match(r"^(libQt6|Qt[A-Za-z0-9]+\.framework$)", name))


# The ICU Qt's Linux binaries keep in their lib/, beside libQt6Core, which the
# .deb takes along with Qt. No package owns that copy; THIRD-PARTY.md lists it,
# at this version. A Qt that brings another ICU shows up as not identified
# until THIRD-PARTY.md, licenses/ICU.txt and this pattern are moved on together.
QT_ICU = re.compile(r"^libicu(data|i18n|uc)\.so\.73(\.2)?$")


def came_with_qt(name):
    """A file no package owns that THIRD-PARTY.md lists as Qt's companion."""
    return bool(QT_ICU.match(name))


def cell(text):
    """Text that cannot end a table cell early."""
    return " ".join(str(text).replace("|", "/").split())


# --- Linux -------------------------------------------------------------------

def owning_packages(dpkg_output, name):
    """The packages `dpkg-query -S` says own a file called `name`."""
    packages = []
    for line in (dpkg_output or "").splitlines():
        owner, separator, path = line.partition(": ")
        if not separator or not path.startswith("/") or os.path.basename(path) != name:
            continue
        # "diversion by <package> from: <path>" says who moved a file, not who owns it.
        if owner.startswith("diversion by "):
            continue
        for package in owner.split(", "):
            package = package.split(":")[0].strip()
            if package and package not in packages:
                packages.append(package)
    return packages


def dep5_licences(copyright_text):
    """The licence names a machine-readable Debian copyright file gives, in order.

    Empty for a file in free form, which says its terms in prose."""
    paragraphs = re.split(r"\n[ \t]*\n", copyright_text.replace("\r\n", "\n").strip())
    if not paragraphs or not re.search(r"^Format:.*copyright-format", paragraphs[0], re.MULTILINE):
        return []
    names = []
    for paragraph in paragraphs:
        # The licences of files: the header's and each Files stanza's. A
        # stand-alone License paragraph is a licence's text, named again.
        if not (paragraph is paragraphs[0] or re.search(r"^Files:", paragraph, re.MULTILINE)):
            continue
        found = re.search(r"^License:[ \t]*(.+)$", paragraph, re.MULTILINE)
        if found:
            name = found.group(1).strip()
            if name and name not in names:
                names.append(name)
    return names


def source_link(os_release, source, version):
    """Where a distribution keeps the source package at this version."""
    distribution = os_release.get("ID", "")
    if distribution == "ubuntu":
        return f"https://launchpad.net/ubuntu/+source/{source}/{version}"
    if distribution == "debian":
        return f"https://sources.debian.org/src/{source}/{version}/"
    return ""


def read_os_release(path="/etc/os-release"):
    values = {}
    try:
        for line in Path(path).read_text(encoding="utf-8").splitlines():
            key, separator, value = line.partition("=")
            if separator:
                values[key.strip()] = value.strip().strip('"')
    except OSError:
        pass
    return values


def linux_rows(libdir, texts_dir, query=run, os_release=None, doc_root=Path("/usr/share/doc")):
    """The packages the libraries came from, the files nobody owns, and of
    those the ones that came with Qt, which THIRD-PARTY.md lists."""
    os_release = os_release if os_release is not None else read_os_release()
    by_package = {}
    unidentified = []
    with_qt = []
    names = [path.name for path in sorted(libdir.iterdir())
             if path.is_file() and ".so" in path.name and not is_qt(path.name)]
    # One question for all of them: each -S reads every installed package's
    # file list, and there are several dozen libraries.
    owners = query("dpkg-query", "-S", *(f"*/{name}" for name in names)) if names else ""
    for name in names:
        packages = owning_packages(owners, name)
        if not packages:
            (with_qt if came_with_qt(name) else unidentified).append(name)
            continue
        by_package.setdefault(packages[0], []).append(name)

    rows = []
    for package, files in sorted(by_package.items()):
        fields = (query("dpkg-query", "-W", "-f",
                        "${Version}\t${source:Package}\t${source:Version}\t${Homepage}",
                        package) or "").split("\t")
        version, source, source_version, homepage = (fields + ["", "", "", ""])[:4]
        copyright_file = doc_root / package / "copyright"
        text_name = f"{package}.txt"
        try:
            copyright_text = copyright_file.read_text(encoding="utf-8", errors="replace")
        except OSError:
            copyright_text = ""
        if copyright_text:
            (texts_dir / text_name).write_text(copyright_text, encoding="utf-8")
        licences = dep5_licences(copyright_text)
        link = source_link(os_release, source or package, source_version or version)
        rows.append({
            "name": package,
            "url": homepage,
            "version": version,
            "licence": ", ".join(licences) if licences else
                       ("See its copyright file" if copyright_text else "No copyright file found"),
            "text": f"{TEXTS}/{text_name}" if copyright_text else "",
            "source": f"{source or package} {source_version or version}",
            "source_url": link,
            "what": "Provides " + ", ".join(files),
        })
    return rows, unidentified, with_qt


# --- macOS -------------------------------------------------------------------

def keg_of(path, cellar):
    """The (formula, version, keg directory) a resolved path lies in, if in the Cellar."""
    try:
        relative = path.resolve().relative_to(cellar.resolve())
    except ValueError:
        return None
    if len(relative.parts) < 3:
        return None
    formula, version = relative.parts[0], relative.parts[1]
    return formula, version, cellar / formula / version


def find_keg(name, prefix):
    """The keg a library of this name was copied from.

    Through opt/, whose links name the version Homebrew considers current;
    straight from the Cellar where opt/ has no such link, newest version first."""
    cellar = prefix / "Cellar"
    for candidate in sorted((prefix / "opt").glob(f"*/lib/{name}")):
        found = keg_of(candidate, cellar)
        if found:
            return found
    for candidate in sorted(cellar.glob(f"*/*/lib/{name}"), reverse=True):
        found = keg_of(candidate, cellar)
        if found:
            return found
    return None


def keg_licence_files(keg):
    """The licence files a keg carries: at its top, and in share/doc."""
    found = [path for path in sorted(keg.iterdir()) if path.is_file() and LICENCE_NAMES.match(path.name)]
    doc = keg / "share" / "doc"
    if doc.is_dir():
        for folder in sorted(doc.iterdir()):
            if folder.is_dir():
                found += [path for path in sorted(folder.iterdir())
                          if path.is_file() and LICENCE_NAMES.match(path.name)]
    return found


def macos_rows(frameworks, texts_dir, prefix, formulae):
    """`formulae` is `brew info --json=v2 --installed`'s, by formula name."""
    cellar = prefix / "Cellar"
    by_formula = {}
    unidentified = []
    for path in sorted(frameworks.iterdir()):
        if is_qt(path.name) or not (path.name.endswith(".dylib") or path.name.endswith(".framework")):
            continue
        found = find_keg(path.name, prefix)
        if not found:
            unidentified.append(path.name)
            continue
        formula, version, keg = found
        entry = by_formula.setdefault(formula, {"version": version, "keg": keg, "files": []})
        entry["files"].append(path.name)

    rows = []
    for formula, entry in sorted(by_formula.items()):
        info = formulae.get(formula, {})
        licence = info.get("license") or ""
        files = keg_licence_files(entry["keg"])
        text_name = f"{formula}.txt"
        parts = []
        for path in files:
            parts.append(f"===== {path.relative_to(entry['keg'])} =====\n\n"
                         + path.read_text(encoding="utf-8", errors="replace").rstrip() + "\n")
        if not parts and licence:
            parts.append(f"Homebrew's formula {formula} declares its licence as {licence}. "
                         "Its keg carries no licence file of its own.\n")
        if parts:
            (texts_dir / text_name).write_text("\n".join(parts), encoding="utf-8")
        stable = ((info.get("urls") or {}).get("stable") or {}).get("url", "")
        letter = formula[0].lower()
        rows.append({
            "name": formula,
            "url": info.get("homepage", ""),
            "version": entry["version"],
            "licence": licence or ("See its licence files" if files else "Not declared"),
            "text": f"{TEXTS}/{text_name}" if parts else "",
            "source": os.path.basename(stable) or formula,
            "source_url": stable or
            f"https://github.com/Homebrew/homebrew-core/blob/HEAD/Formula/{letter}/{formula}.rb",
            "what": "Provides " + ", ".join(entry["files"]) +
                    f". Built by Homebrew's formula {formula}, which holds any patches it applies",
        })
    return rows, unidentified


# --- The notice --------------------------------------------------------------

def notice(heading, origin, rows, unidentified):
    lines = [
        f"# What this package carries from {origin}",
        "",
        "Written by `scripts/bundled_notices.py` when this package was built. These",
        "are the libraries it copied in from the machine that built it, beside the",
        "ones `THIRD-PARTY.md` lists. Each one's licence is its own package's, in",
        f"`{TEXTS}/`, and its source is the one the Source column names.",
        "",
        f"## {heading}",
        "",
        "| Component | Version | Licence | Full text | Source | What it does here |",
        "|---|---|---|---|---|---|",
    ]
    for row in rows:
        name = f"[{cell(row['name'])}]({row['url']})" if row["url"] else cell(row["name"])
        text = f"`{row['text']}`" if row["text"] else ""
        source = (f"[{cell(row['source'])}]({row['source_url']})" if row["source_url"]
                  else cell(row["source"]))
        lines.append(f"| {name} | {cell(row['version'])} | {cell(row['licence'])} | {text} | "
                     f"{source} | {cell(row['what'])} |")
    for name in unidentified:
        lines.append(f"| {cell(name)} | | Not identified | | | Bundled, but no package on the "
                     f"build machine owns it |")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("platform", choices=["linux", "macos"])
    parser.add_argument("--libdir", type=Path, help="Linux: where the libraries were copied")
    parser.add_argument("--frameworks", type=Path, help="macOS: the bundle's Contents/Frameworks")
    parser.add_argument("--doc", type=Path, required=True,
                        help=f"where {NOTICE} and {TEXTS}/ are written")
    parser.add_argument("--strict", action="store_true",
                        help="fail when a library cannot be identified")
    args = parser.parse_args()

    texts_dir = args.doc / TEXTS
    texts_dir.mkdir(parents=True, exist_ok=True)
    if args.platform == "linux":
        if not args.libdir or not args.libdir.is_dir():
            sys.exit(f"bundled_notices: no library directory at {args.libdir}")
        release = read_os_release()
        origin = release.get("PRETTY_NAME", "the distribution")
        rows, unidentified, with_qt = linux_rows(args.libdir, texts_dir, os_release=release)
        heading = f"Bundled from {origin}"
    else:
        if not args.frameworks or not args.frameworks.is_dir():
            sys.exit(f"bundled_notices: no Frameworks directory at {args.frameworks}")
        prefix = Path((run("brew", "--prefix") or "").strip() or "/opt/homebrew")
        listing = json.loads(run("brew", "info", "--json=v2", "--installed") or '{"formulae": []}')
        formulae = {item["name"]: item for item in listing.get("formulae", [])}
        origin = "Homebrew"
        rows, unidentified = macos_rows(args.frameworks, texts_dir, prefix, formulae)
        with_qt = []
        heading = "Bundled from Homebrew"

    (args.doc / NOTICE).write_text(notice(heading, origin, rows, unidentified), encoding="utf-8")
    print(f"bundled_notices: {len(rows)} packages, {len(unidentified)} files not identified, "
          f"in {args.doc / NOTICE}")
    if with_qt:
        print(f"  with Qt, and listed in THIRD-PARTY.md: {', '.join(with_qt)}")
    for name in unidentified:
        # An annotation on the run where CI builds the package, a line elsewhere.
        prefix = "::warning::" if os.environ.get("GITHUB_ACTIONS") else "  not identified: "
        print(f"{prefix}{name} is bundled, but no package on this machine owns it")
    return 1 if args.strict and unidentified else 0


if __name__ == "__main__":
    sys.exit(main())
