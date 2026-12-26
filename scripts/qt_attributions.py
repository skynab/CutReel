#!/usr/bin/env python3
"""Write the "Inside Qt" section of THIRD-PARTY.md from Qt's own SBOM.

Qt 6.8 and later install a software bill of materials beside the libraries
(<Qt prefix>/sbom/*.spdx.json). It names every piece of other people's code
compiled into each Qt module and plugin -- PCRE2 in Core, FreeType and HarfBuzz
in Gui, libjpeg-turbo in the JPEG plugin -- with its version, its licence and
its copyright lines. Those licences mostly ask that the notice travels with the
binary, and CutReel ships those binaries, so the notice has to say them.

Read from the SBOM rather than written by hand, so a Qt upgrade is a re-run of
this script rather than a re-reading of Qt's source tree:

    python scripts/qt_attributions.py <Qt prefix> THIRD-PARTY.md

The section between the qt-attributions markers is replaced; nothing else in
the file is touched. A licence the section names whose standard text is not in
licenses/spdx is listed, with where to get it, and the script fails. Run it
with the Qt the release is built with: the plugins differ by platform, and only
the ones present in that SBOM are listed.
"""

import json
import re
import sys
from pathlib import Path

# What CutReel's packages carry from Qt: the modules it links and the plugins
# the deployment copies (windeployqt, macdeployqt, or the plugin list in
# app/CMakeLists.txt on Linux). Names as the SBOM spells its packages; a name
# absent from the SBOM being read -- another platform's plugin -- is skipped.
SHIPPED = [
    "Core", "Gui", "Widgets", "Network", "Svg",
    "QWindowsIntegrationPlugin", "QModernWindowsStylePlugin", "QTuioTouchPlugin",
    "QNLMNIPlugin", "QSchannelBackendPlugin", "QTlsBackendCertOnlyPlugin",
    "QTlsBackendOpenSSLPlugin",
    "QCocoaIntegrationPlugin", "QMacStylePlugin", "QDarwinCameraPermissionPlugin",
    "QXcbIntegrationPlugin", "QXcbGlxIntegrationPlugin", "QXcbEglIntegrationPlugin",
    "QWaylandIntegrationPlugin",
    "QJpegPlugin", "QGifPlugin", "QICOPlugin", "QSvgPlugin", "QSvgIconPlugin",
]

# The texts of the licences Qt names with a LicenseRef-, which have no SPDX
# page: PCRE2's exception, the ICC profile's terms, Wintab's. Filled by read().
EXTRACTED = {}

BEGIN = "<!-- qt-attributions:begin -->"
END = "<!-- qt-attributions:end -->"


def comment_field(package, field):
    match = re.search(rf"^\s*{field}:\s*(.+)$", package.get("comment", ""), re.MULTILINE)
    return match.group(1).strip() if match else None


def is_third_party(name):
    # Bundled<X> is the library itself; <Module>_Attribution_<x> is code taken
    # into a module's own sources. <X>Private targets repeat a Bundled one.
    return "_Attribution_" in name or name.startswith("Bundled")


def is_build_only(name):
    # Qt's build system as packages: the CMake platform scripts, the global
    # configuration. What they are attributed for -- KDE's extra-cmake-modules
    # among them -- is build tooling, not code in any library.
    return name.startswith(("Platform", "GlobalConfig", "Wrap"))


def read(prefix):
    packages = {}
    edges = {}
    for path in sorted((prefix / "sbom").glob("*.spdx.json")):
        document = json.loads(path.read_text(encoding="utf-8"))
        for extracted in document.get("hasExtractedLicensingInfos", []):
            EXTRACTED[extracted["licenseId"]] = extracted.get("extractedText", "")
        for package in document.get("packages", []):
            packages[package["SPDXID"]] = package
        for relation in document.get("relationships", []):
            if relation["relationshipType"] != "DEPENDS_ON":
                continue
            # A reference into another document is "DocumentRef-x:SPDXRef-y";
            # SPDX ids are unique across Qt's documents, so the tail is enough.
            source = relation["spdxElementId"].split(":")[-1]
            target = relation["relatedSpdxElement"].split(":")[-1]
            edges.setdefault(source, []).append(target)
    return packages, edges


