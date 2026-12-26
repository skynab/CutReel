#!/usr/bin/env python3
"""Gather the source that a CutReel release's Windows installer corresponds to.

GPL-3.0 section 6 asks that anyone given CutReel's binaries can get the complete
corresponding source. That is CutReel's own, which every GitHub release carries
as "Source code", and the source of every library the binaries are built from.
On Windows those are vcpkg's ports (FFmpeg, x264, x265, SDL2, zlib,
nlohmann/json) and Qt. This writes them into one archive, to be attached to the
release beside the installer. Then the offer does not depend on each upstream
project keeping that version available; section 6(d) leaves the releaser
answerable if one stops.

    python scripts/release_sources.py --qt-version 6.9.3 --out <dir>

What goes in, and how each part is checked:

- ports/<port>/: every vcpkg port the build installed, as vcpkg built it: the
  portfile, its patches and its scripts, taken from vcpkg's git history at the
  version installed. Each file is checked against the hash vcpkg recorded for
  it in the port's SBOM (vcpkg_installed/<triplet>/share/<port>/vcpkg.spdx.json).
- sources/: the upstream source archive of each port that puts a library or
  headers into the build, checked against the SHA-512 the port pins. Taken from
  vcpkg's downloads directory, so where that is empty -- a build restored from
  a cache downloaded nothing -- run `vcpkg install --only-downloads` first.
- qt/: qtbase, qtsvg and qttranslations at the version the build used, from
  download.qt.io, checked against the SHA-256 Qt publishes beside each.
- sbom/: vcpkg's SBOM of each port, which says the above in SPDX.
- vcpkg.json, README.md (what this is, and how to rebuild from it), SHA256SUMS.

Every check that fails stops the script: an archive that does not match the
build is worse than none, because it would be offered as the source.
"""

import argparse
import hashlib
import io
import json
import os
import re
import subprocess
import sys
import tarfile
import time
import urllib.error
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent

# The Qt modules the Windows installer carries anything from: Core, Gui,
# Widgets, Network and their plugins are qtbase; Svg and the SVG plugins are
# qtsvg; windeployqt adds the qt_*.qm catalogues, which are qttranslations.
QT_MODULES = ["qtbase", "qtsvg", "qttranslations"]
QT_MIRRORS = ["https://download.qt.io/official_releases/qt",
              "https://download.qt.io/archive/qt"]


def fail(message):
    print(f"release_sources: {message}", file=sys.stderr)
    sys.exit(1)


def digest(data, algorithm):
    return hashlib.new(algorithm, data).hexdigest()


def file_digest(path, algorithm):
    hasher = hashlib.new(algorithm)
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            hasher.update(block)
    return hasher.hexdigest()


def project_version():
    text = (REPO / "CMakeLists.txt").read_text(encoding="utf-8")
    found = re.search(r"project\(CutReel\s+VERSION\s+([0-9.]+)", text)
    if not found:
        fail("no project(CutReel VERSION ...) in CMakeLists.txt")
    return found.group(1)


def git(vcpkg_root, *args):
    result = subprocess.run(["git", "-C", str(vcpkg_root), *args], capture_output=True)
    if result.returncode != 0:
        fail(f"git {' '.join(args)} failed in {vcpkg_root}: "
             f"{result.stderr.decode(errors='replace').strip()}")
    return result.stdout


class Port:
    """One installed port, as its SBOM describes it."""

    def __init__(self, sbom_path):
        self.sbom_path = sbom_path
        self.sbom = json.loads(sbom_path.read_text(encoding="utf-8"))
        packages = {package["SPDXID"]: package for package in self.sbom["packages"]}
        port = packages["SPDXRef-port"]
        self.name = port["name"]
        version, _, port_version = port["versionInfo"].partition("#")
        self.version = version
        self.port_version = int(port_version or 0)
        files = {entry["SPDXID"]: entry for entry in self.sbom.get("files", [])}
        contains = {}
        for relation in self.sbom.get("relationships", []):
            if relation["relationshipType"] == "CONTAINS":
                contains.setdefault(relation["spdxElementId"], []).append(
                    relation["relatedSpdxElement"])

        def hashes(owner):
            out = {}
            for spdx_id in contains.get(owner, []):
                entry = files[spdx_id]
                name = entry["fileName"].removeprefix("./")
                out[name] = next(c["checksumValue"].lower() for c in entry["checksums"]
                                 if c["algorithm"] == "SHA256")
            return out

        # What vcpkg built from, and what it installed.
        self.port_files = hashes("SPDXRef-port")
        self.installed_files = list(hashes("SPDXRef-binary"))
        self.sources = []
        for spdx_id, package in packages.items():
            if not spdx_id.startswith("SPDXRef-resource-"):
                continue
            sha512 = next((c["checksumValue"].lower() for c in package.get("checksums", [])
                           if c["algorithm"] == "SHA512"), None)
            if sha512:
                self.sources.append((package["name"], package.get("downloadLocation", ""), sha512))

    def ships_code(self):
        """Whether the port installs a library or headers, as against a tool or CMake helpers."""
        return any(name.startswith(("bin/", "lib/", "include/")) for name in self.installed_files)


