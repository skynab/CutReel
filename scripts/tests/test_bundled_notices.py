"""Tests for scripts/bundled_notices.py, with the package managers' answers faked.

    python3 -m unittest discover -s scripts/tests

The real thing runs only where a .deb or a .dmg is built. These check what it
makes of what dpkg and Homebrew say, which is where it can be wrong.
"""

import importlib.util
import os
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parent.parent / "bundled_notices.py"
spec = importlib.util.spec_from_file_location("bundled_notices", SCRIPT)
bundled = importlib.util.module_from_spec(spec)
sys.dont_write_bytecode = True
spec.loader.exec_module(bundled)

DEP5 = """Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: libvpx
Source: https://chromium.googlesource.com/webm/libvpx

Files: *
Copyright: 2010, The WebM Project authors
License: BSD-3-clause

Files: third_party/x86inc/*
Copyright: 2005-2012 x264 project
License: ISC

Files: debian/*
Copyright: 2010 Debian
License: BSD-3-clause

License: BSD-3-clause
 Redistribution and use in source and binary forms ...

License: ISC
 Permission to use, copy, modify ...
"""


def write(path, text=""):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")
    return path


class Dpkg:
    """dpkg-query, as Ubuntu 24.04 answers it for a few libraries."""

    owners = {
        "libvpx.so.9": "libvpx9:amd64: /usr/lib/x86_64-linux-gnu/libvpx.so.9",
        "libavcodec.so.60": "libavcodec60:amd64: /usr/lib/x86_64-linux-gnu/libavcodec.so.60",
        "libvpx.so.9.0.0": "libvpx9:amd64: /usr/lib/x86_64-linux-gnu/libvpx.so.9.0.0",
        # An ICU a package does own is that package's, whatever its version.
        "libicuio.so.74": "libicu74:amd64: /usr/lib/x86_64-linux-gnu/libicuio.so.74",
    }
    fields = {
        "libvpx9": "1.14.0-1ubuntu2.2\tlibvpx\t1.14.0-1ubuntu2.2\thttps://www.webmproject.org/",
        "libavcodec60": "7:6.1.1-3ubuntu5\tffmpeg\t7:6.1.1-3ubuntu5\thttps://ffmpeg.org/",
        "libicu74": "74.2-1ubuntu3.1\ticu\t74.2-1ubuntu3.1\thttps://icu.unicode.org/",
    }

    def __init__(self):
        self.searches = 0

    def __call__(self, *command):
        if command[:2] == ("dpkg-query", "-S"):
            # Every pattern at once, and the lines for those that matched.
            self.searches += 1
            return "\n".join(self.owners[pattern.removeprefix("*/")]
                             for pattern in command[2:]
                             if pattern.removeprefix("*/") in self.owners)
        if command[:2] == ("dpkg-query", "-W"):
            return self.fields.get(command[-1])
        return None


