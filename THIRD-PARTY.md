# Third-party software in CutReel

CutReel is built from other people's work as well as its own. This file says
whose, under what terms, and where to get it. It is the attribution notice that
ships with every binary, and it is also the honest answer to "what am I actually
installing?"

## The licence position, in short

**CutReel's own source code is Apache-2.0.** That is the licence on this
repository, it is the licence contributions are accepted under, and it does not
change.

**The binaries — the `.dmg`, the `.deb`, the installer `.exe` — are distributed
under GPL-3.0-or-later.** They have to be. They link x264, x265 and a
GPL-enabled build of FFmpeg, whose authors allow that only if the combined work
is offered under the GPL, and GPL-3.0 is the version that every component here
can agree on:

- Apache-2.0 is incompatible with GPL-2.0 but compatible with GPL-3.0.
- Qt 6 is LGPL-3.0, which cannot be combined into a GPL-2.0-only work.
- x264, x265 and FFmpeg are all *GPL-2.0-or-later*, and the "or later" is what
  lets the combined work be GPL-3.0.

So the source stays permissive and the binary is copyleft. This is a normal
arrangement, not a contradiction: the Apache-2.0 grant on our code is what makes
the GPL-3.0 binary possible, and anyone who wants CutReel's code under Apache-2.0
terms can take it from the repository without touching the GPL components at all.

## Getting the source

GPL-3.0 §6(d) requires that anyone given a binary can get the complete
corresponding source for it. Every release satisfies this from the same page it
is downloaded from:

- **CutReel itself** — <https://github.com/skynab/CutReel>, at the tag the
  release was built from. The release's "Source code" archives are that tag.
- **What the Windows installer is built from** —
  `CutReel-<version>-third-party-source.tar`, attached to each release from
  0.8.0 on, beside the installer. It holds the source of FFmpeg, x264, x265,
  SDL2, zlib and nlohmann/json at the versions built; the vcpkg ports that
  built them, with every patch they apply; and the source of Qt (qtbase, qtsvg
  and qttranslations). `scripts/release_sources.py` gathers it, and checks
  each file against vcpkg's record of the build and Qt's published hashes.
- **Linux and macOS** — the Linux package's Qt is the same as Windows', and its
  source is in that archive. The FFmpeg and SDL2 the `.deb` and `.dmg` carry
  are Ubuntu's and Homebrew's builds, with the libraries they link, and their
  source is those projects' own; it is not yet gathered with the release.

## What ships inside the binaries

Versions are those resolved for the Windows build, which pins its dependencies
through vcpkg. macOS and Linux take FFmpeg, SDL2 and Qt from Homebrew and the
distribution respectively, so their versions are whatever those ship.