def attributions(prefix):
    packages, edges = read(prefix)
    by_name = {}
    for spdx_id, package in packages.items():
        by_name.setdefault(package["name"], []).append(spdx_id)

    # Everything the shipped modules and plugins depend on, and which of them
    # holds it. The walk stops at another shipped module, so PCRE2 is Core's
    # and not also every plugin's that links Core.
    shipped_ids = {spdx_id for root in SHIPPED for spdx_id in by_name.get(root, [])}
    found = {}
    for root in SHIPPED:
        stack = list(by_name.get(root, []))
        seen = set()
        while stack:
            current = stack.pop()
            if current in seen:
                continue
            seen.add(current)
            package = packages.get(current)
            if package is None or is_build_only(package["name"]):
                continue
            if is_third_party(package["name"]):
                found.setdefault(current, set()).add(root)
            for target in edges.get(current, []):
                if target not in shipped_ids:
                    stack.append(target)

    # One entry per component: zlib is attributed in Core, Gui and Network and
    # inside FreeType, and is one notice.
    merged = {}
    for spdx_id, roots in found.items():
        package = packages[spdx_id]
        name = comment_field(package, "Name") or package["name"]
        version = package.get("versionInfo", "")
        licence = package.get("licenseConcluded") or package.get("licenseDeclared") or ""
        key = (name, version, licence)
        entry = merged.setdefault(key, {"in": set(), "copyright": set()})
        entry["in"].update(roots)
        text = package.get("copyrightText", "")
        if text and text not in ("NOASSERTION", "NONE"):
            entry["copyright"].add(text.strip())
    return merged


def section(prefix, merged):
    version = next((re.sub(r"^qtbase-(.+)\.spdx\.json$", r"\1", p.name)
                    for p in (prefix / "sbom").glob("qtbase-*.spdx.json")), "")
    lines = [
        BEGIN,
        "",
        f"Written by `scripts/qt_attributions.py` from the SBOM of Qt {version}. Do not",
        "edit by hand; re-run the script when Qt changes.",
        "",
        "| Component | Version | Licence | In |",
        "|---|---|---|---|",
    ]
    order = sorted(merged.items(), key=lambda item: item[0][0].lower())
    for (name, version_text, licence), entry in order:
        shown = version_text if version_text and version_text != "unknown" else ""
        if re.fullmatch(r"[0-9a-f]{20,}", shown):
            shown = shown[:12]
        where = ", ".join(sorted(entry["in"]))
        lines.append(f"| {name} | {shown} | {licence} | {where} |")
    lines += ["", "#### Copyright notices", ""]
    for (name, _, _), entry in order:
        if not entry["copyright"]:
            continue
        lines.append(f"- **{name}**")
        for text in sorted(entry["copyright"]):
            for line in text.splitlines():
                line = line.strip()
                if line:
                    lines.append(f"  {line}  ")
    used = sorted({ref for (_, _, licence) in merged
                   for ref in re.findall(r"LicenseRef-[A-Za-z0-9.-]+", licence)
                   if ref in EXTRACTED and ref != "LicenseRef-Qt-Commercial"})
    if used:
        lines += ["", "#### Licences without an SPDX identifier", "",
                  "Their texts, as Qt's SBOM gives them."]
        for ref in used:
            lines += ["", f"`{ref}`:", "", "```"]
            lines += [line.rstrip() for line in EXTRACTED[ref].strip().splitlines()]
            lines += ["```"]
    lines += ["", END]
    return "\n".join(lines)


# Where licenses/spdx's texts come from; see licenses/README.md. Keep the tag
# in step with the one that README names.
SPDX_TEXTS = "https://raw.githubusercontent.com/spdx/license-list-data/v3.29.0/text/"

# The licences whose texts licenses/ had before spdx/, under their own names;
# ui-core's standardTextFile() knows them the same way.
ELSEWHERE = {"Apache-2.0": "../LICENSE"}
for family in ("GPL-2.0", "GPL-3.0", "LGPL-3.0"):
    for form in ("", "-only", "-or-later", "+"):
        ELSEWHERE[family + form] = f"{family}.txt"


def missing_texts(licenses, merged):
    """The SPDX identifiers the section names whose standard text is not in licenses/."""
    named = set()
    for (_, _, licence) in merged:
        for word in re.split(r"[\s()]+", licence):
            if word and word not in ("AND", "OR", "WITH") and not word.startswith("LicenseRef-"):
                named.add(word)
    return sorted(spdx_id for spdx_id in named
                  if not (licenses / ELSEWHERE.get(spdx_id, f"spdx/{spdx_id}.txt")).is_file())


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    prefix = Path(sys.argv[1])
    target = Path(sys.argv[2])
    merged = attributions(prefix)
    if not merged:
        print(f"no third-party components found under {prefix / 'sbom'}", file=sys.stderr)
        return 1
    raw = target.read_bytes()
    newline = "\r\n" if b"\r\n" in raw else "\n"
    text = raw.decode("utf-8").replace("\r\n", "\n")
    if BEGIN not in text or END not in text:
        print(f"{target} has no {BEGIN} ... {END} markers to replace between", file=sys.stderr)
        return 1
    before, rest = text.split(BEGIN, 1)
    _, after = rest.split(END, 1)
    text = before + section(prefix, merged) + after
    target.write_bytes(text.replace("\n", newline).encode("utf-8"))
    print(f"{len(merged)} components written into {target}")
    missing = missing_texts(target.parent / "licenses", merged)
    if missing:
        print("These licences have no standard text in licenses/spdx yet. Add each,",
              file=sys.stderr)
        print(f"verbatim, from {SPDX_TEXTS}<identifier>.txt", file=sys.stderr)
        for spdx_id in missing:
            print(f"    {spdx_id}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