class LinuxTest(unittest.TestCase):
    def test_dpkg_owners_are_read_from_its_answer(self):
        self.assertEqual(bundled.owning_packages(
            "libvpx9:amd64: /usr/lib/x86_64-linux-gnu/libvpx.so.9", "libvpx.so.9"), ["libvpx9"])
        # A file two packages share, and a line that names another file.
        self.assertEqual(bundled.owning_packages(
            "liba:amd64, libb:amd64: /usr/lib/libz.so.1\n"
            "libc:amd64: /usr/lib/libz.so.1.3", "libz.so.1"), ["liba", "libb"])
        self.assertEqual(bundled.owning_packages(
            "diversion by foo from: /usr/lib/libz.so.1", "libz.so.1"), [])
        self.assertEqual(bundled.owning_packages(None, "libz.so.1"), [])

    def test_a_machine_readable_copyright_names_its_licences(self):
        self.assertEqual(bundled.dep5_licences(DEP5), ["BSD-3-clause", "ISC"])
        # Free form says its terms in prose, and names none.
        self.assertEqual(bundled.dep5_licences("This is libfoo, Copyright 1999.\n\nGPL."), [])

    def test_the_source_package_is_where_the_distribution_keeps_it(self):
        self.assertEqual(bundled.source_link({"ID": "ubuntu"}, "libvpx", "1.14.0-1ubuntu2.2"),
                         "https://launchpad.net/ubuntu/+source/libvpx/1.14.0-1ubuntu2.2")
        self.assertEqual(bundled.source_link({"ID": "debian"}, "libvpx", "1.12.0-1"),
                         "https://sources.debian.org/src/libvpx/1.12.0-1/")
        self.assertEqual(bundled.source_link({"ID": "fedora"}, "libvpx", "1"), "")

    def test_each_package_is_listed_once_with_its_files_and_copyright(self):
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch)
            libdir = root / "lib" / "cutreel"
            for name in ("libvpx.so.9", "libvpx.so.9.0.0", "libavcodec.so.60",
                         "libQt6Core.so.6", "libicudata.so.73", "libicuuc.so.73.2",
                         "libicuio.so.74", "libicuuc.so.76", "libmystery.so.1", "qt.conf"):
                write(libdir / name)
            (libdir / "plugins").mkdir()
            docs = root / "doc"
            write(docs / "libvpx9" / "copyright", DEP5)
            write(docs / "libavcodec60" / "copyright", "FFmpeg is LGPL-2.1-or-later.\n")
            texts = root / "out" / "licenses" / "bundled"
            texts.mkdir(parents=True)

            dpkg = Dpkg()
            rows, unidentified, with_qt = bundled.linux_rows(
                libdir, texts, query=dpkg, os_release={"ID": "ubuntu"}, doc_root=docs)
            self.assertEqual(dpkg.searches, 1)

            self.assertEqual([row["name"] for row in rows], ["libavcodec60", "libicu74", "libvpx9"])
            vpx = rows[2]
            self.assertEqual(vpx["version"], "1.14.0-1ubuntu2.2")
            self.assertEqual(vpx["licence"], "BSD-3-clause, ISC")
            self.assertEqual(vpx["text"], "licenses/bundled/libvpx9.txt")
            self.assertEqual(vpx["what"], "Provides libvpx.so.9, libvpx.so.9.0.0")
            self.assertEqual(vpx["source"], "libvpx 1.14.0-1ubuntu2.2")
            self.assertIn("launchpad.net/ubuntu/+source/libvpx/", vpx["source_url"])
            self.assertEqual((texts / "libvpx9.txt").read_text(encoding="utf-8"), DEP5)
            # A free-form copyright is carried, though no licence can be named.
            self.assertEqual(rows[0]["licence"], "See its copyright file")
            self.assertEqual(rows[0]["source"], "ffmpeg 7:6.1.1-3ubuntu5")
            # Qt is THIRD-PARTY.md's, and so is the ICU 73 its Linux binaries
            # carry. Another ICU nobody owns came from a Qt the notice has not
            # caught up with, and is said to be unknown, like any other file.
            self.assertEqual(with_qt, ["libicudata.so.73", "libicuuc.so.73.2"])
            self.assertEqual(unidentified, ["libicuuc.so.76", "libmystery.so.1"])
            self.assertEqual(rows[1]["what"], "Provides libicuio.so.74")