| Component | Version | Licence | Full text | What it does here |
|---|---|---|---|---|
| [FFmpeg](https://ffmpeg.org) (GPL build) | 9.0.1 | GPL-2.0-or-later | `FFmpeg.md`, `GPL-2.0.txt` | Decoding, encoding, muxing, resampling, scaling |
| [x264](https://www.videolan.org/developers/x264.html) | 0.165.3222 | GPL-2.0-or-later | `GPL-2.0.txt` | H.264 encoding, and every proxy |
| [x265](https://www.x265.org) | 4.3 | GPL-2.0-or-later | `GPL-2.0.txt` | HEVC encoding |
| [Qt](https://www.qt.io) (Core, Gui, Widgets, Network, Svg) | 6.9.3 | LGPL-3.0-only | `LGPL-3.0.txt`, `GPL-3.0.txt` | The window, QRhi under the GPU compositor, and the scripting socket. The code Qt carries inside itself is listed under "Inside Qt" below |
| [SDL2](https://www.libsdl.org) | 2.32.10 | Zlib | `SDL2.txt` | The audio output device |
| [nlohmann/json](https://github.com/nlohmann/json) | 3.12.0 | MIT | `nlohmann-json.txt` | Reading and writing `.cutreel` project files |
| [zlib](https://zlib.net) | 1.3.2 | Zlib | `zlib.txt` | What PNG is made of, inside FFmpeg |

### On Windows only

The installer also carries two parts of Microsoft's own toolchain, which every
Windows program built with it either ships or expects. They are system
libraries in the GPL's sense: parts of the compiler and the operating system the
program runs on, distributed under Microsoft's redistribution terms rather than
under the GPL.

| Component | Version | Licence | Full text | What it does here |
|---|---|---|---|---|
| Microsoft Visual C++ runtime | 14 | Microsoft Visual Studio redistributable terms | | The C and C++ runtime every executable needs |
| Direct3D shader compiler (`d3dcompiler_47.dll`) | 47 | Microsoft Windows SDK redistributable terms | | Compiling the compositor's shaders for Direct3D 11 |

### On Linux and macOS

The `.deb` carries FFmpeg and SDL2 as Ubuntu builds them, and the `.dmg`
carries FFmpeg, SDL2 and Qt as Homebrew builds them. With them comes every
library those builds link: for FFmpeg on Ubuntu 24.04 that is several dozen
codec, network and format libraries, such as dav1d, libvpx, Opus, LAME, Xvid,
SRT and GnuTLS. Each is under its own licence. They cannot be listed here,
because they are whatever the distribution or Homebrew built on the day.

So each package lists them itself. When the `.deb` or `.dmg` is built,
`scripts/bundled_notices.py` asks dpkg or Homebrew which package each bundled
library came from. It copies that package's own licence file in, and writes the
list to `BUNDLED.md`: `share/doc/CutReel/BUNDLED.md` on Linux, and
`cutreel.app/Contents/Resources/BUNDLED.md` on macOS. Help ▸ Third-Party
Licences shows it. For each library it gives the package and version, its
licence, and where its source is: Ubuntu's source package at that version, or
the Homebrew formula's source archive.

One library the `.deb` carries came with Qt rather than from Ubuntu. Qt's own
Linux binaries, which the `.deb` takes its Qt from, keep a copy of ICU in
their `lib/` beside Qt Core, and no Ubuntu package owns that copy, so it is
listed here. On Windows, Qt uses the ICU that is part of Windows itself. On
macOS, Homebrew's Qt links Homebrew's ICU, which `BUNDLED.md` lists with the
rest.

| Component | Version | Licence | Full text | What it does here |
|---|---|---|---|---|
| [ICU](https://icu.unicode.org) | 73.2 | Unicode-DFS-2016 AND ICU AND BSD-3-Clause AND NAIST-2003 | `ICU.txt` | Unicode under Qt Core in the `.deb`: sorting by locale, case mapping and text in other encodings |

### Inside Qt

Qt compiles other people's code into its own libraries and plugins: PCRE2 in
Core, FreeType and HarfBuzz in Gui, libjpeg-turbo in the JPEG plugin, and more.
Qt's own software bill of materials says which, under what licence and whose,
and this list is read from it. "In" is the Qt library or plugin that contains
the code. The licences are named by their SPDX identifiers, and the standard
text of each is in `licenses/spdx/`, as `<identifier>.txt`, except for the two
that are already elsewhere: GPL-2.0-only is `GPL-2.0.txt`, and Apache-2.0 is
CutReel's own `LICENSE`. Where a standard text says `<year>` or `<owner>`, it
means the component's copyright lines, which are listed after the table. A
licence without an SPDX identifier has no standard text and is quoted in full at
the end.

<!-- qt-attributions:begin -->

Written by `scripts/qt_attributions.py` from the SBOM of Qt 6.9.3. Do not
edit by hand; re-run the script when Qt changes.

| Component | Version | Licence | In |
|---|---|---|---|
| Adobe Glyph List For New Fonts | 1.7 | BSD-3-Clause | Gui |
| Anti-aliasing rasterizer from FreeType 2 |  | FTL OR GPL-2.0-only | Gui |
| Apache Tika MimeType Definitions | 5101bc7fb090 | Apache-2.0 | Core |
| BLAKE2 (reference implementation) | ed1974ea8343 | CC0-1.0 OR Apache-2.0 | Core |
| D3D12 Memory Allocator | f128d39b7a95 | MIT | Gui |
| Data Compression Library (zlib) | 1.3.1 | Zlib | Core, Gui, Network |
| Easing Equations by Robert Penner |  | BSD-3-Clause | Core |
| Efficient Binary-Decimal and Decimal-Binary Conversion Routines for IEEE Doubles | 3.3.1 | BSD-3-Clause | Core |
| Freetype 2 | 2.14.1 | FTL OR GPL-2.0-only | Gui |
| Freetype 2 - Bitmap Distribution Format (BDF) support | 2.14.1 | MIT | Gui |
| Freetype 2 - Portable Compiled Format (PCF) support | 2.14.1 | MIT AND MIT-open-group | Gui |
| Freetype 2 - zlib | 2.14.1 | Zlib | Gui |
| HarfBuzz-NG | 11.5.0 | MIT | Gui |
| LibJPEG-turbo | 3.1.2 | IJG AND BSD-3-Clause | QJpegPlugin |
| LibPNG | 1.6.50 | Libpng AND libpng-2.0 | Gui |
| libpsl - C library to handle the Public Suffix List | 664f3dc85259 | BSD-3-Clause | Network |
| MD4 |  | CC0-1.0 | Core |
| MD4C | 0.5.2 | MIT | Gui |
| MD5 |  | CC0-1.0 | Core |
| Mipmap generator for D3D12 | 0aa79bad7899 | MIT | Gui |
| OpenGL ES 2 Headers | Revision 27673 | MIT | Gui |
| OpenGL Headers | Revision 27684 | MIT | Gui |
| PCRE2 | 10.46 | LicenseRef-BSD-3-Clause-with-PCRE2-Binary-Like-Packages-Exception | Core |
| PCRE2 - Stack-less Just-In-Time Compiler | 10.46 | BSD-2-Clause | Core |
| Secure Hash Algorithm SHA-1 |  | LicenseRef-SHA1-Public-Domain | Core |
| Secure Hash Algorithm SHA-3 - brg_endian | 4b9e13ead2c5 | BSD-2-Clause | Core |
| Secure Hash Algorithm SHA-3 - Keccak | 3.2 | CC0-1.0 | Core |
| Secure Hash Algorithms SHA-384 and SHA-512 |  | BSD-3-Clause | Core |
| SipHash Algorithm |  | CC0-1.0 | Core |
| Smooth Scaling Algorithm |  | BSD-2-Clause AND Imlib2 | Gui |
| sRGB color profile icc file |  | LicenseRef-ICC-License | Gui |
| The Public Suffix List | 2025-06-16_09-45-02_UTC | MPL-2.0 | Network |
| TinyCBOR | 0.6.1 | MIT | Core |
| Unicode Character Database (UCD) | 34 | Unicode-3.0 | Core |
| Unicode Common Locale Data Repository (CLDR) | v47 | Unicode-3.0 | Core |
| Vulkan API Registry | 1.3.223 | Apache-2.0 OR MIT | Gui |
| Vulkan Memory Allocator | 3.1.0 | MIT | Gui |
| WebGradients |  | MIT | Gui |
| Wintab API |  | LicenseRef-Lcs-Telegraphics | QWindowsIntegrationPlugin |
| X Server helper |  | X11 AND HPND | Gui |
| XSVG |  | HPND-sell-variant | Svg |

#### Copyright notices

- **Adobe Glyph List For New Fonts**
  Copyright 2002, 2003, 2005, 2006, 2008, 2010, 2015 Adobe Systems  
- **Anti-aliasing rasterizer from FreeType 2**
  Copyright 2000-2016 by David Turner, Robert Wilhelm, and Werner Lemberg.  
- **Apache Tika MimeType Definitions**
  Copyright 2024 The Apache Software Foundation  
- **BLAKE2 (reference implementation)**
  Copyright 2012, Samuel Neves <sneves@dei.uc.pt>  
- **D3D12 Memory Allocator**
  Copyright (c) 2019-2022 Advanced Micro Devices, Inc. All rights reserved.  
- **Data Compression Library (zlib)**
  (C) 1995-2024 Jean-loup Gailly and Mark Adler  
- **Easing Equations by Robert Penner**
  Copyright (c) 2001 Robert Penner  
- **Efficient Binary-Decimal and Decimal-Binary Conversion Routines for IEEE Doubles**
  Copyright 2006-2012, the V8 project authors  
- **Freetype 2**
  Copyright (c) 2007-2014 Adobe Systems Incorporated  
  Copyright (c) 2004-2025 Albert Chin-A-Young  
  Copyright (c) 2018-2025 Armin Hasitzka, David Turner, Robert Wilhelm, and Werner Lemberg  
  Copyright (c) 2000 Computing Research Labs, New Mexico State University  
  Copyright (c) 1996-2025 David Turner, Robert Wilhelm, Dominik Röttsches, and Werner Lemberg  
  Copyright (c) 2004-2025 David Turner, Robert Wilhelm, Werner Lemberg and George Williams  
  Copyright (c) 2022-2025 David Turner, Robert Wilhelm, Werner Lemberg, and Moazin Khatti  
  Copyright (c) 2008-2025 David Turner, Robert Wilhelm, Werner Lemberg, and suzuki toshiya  
  Copyright (c) 2003-2025 David Turner, Robert Wilhelm, and Werner Lemberg  
  Copyright (c) 2005-2025 David Turner  
  Copyright (c) 2007-2025 Derek Clegg and Michael Toftdal  
  Copyright (c) 2007 Dmitry Timoshkov for Codeweavers  
  Copyright (c) 2001-2015 Francesco Zappa Nardelli  
  Copyright (c) 2005, 2007, 2008, 2013 George Williams  
  Copyright (c) 2013-2025 Google, Inc. Google Author(s) Behdad Esfahbod and Stuart Gill  
  Copyright (c) 2013-2022 Google, Inc.  
  Copyright (c) 2003 Huw D M Davies for Codeweavers  
  Copyright (c) 2010-2025 Joel Klinghed  
  Copyright (c) 1996-2025 Just van Rossum, David Turner, Robert Wilhelm, and Werner Lemberg  
  Copyright (c) 2003-2025 Masatake YAMATO and Redhat K.K.  
  Copyright (c) 2004-2025 Masatake YAMATO, Redhat K.K, David Turner, Robert Wilhelm, and Werner Lemberg  
  Copyright (c) 2019-2025 Nikhil Ramakrishnan, David Turner, Robert Wilhelm, and Werner Lemberg  
  Copyright (c) 2009-2025 Oran Agra and Mickey Gabel  
  Copyright (c) 2007-2025 Rahul Bhalerao <rahul.bhalerao@redhat.com>  
  Copyright (c) 2002-2025 Roberto Alameda  
  Copyright (c) 2015-2025 Werner Lemberg  
  Copyright (c) 2004-2025 suzuki toshiya, Masatake YAMATO, Red Hat K.K., David Turner, Robert Wilhelm, and Werner Lemberg  
  Copyright (c) 2019 nyorain  
  Copyright (c) 2022-2025 David Turner, Robert Wilhelm, Werner Lemberg, George Williams, and Dominik Röttsches  
  Copyright (C) 2009, 2023  Red Hat, Inc.  
- **Freetype 2 - Bitmap Distribution Format (BDF) support**
  Copyright (c) 2000 Computing Research Labs, New Mexico State University  
  Copyright (c) 2001-2014 Francesco Zappa Nardelli  
- **Freetype 2 - Portable Compiled Format (PCF) support**
  Copyright (c) 2001, 2012 David Turner, Robert Wilhelm, and Werner Lemberg  
  Copyright (c) 2000-2014 Francesco Zappa Nardelli  
  Copyright (c) 1990, 1994, 1998 The Open Group  
- **Freetype 2 - zlib**
  Copyright (C) 1995-2024 Jean-loup Gailly and Mark Adler  
- **HarfBuzz-NG**
  Copyright © 2010-2022  Google, Inc.  
  Copyright © 2015-2020  Ebrahim Byagowi  
  Copyright © 2019,2020  Facebook, Inc.  
  Copyright © 2012,2015  Mozilla Foundation  
  Copyright © 2011  Codethink Limited  
  Copyright © 2008,2010  Nokia Corporation and/or its subsidiary(-ies)  
  Copyright © 2009  Keith Stribley  
  Copyright © 2011  Martin Hosken and SIL International  
  Copyright © 2007  Chris Wilson  
  Copyright © 2005,2006,2020,2021,2022,2023  Behdad Esfahbod  
  Copyright © 2004,2007,2008,2009,2010,2013,2021,2022,2023  Red Hat, Inc.  
  Copyright © 1998-2005  David Turner and Werner Lemberg  
  Copyright © 2016  Igalia S.L.  
  Copyright © 2022  Matthias Clasen  
  Copyright © 2018,2021  Khaled Hosny  
  Copyright © 2018,2019,2020  Adobe, Inc  
  Copyright © 2013-2015  Alexei Podtelezhnikov  
- **LibJPEG-turbo**
  Copyright (C) 2009-2025 D. R. Commander  
  Copyright (C) 2015, 2020 Google, Inc.  
  Copyright (C) 2019-2020 Arm Limited  
  Copyright (C) 2015-2016, 2018 Matthieu Darbois  
  Copyright (C) 2011-2016 Siarhei Siamashka  
  Copyright (C) 2015 Intel Corporation  
  Copyright (C) 2013-2014 Linaro Limited  
  Copyright (C) 2013-2014 MIPS Technologies, Inc.  
  Copyright (C) 2009, 2012 Pierre Ossman for Cendio AB  
  Copyright (C) 2009-2011 Nokia Corporation and/or its subsidiary(-ies)  
  Copyright (C) 1999-2006 MIYASAKA Masaru  
  Copyright (C) 1999 Ken Murchison  
  Copyright (C) 1991-2020 Thomas G. Lane, Guido Vollbeding  
- **LibPNG**
  Copyright (c) 1995-2025 The PNG Reference Library Authors  
  Copyright (c) 2000-2025 Cosmin Truta  
  Copyright (c) 1998-2018 Glenn Randers-Pehrson  
  Copyright (c) 1996-1997 Andreas Dilger  
  Copyright (c) 1995-1996 Guy Eric Schalnat, Group 42, Inc.  
  Copyright (c) 2000-2017 Simon-Pierre Cadieux  
  Copyright (c) 2000-2017 Eric S. Raymond  
  Copyright (c) 2000-2017 Mans Rullgard  
  Copyright (c) 2000-2017 Gilles Vollant  
  Copyright (c) 2000-2017 James Yu  
  Copyright (c) 2000-2017 Mandar Sahastrabuddhe  
  Copyright (c) 1998-2000 Tom Lane  
  Copyright (c) 1998-2000 Willem van Schaik  
  Copyright (c) 1996-1997 John Bowler  
  Copyright (c) 1996-1997 Kevin Bracey  
  Copyright (c) 1996-1997 Sam Bushell  
  Copyright (c) 1996-1997 Magnus Holmgren  
  Copyright (c) 1996-1997 Greg Roelofs  
  Copyright (c) 1996-1997 Tom Tanner  
  Copyright (c) 1995-1996 Dave Martindale  
  Copyright (c) 1995-1996 Paul Schmidt  
  Copyright (c) 1995-1996 Tim Wegner  
- **libpsl - C library to handle the Public Suffix List**
  Copyright 2014-2016 The Chromium Authors. All rights reserved.  
- **MD4**
  Written by Alexander Peslyak - better known as Solar Designer <solar@openwall.com> - in 2001, and placed in the public domain. There's absolutely no warranty.  
- **MD4C**
  Copyright © 2016-2024 Martin Mitáš  
- **MD5**
  Written by Colin Plumb in 1993, no copyright is claimed. Ian Jackson <ian@chiark.greenend.org.uk>.  
- **Mipmap generator for D3D12**
  Copyright (c) 2015 Microsoft  
- **OpenGL ES 2 Headers**
  Copyright (c) 2013-2014 The Khronos Group Inc.  
- **OpenGL Headers**
  Copyright (c) 2013-2014 The Khronos Group Inc.  
- **PCRE2**
  Copyright (c) 1997-2024 University of Cambridge  
  Copyright (c) 2010-2024 Zoltan Herczeg  
- **PCRE2 - Stack-less Just-In-Time Compiler**
  Copyright (c) 2009-2024 Zoltan Herczeg  
- **Secure Hash Algorithm SHA-1**
  Copyright (C) Dominik Reichl <dominik.reichl@t-online.de>  
  Copyright (C) 2016 The Qt Company Ltd  
- **Secure Hash Algorithm SHA-3 - brg_endian**
  Copyright (c) 1998-2013, Brian Gladman, Worcester, UK. All rights reserved.  
- **Secure Hash Algorithm SHA-3 - Keccak**
  Guido Bertoni, Joan Daemen, Michaël Peeters and Gilles Van Assche.  
  To the extent possible under law, the implementers have waived all copyright  
  and related or neighboring rights to the source code in this file.  
- **Secure Hash Algorithms SHA-384 and SHA-512**
  Copyright (c) 2011 IETF Trust and the persons identified as authors of the code.  
- **SipHash Algorithm**
  Copyright (C) 2012-2014 Jean-Philippe Aumasson  
  Copyright (C) 2012-2014 Daniel J. Bernstein <djb@cr.yp.to>  
  Copyright (C) 2016 Intel Corporation  
- **Smooth Scaling Algorithm**
  Copyright (C) 2004, 2005 Daniel M. Duley.  
  (C) Carsten Haitzler and various contributors.  
  (C) Willem Monsuwe <willem@stack.nl>  
- **sRGB color profile icc file**
  Copyright International Color Consortium, 2015  
- **The Public Suffix List**
  The list was originally provided by Jo Hermans <jo.hermans@gmail.com>.  
  It is now maintained on github (https://github.com/publicsuffix/list).  
- **TinyCBOR**
  Copyright (C) 2015-2021 Intel Corporation  
- **Unicode Character Database (UCD)**
  Copyright (C) 1991-2022 Unicode, Inc.  
- **Unicode Common Locale Data Repository (CLDR)**
  Copyright (C) 2004-2025 Unicode, Inc.  
- **Vulkan API Registry**
  Copyright (c) 2015-2022 The Khronos Group Inc.  
- **Vulkan Memory Allocator**
  Copyright (c) 2017-2024 Advanced Micro Devices, Inc. All rights reserved.  
- **WebGradients**
  Copyright (c) 2017 itmeo  
- **Wintab API**
  Copyright 1991-1998 by LCS/Telegraphics.  
- **X Server helper**
  Copyright (c) 1987, 1988 X Consortium  
  Copyright 1987, 1988 by Digital Equipment Corporation, Maynard, Massachusetts.  
- **XSVG**
  Copyright 2002 USC/Information Sciences Institute  

#### Licences without an SPDX identifier

Their texts, as Qt's SBOM gives them.

`LicenseRef-BSD-3-Clause-with-PCRE2-Binary-Like-Packages-Exception`:

```
Redistribution and use in source and binary forms, with or without modification, are permitted provided that the following conditions are met:

    1. Redistributions of source code must retain the above copyright notice, this list of conditions and the following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the following disclaimer in the documentation and/or other materials provided with the distribution.
    3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote products derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

EXEMPTION FOR BINARY LIBRARY-LIKE PACKAGES
------------------------------------------

The second condition in the BSD licence (covering binary redistributions) does not apply all the way down a chain of software. If binary package A includes PCRE2, it must respect the condition, but if package B is software that includes package A, the condition is not imposed on package B unless it uses PCRE2 independently.
```

`LicenseRef-ICC-License`:

```
For the file sRGB2014.icc:

Copyright International Color Consortium, 2015

This profile is made available by the International Color Consortium, and may be copied,
distributed, embedded, made, used, and sold without restriction. Altered versions of this
profile shall have the original identification and copyright information removed and
shall not be misrepresented as the original profile.

(original source location: http://www.color.org/srgbprofiles.xalter)
```

`LicenseRef-Lcs-Telegraphics`:

```
The text and information contained in this file may be freely used,
copied, or distributed without compensation or licensing restrictions.
```

`LicenseRef-SHA1-Public-Domain`:

```
100% free public domain implementation of the SHA-1 algorithm
by Dominik Reichl <dominik.reichl@t-online.de>
Web: http://www.dominik-reichl.de/
```

<!-- qt-attributions:end -->

### Attribution

- **FFmpeg** — Copyright (c) the FFmpeg developers. FFmpeg is LGPL-2.1-or-later
  by default; CutReel builds it with `--enable-gpl`, which makes the result
  GPL-2.0-or-later. That flag is asked for deliberately — see the comment in
  `vcpkg.json` — because x264 and x265 require it.
- **x264** — Copyright (c) VideoLAN and the x264 project authors. A commercial
  licence is available from VideoLAN for anyone who needs one.
- **x265** — Copyright (c) MulticoreWare, Inc. A commercial licence is available
  from MulticoreWare.
- **Qt** — Copyright (c) The Qt Company Ltd and other contributors. Used under
  LGPL-3.0. Qt is linked dynamically; because the whole work is conveyed under
  GPL-3.0 with complete source, LGPL-3.0 §4's relinking requirement is satisfied
  by that source rather than by a separate object-file offer.
- **SDL2** — Copyright (C) 1997-2025 Sam Lantinga.
- **nlohmann/json** — Copyright (c) 2013-2025 Niels Lohmann.
- **zlib** — Copyright (C) 1995-2026 Jean-loup Gailly and Mark Adler.

Each project's own full licence text is the authoritative one, and each ships it
in its own `COPYING` or `LICENSE` file alongside the source linked above. Those
texts are reproduced verbatim in the `licenses/` directory of this repository,
with the standard texts of the licences of the code inside Qt in
`licenses/spdx/`, and every package installs them to
`share/doc/CutReel/licenses`. The program shows each component's texts too,
under **Help ▸ Third-Party Licences**.

## Used to build and test, but not shipped

These are not part of any binary handed to anyone, so they impose no obligation
on a release. They are listed because "what does this repository depend on" is a
different and equally reasonable question.

| Component | Licence | What it does here |
|---|---|---|
| [Qt Shader Tools](https://doc.qt.io/qt-6/qtshadertools-index.html) (`qsb`) | GPL-3.0-only WITH Qt-GPL-exception-1.0 | Compiling the compositor's shaders when CutReel is built |
| [Catch2](https://github.com/catchorg/Catch2) | BSL-1.0 | The test framework, all three suites |
| [vcpkg](https://github.com/microsoft/vcpkg) | MIT | Dependency acquisition on Windows |
| [pkgconf](https://github.com/pkgconf/pkgconf) | ISC | Finding FFmpeg and SDL2 at configure time |
| [WiX Toolset](https://wixtoolset.org) | MS-RL | Building the Windows installer |

## Patents

Copyright licensing and patent licensing are different things, and the GPL
settles only the first. H.264 and HEVC are covered by patent pools (Via LA,
formerly MPEG LA, and Access Advance respectively), and so is AAC, the sound in
CutReel's MP4 files. Their terms are not affected by anything in this file. Distributing an encoder for either format may carry obligations
independent of the source licence. This is stated here so that it is not
mistaken for something the licence position above resolves; it is not legal
advice, and anyone redistributing CutReel commercially should take their own.