def port_tree(vcpkg_root, baseline, port):
    """The files of `port` at its installed version, from vcpkg's git history."""
    letter = port.name[0].lower()
    versions = json.loads(git(vcpkg_root, "show", f"{baseline}:versions/{letter}-/{port.name}.json"))
    for entry in versions["versions"]:
        named = next((entry[key] for key in ("version", "version-string", "version-date",
                                             "version-semver") if key in entry), None)
        if named == port.version and entry.get("port-version", 0) == port.port_version:
            tree = entry["git-tree"]
            break
    else:
        fail(f"{port.name} {port.version}#{port.port_version} is not in vcpkg's versions "
             f"database at {baseline}")
    # The blobs as stored, read directly: `git archive` would convert line
    # endings wherever the clone is configured to, and vcpkg hashes the
    # stored bytes. Checked below either way.
    listing = git(vcpkg_root, "ls-tree", "-r", "-z", tree).decode("utf-8")
    blobs = []
    for line in filter(None, listing.split("\0")):
        meta, _, path = line.partition("\t")
        _, kind, sha = meta.split()
        if kind == "blob":
            blobs.append((path, sha))
    result = subprocess.run(["git", "-C", str(vcpkg_root), "cat-file", "--batch"],
                            input="".join(f"{sha}\n" for _, sha in blobs).encode("ascii"),
                            capture_output=True, check=True)
    files = {}
    stream = io.BytesIO(result.stdout)
    for path, sha in blobs:
        header = stream.readline().split()
        if len(header) != 3 or header[0].decode() != sha:
            fail(f"git cat-file gave {header} for {path} ({sha})")
        files[path] = stream.read(int(header[2]))
        stream.read(1)  # the newline after each object
    return files


def check_port_files(port, files):
    if set(files) != set(port.port_files):
        fail(f"{port.name}: vcpkg's history has {sorted(set(files) ^ set(port.port_files))} "
             f"where the build's SBOM disagrees")
    for name, data in files.items():
        if digest(data, "sha256") != port.port_files[name]:
            fail(f"{port.name}: {name} is not the file the build used (SHA-256 differs)")


def find_download(downloads, name, location, sha512):
    """The file in vcpkg's downloads that is this source, by its pinned SHA-512."""
    # vcpkg names a GitHub or GitLab archive <owner>-<repo>-<ref>.tar.gz, and
    # a plain download by the file name its portfile gives.
    stem = name.replace("/", "-").lower()
    candidates = [path for path in downloads.iterdir() if path.is_file() and (
        path.name.lower().startswith(stem + "-") or path.name.lower() == stem)]
    for path in candidates:
        if file_digest(path, "sha512") == sha512:
            return path
    fail(f"no file in {downloads} is {name} ({location}) with the SHA-512 its port pins. "
         f"Run `vcpkg install --only-downloads` to fetch the sources first.")


def fetch(url, attempts=3):
    for attempt in range(1, attempts + 1):
        try:
            with urllib.request.urlopen(url, timeout=120) as response:
                return response.read()
        except OSError as error:
            # Not there is an answer, not a failure to try again: Qt moves a
            # release from official_releases to archive once it is superseded.
            if isinstance(error, urllib.error.HTTPError) and error.code == 404:
                raise
            if attempt == attempts:
                raise
            print(f"  {url}: {error}; trying again", flush=True)
            time.sleep(5 * attempt)
    return b""