class MacTest(unittest.TestCase):
    def homebrew(self, root):
        prefix = root / "homebrew"
        keg = prefix / "Cellar" / "libvpx" / "1.15.2"
        write(keg / "lib" / "libvpx.11.dylib")
        write(keg / "LICENSE", "Copyright (c) 2010, The WebM Project authors.\nBSD terms.\n")
        write(keg / "PATENTS", "Additional IP rights grant.\n")
        write(keg / "README.md", "not a licence")
        brotli = prefix / "Cellar" / "brotli" / "1.1.0"
        write(brotli / "lib" / "libbrotlicommon.1.dylib")
        write(brotli / "share" / "doc" / "brotli" / "LICENSE", "MIT terms.\n")
        # An older version left in the Cellar, which is not the one to use.
        write(prefix / "Cellar" / "x265" / "3.5" / "lib" / "libx265.199.dylib")
        write(prefix / "Cellar" / "x265" / "4.1" / "lib" / "libx265.215.dylib")
        return prefix

    formulae = {
        "libvpx": {"license": "BSD-3-Clause", "homepage": "https://www.webmproject.org/code/",
                   "urls": {"stable": {"url": "https://github.com/webmproject/libvpx/archive/refs/tags/v1.15.2.tar.gz"}}},
        "brotli": {"license": "MIT", "homepage": "https://github.com/google/brotli"},
        "x265": {"license": "GPL-2.0-only", "homepage": "https://bitbucket.org/multicoreware/x265_git"},
    }

    def test_each_library_is_traced_to_its_formula_and_licence_files(self):
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch)
            prefix = self.homebrew(root)
            frameworks = root / "cutreel.app" / "Contents" / "Frameworks"
            for name in ("libvpx.11.dylib", "libbrotlicommon.1.dylib", "libx265.215.dylib",
                         "libmystery.1.dylib"):
                write(frameworks / name)
            (frameworks / "QtCore.framework").mkdir()
            texts = root / "out"
            texts.mkdir()

            rows, unidentified = bundled.macos_rows(frameworks, texts, prefix, self.formulae)

            names = {row["name"]: row for row in rows}
            self.assertEqual(sorted(names), ["brotli", "libvpx", "x265"])
            vpx = names["libvpx"]
            self.assertEqual(vpx["version"], "1.15.2")
            self.assertEqual(vpx["licence"], "BSD-3-Clause")
            self.assertEqual(vpx["source"], "v1.15.2.tar.gz")
            carried = (texts / "libvpx.txt").read_text(encoding="utf-8")
            self.assertIn("===== LICENSE =====", carried)
            self.assertIn("The WebM Project", carried)
            self.assertNotIn("not a licence", carried)
            self.assertIn("MIT terms.", (texts / "brotli.txt").read_text(encoding="utf-8"))
            # The x265 found is the one whose library was bundled.
            self.assertEqual(names["x265"]["version"], "4.1")
            # No licence file in the keg: the formula's declaration is said instead.
            self.assertIn("declares its licence as GPL-2.0-only",
                          (texts / "x265.txt").read_text(encoding="utf-8"))
            # No stable URL: the formula itself is the source's recipe.
            self.assertIn("homebrew-core/blob/HEAD/Formula/b/brotli.rb", names["brotli"]["source_url"])
            self.assertEqual(unidentified, ["libmystery.1.dylib"])

    @unittest.skipUnless(hasattr(os, "symlink") and os.name != "nt",
                         "Homebrew's opt links need symlinks")
    def test_opt_names_the_current_version(self):
        with tempfile.TemporaryDirectory() as scratch:
            root = Path(scratch)
            prefix = self.homebrew(root)
            write(prefix / "Cellar" / "x265" / "3.5" / "lib" / "libx265.215.dylib")
            (prefix / "opt").mkdir()
            # opt says 3.5, though 4.1 is newer and has the file too.
            os.symlink(prefix / "Cellar" / "x265" / "3.5", prefix / "opt" / "x265")
            self.assertEqual(bundled.find_keg("libx265.215.dylib", prefix)[:2], ("x265", "3.5"))


class NoticeTest(unittest.TestCase):
    def test_the_notice_is_a_table_the_licences_window_can_read(self):
        text = bundled.notice("Bundled from Ubuntu 24.04", "Ubuntu 24.04", [{
            "name": "libvpx9", "url": "https://www.webmproject.org/", "version": "1.14.0",
            "licence": "BSD-3-clause, ISC", "text": "licenses/bundled/libvpx9.txt",
            "source": "libvpx 1.14.0", "source_url": "https://launchpad.net/x",
            "what": "Provides a | b",
        }], ["libicudata.so.73"])
        lines = text.splitlines()
        self.assertIn("## Bundled from Ubuntu 24.04", lines)
        header = lines.index("| Component | Version | Licence | Full text | Source | What it does here |")
        self.assertEqual(lines[header + 2],
                         "| [libvpx9](https://www.webmproject.org/) | 1.14.0 | BSD-3-clause, ISC | "
                         "`licenses/bundled/libvpx9.txt` | [libvpx 1.14.0](https://launchpad.net/x) | "
                         "Provides a / b |")
        self.assertIn("| libicudata.so.73 | | Not identified |", lines[header + 3])


if __name__ == "__main__":
    unittest.main()