def qt_source(module, version, cache):
    """A Qt source archive, from `cache` if it is there, else from download.qt.io."""
    name = f"{module}-everywhere-src-{version}.tar.xz"
    series = version.rsplit(".", 1)[0]
    last_error = None
    for mirror in QT_MIRRORS:
        base = f"{mirror}/{series}/{version}/submodules/{name}"
        try:
            published = fetch(base + ".sha256").decode("ascii").split()[0].lower()
        except OSError as error:
            last_error = error
            continue
        local = cache / name if cache else None
        if local and local.is_file():
            data = local.read_bytes()
        else:
            print(f"  downloading {base}", flush=True)
            data = fetch(base)
        if digest(data, "sha256") != published:
            fail(f"{name} does not match the SHA-256 Qt publishes for it ({published})")
        return name, data
    fail(f"{name} is on none of {QT_MIRRORS}: {last_error}")
    return None


def readme(version, qt_version, ports, sources, qt_names, baseline):
    # The libraries, in the order of their ports: those that had a source to
    # gather, which leaves out the build's own tools and CMake helpers.
    shipped = [port for port in ports if any(owner == port.name for owner, _ in sources)]
    lines = [
        f"# The source of CutReel {version} for Windows",
        "",
        f"The CutReel {version} Windows installer is conveyed under the GNU General",
        "Public License, version 3 or later; `THIRD-PARTY.md` in CutReel's source says",
        "why, and what each component's own licence is. This archive, together with",
        "CutReel's own source, is the complete corresponding source of the program",
        "the installer carries. CutReel's own source is the \"Source code\" archive on",
        f"the same release page, or the tag `v{version}` of",
        "<https://github.com/skynab/CutReel>.",
        "",
        "Not included: the Microsoft Visual C++ runtime and the Direct3D shader",
        "compiler (`d3dcompiler_47.dll`), which are parts of the compiler and the",
        "operating system, and system libraries in the GPL's sense.",
        "",
        f"The Linux package carries the same Qt, {qt_version}, whose source is here too.",
        "Its FFmpeg and SDL2, and the libraries those link, are Ubuntu's, and their",
        "source is Ubuntu's source packages; they are not in this archive.",
        "",
        "## What is here",
        "",
        "- `sources/`: each library's source, as its own project releases it. These",
        "  are the archives the vcpkg ports download, each checked against the",
        "  SHA-512 its port pins.",
        "- `ports/`: the vcpkg ports that built them. Each is the portfile that",
        "  configured and built the library, the patches it applied to the source,",
        "  and the scripts it ran, at the version built. Each file was checked",
        "  against the hash vcpkg recorded for it at build time.",
        f"- `qt/`: the source of Qt {qt_version}, from which Qt's official binaries,",
        "  the ones the installer carries, were built. Checked against the SHA-256",
        "  Qt publishes.",
        "- `sbom/`: vcpkg's record of each port, in SPDX: where its source came",
        "  from, with its hash, and every file it was built from and installed.",
        "- `vcpkg.json`: the manifest the build used. It names the features asked of",
        "  each port, such as FFmpeg's `gpl`, `x264` and `x265`, and in",
        f"  `builtin-baseline` the vcpkg commit every port's version comes from",
        f"  (`{baseline}`).",
        "- `SHA256SUMS`: the SHA-256 of every file in this archive.",
        "",
        "| Library | Version | Source |",
        "|---|---|---|",
    ]
    for port in shipped:
        files = ", ".join(f"`sources/{path.name}`" for (owner, path) in sources if owner == port.name)
        shown = port.version + (f" (port version {port.port_version})" if port.port_version else "")
        lines.append(f"| {port.name} | {shown} | {files} |")
    for name in qt_names:
        lines.append(f"| {name.split('-everywhere-src-')[0]} | {qt_version} | `qt/{name}` |")
    lines += [
        "",
        "## Building it again",
        "",
        "1. Clone vcpkg (<https://github.com/microsoft/vcpkg>) and check out",
        f"   `{baseline}`. Its `ports/` directory then holds the",
        "   ports in `ports/` here. To build without the network, copy `sources/`",
        "   into vcpkg's `downloads/` directory.",
        f"2. Install Qt {qt_version} for MSVC 2022, 64-bit, or build it from `qt/`.",
        f"3. In CutReel's source at `v{version}`, with `VCPKG_INSTALLATION_ROOT` set to",
        "   that vcpkg and Qt on `CMAKE_PREFIX_PATH`, run",
        "   `cmake --preset windows-release` and then",
        "   `cmake --build --preset windows-release`. vcpkg builds each port from",
        "   `vcpkg.json` as the release did. `README.md` in CutReel's source has",
        "   the details.",
        "",
    ]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--vcpkg-root", type=Path,
                        default=os.environ.get("VCPKG_INSTALLATION_ROOT") or os.environ.get("VCPKG_ROOT"))
    parser.add_argument("--installed", type=Path, default=REPO / "vcpkg_installed" / "x64-windows",
                        help="the triplet's directory in the build's vcpkg install root")
    parser.add_argument("--downloads", type=Path, default=os.environ.get("VCPKG_DOWNLOADS"),
                        help="vcpkg's downloads directory (default: <vcpkg root>/downloads)")
    parser.add_argument("--qt-version", required=True)
    parser.add_argument("--qt-cache", type=Path,
                        help="a directory that may already hold the Qt source archives")
    parser.add_argument("--out", type=Path, required=True, help="the directory to write into")
    args = parser.parse_args()
    if not args.vcpkg_root:
        fail("give --vcpkg-root, or set VCPKG_INSTALLATION_ROOT")
    downloads = args.downloads or args.vcpkg_root / "downloads"

    version = project_version()
    manifest = (REPO / "vcpkg.json").read_bytes()
    baseline = json.loads(manifest)["builtin-baseline"]
    host = {dep["name"] for dep in json.loads(manifest)["dependencies"]
            if isinstance(dep, dict) and dep.get("host")}

    ports = sorted((Port(path) for path in args.installed.glob("share/*/vcpkg.spdx.json")),
                   key=lambda port: port.name)
    if not ports:
        fail(f"no vcpkg.spdx.json under {args.installed / 'share'}: is that a vcpkg install?")

    top = f"CutReel-{version}-third-party-source"
    entries = []  # (path inside the archive, bytes or a file path)

    sources = []
    seen_sources = set()
    for port in ports:
        files = port_tree(args.vcpkg_root, baseline, port)
        check_port_files(port, files)
        for name, data in sorted(files.items()):
            entries.append((f"ports/{port.name}/{name}", data))
        entries.append((f"sbom/{port.name}.spdx.json", port.sbom_path.read_bytes()))
        print(f"{port.name} {port.version}#{port.port_version}: {len(files)} port files", flush=True)
        if not port.ships_code() or port.name in host:
            continue
        for name, location, sha512 in port.sources:
            path = find_download(downloads, name, location, sha512)
            sources.append((port.name, path))
            if sha512 not in seen_sources:
                seen_sources.add(sha512)
                entries.append((f"sources/{path.name}", path))
            print(f"  source {path.name}", flush=True)
    if not sources:
        fail("no port that ships code had a source archive: nothing to offer")

    qt_names = []
    for module in QT_MODULES:
        name, data = qt_source(module, args.qt_version, args.qt_cache)
        qt_names.append(name)
        entries.append((f"qt/{name}", data))
        print(f"{name}: {len(data) / 1e6:.1f} MB, SHA-256 matches Qt's", flush=True)

    entries.append(("vcpkg.json", manifest))
    entries.append(("README.md", readme(version, args.qt_version, ports, sources, qt_names,
                                        baseline).encode("utf-8")))

    sums = []
    for path, content in entries:
        sha = digest(content, "sha256") if isinstance(content, bytes) else file_digest(content, "sha256")
        sums.append(f"{sha}  {path}")
    entries.append(("SHA256SUMS", ("\n".join(sums) + "\n").encode("ascii")))

    args.out.mkdir(parents=True, exist_ok=True)
    target = args.out / f"{top}.tar"
    # Not compressed: nearly all of it is compressed archives already.
    stamp = int(os.environ.get("SOURCE_DATE_EPOCH") or time.time())
    with tarfile.open(target, "w", format=tarfile.PAX_FORMAT) as tar:
        for path, content in entries:
            info = tarfile.TarInfo(f"{top}/{path}")
            info.mode = 0o644
            info.mtime = stamp
            if isinstance(content, bytes):
                info.size = len(content)
                tar.addfile(info, io.BytesIO(content))
            else:
                info.size = content.stat().st_size
                with open(content, "rb") as stream:
                    tar.addfile(info, stream)
    print(f"wrote {target} ({target.stat().st_size / 1e6:.1f} MB, {len(entries)} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
