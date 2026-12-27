#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "zaro/Licences.h"
#include "zaro/Notices.h"
#include "zaro/ui/ThirdParty.h"

using zaro::ui::QuotedLicence;
using zaro::ui::quotedLicences;
using zaro::ui::spdxIdentifiers;
using zaro::ui::standardTextFile;
using zaro::ui::thirdPartyEntries;
using zaro::ui::ThirdPartyEntry;

namespace {

const ThirdPartyEntry* named(const std::vector<ThirdPartyEntry>& entries, std::string_view name) {
    const auto found = std::find_if(entries.begin(), entries.end(),
                                    [&](const ThirdPartyEntry& e) { return e.name == name; });
    return found != entries.end() ? &*found : nullptr;
}

std::string_view carried(std::string_view file) {
    for (const zaro::LicenceText& text : zaro::kLicenceTexts) {
        if (text.file == file) {
            return text.text;
        }
    }
    return {};
}

constexpr std::string_view kNotice = R"(# Third-party software

Some words, and a table that is not a list of components:

| File | Applies to |
|---|---|
| `GPL-3.0.txt` | everything |

## What ships

| Component | Version | Licence | Full text | What it does here |
|---|---|---|---|---|
| [FFmpeg](https://ffmpeg.org) (GPL build) | 9.0.1 | GPL-2.0-or-later | `FFmpeg.md`, `GPL-2.0.txt` | Decoding |
| Direct3D shader compiler (`d3dcompiler_47.dll`) | 47 | Microsoft redistributable terms | | Shaders |

### Inside Qt

| Component | Version | Licence | In |
|---|---|---|---|
| HarfBuzz-NG | 11.5.0 | MIT | Gui |
| Freetype 2 | 2.14.1 | FTL OR GPL-2.0-only | Gui |

#### Copyright notices

- **HarfBuzz-NG**
  Copyright 2010 Google, Inc.
  Copyright 2011 Codethink Limited

#### Licences without an SPDX identifier

`LicenseRef-Example-One`:

```
The first text.

| Not | a table |
## Not a heading
```

`LicenseRef-Example-Two`:

```
The second.
```

`LicenseRef-Not-Followed-By-Its-Text`:

Words in between.

```
Somebody else's block.
```

## Used to build

| Licence | Component | What it does here |
|---|---|---|
| BSL-1.0 | [Catch2](https://github.com/catchorg/Catch2) | Tests |
)";

}  // namespace

TEST_CASE("The notice's tables are read as components, by column name", "[ui][licences]") {
    const auto entries = thirdPartyEntries(kNotice);
    // The table of files has no Component column and is not a list of them.
    REQUIRE(entries.size() == 5);

    const ThirdPartyEntry* ffmpeg = named(entries, "FFmpeg (GPL build)");
    REQUIRE(ffmpeg != nullptr);
    CHECK(ffmpeg->group == "What ships");
    CHECK(ffmpeg->url == "https://ffmpeg.org");
    CHECK(ffmpeg->version == "9.0.1");
    CHECK(ffmpeg->licence == "GPL-2.0-or-later");
    CHECK(ffmpeg->texts == std::vector<std::string>{"FFmpeg.md", "GPL-2.0.txt"});
    CHECK(ffmpeg->detailHeading == "What it does here");
    CHECK(ffmpeg->detail == "Decoding");

    // Code marks come out of a name, and an empty Full text is no files.
    const ThirdPartyEntry* d3d = named(entries, "Direct3D shader compiler (d3dcompiler_47.dll)");
    REQUIRE(d3d != nullptr);
    CHECK(d3d->texts.empty());
    CHECK(d3d->url.empty());

    // A table under a deeper heading is that heading's, and its copyright
    // lines, under their own heading, are found for the row they name.
    const ThirdPartyEntry* harfbuzz = named(entries, "HarfBuzz-NG");
    REQUIRE(harfbuzz != nullptr);
    CHECK(harfbuzz->group == "Inside Qt");
    CHECK(harfbuzz->detailHeading == "In");
    CHECK(harfbuzz->detail == "Gui");
    CHECK(harfbuzz->copyright == std::vector<std::string>{"Copyright 2010 Google, Inc.",
                                                          "Copyright 2011 Codethink Limited"});
    CHECK(named(entries, "Freetype 2")->copyright.empty());

    // Columns are found by their headings, not their places.
    const ThirdPartyEntry* catch2 = named(entries, "Catch2");
    REQUIRE(catch2 != nullptr);
    CHECK(catch2->group == "Used to build");
    CHECK(catch2->licence == "BSL-1.0");
    CHECK(catch2->version.empty());
}

TEST_CASE("A package's notice of what it bundled is read the same way, with its sources",
          "[ui][licences]") {
    // As scripts/bundled_notices.py writes it.
    constexpr std::string_view kBundled = R"(# What this package carries from Ubuntu 24.04

Written by `scripts/bundled_notices.py` when this package was built.

## Bundled from Ubuntu 24.04.3 LTS

| Component | Version | Licence | Full text | Source | What it does here |
|---|---|---|---|---|---|
| [libvpx9](https://www.webmproject.org/) | 1.14.0-1ubuntu2.2 | BSD-3-clause, ISC | `licenses/bundled/libvpx9.txt` | [libvpx 1.14.0-1ubuntu2.2](https://launchpad.net/ubuntu/+source/libvpx/1.14.0-1ubuntu2.2) | Provides libvpx.so.9 |
| libicudata.so.73 | | Not identified | | | Bundled, but no package on the build machine owns it |
)";
    const auto entries = thirdPartyEntries(kBundled);
    REQUIRE(entries.size() == 2);
    const ThirdPartyEntry& vpx = entries[0];
    CHECK(vpx.group == "Bundled from Ubuntu 24.04.3 LTS");
    CHECK(vpx.name == "libvpx9");
    CHECK(vpx.url == "https://www.webmproject.org/");
    CHECK(vpx.texts == std::vector<std::string>{"licenses/bundled/libvpx9.txt"});
    CHECK(vpx.source == "libvpx 1.14.0-1ubuntu2.2");
    CHECK(vpx.sourceUrl == "https://launchpad.net/ubuntu/+source/libvpx/1.14.0-1ubuntu2.2");
    CHECK(vpx.detail == "Provides libvpx.so.9");
    // Debian's licence names are not SPDX's, and a list of them is not an
    // expression: no standard text is guessed at.
    CHECK(spdxIdentifiers(vpx.licence).empty());

    CHECK(entries[1].licence == "Not identified");
    CHECK(entries[1].source.empty());
    CHECK(entries[1].sourceUrl.empty());
    // The notice CutReel ships has no Source column, and no sources.
    CHECK(thirdPartyEntries(kNotice)[0].source.empty());
}

TEST_CASE("A licence expression names its SPDX identifiers, and prose names none",
          "[ui][licences]") {
    CHECK(spdxIdentifiers("MIT") == std::vector<std::string>{"MIT"});
    CHECK(spdxIdentifiers("FTL OR GPL-2.0-only") ==
          std::vector<std::string>{"FTL", "GPL-2.0-only"});
    CHECK(spdxIdentifiers("GPL-3.0-only WITH Qt-GPL-exception-1.0") ==
          std::vector<std::string>{"GPL-3.0-only", "Qt-GPL-exception-1.0"});
    CHECK(spdxIdentifiers("(MIT OR Apache-2.0) AND MIT") ==
          std::vector<std::string>{"MIT", "Apache-2.0"});
    CHECK(spdxIdentifiers("IJG AND BSD-3-Clause") ==
          std::vector<std::string>{"IJG", "BSD-3-Clause"});
    CHECK(spdxIdentifiers("Unicode-DFS-2016 AND ICU") ==
          std::vector<std::string>{"Unicode-DFS-2016", "ICU"});
    CHECK(spdxIdentifiers("Microsoft Visual Studio redistributable terms").empty());
    CHECK(spdxIdentifiers("").empty());
}

TEST_CASE("An SPDX licence's standard text is found by its identifier", "[ui][licences]") {
    CHECK(standardTextFile("MIT") == "spdx/MIT.txt");
    CHECK(standardTextFile("HPND-sell-variant") == "spdx/HPND-sell-variant.txt");
    // The texts licenses/ had first keep their names, for every form.
    CHECK(standardTextFile("GPL-2.0-only") == "GPL-2.0.txt");
    CHECK(standardTextFile("GPL-2.0-or-later") == "GPL-2.0.txt");
    CHECK(standardTextFile("GPL-3.0-only") == "GPL-3.0.txt");
    CHECK(standardTextFile("LGPL-3.0-only") == "LGPL-3.0.txt");
    CHECK(standardTextFile("LGPL-3.0-or-later") == "LGPL-3.0.txt");
    CHECK(standardTextFile("Apache-2.0") == "LICENSE");
    // Not a GPL just for starting like one.
    CHECK(standardTextFile("GPL-3.0-linking-exception") == "spdx/GPL-3.0-linking-exception.txt");
    // A LicenseRef has no standard text: the notice quotes it.
    CHECK(standardTextFile("LicenseRef-ICC-License").empty());
    CHECK(standardTextFile("").empty());
}

TEST_CASE("The notice's quoted licences are read with their texts", "[ui][licences]") {
    const std::vector<QuotedLicence> quoted = quotedLicences(kNotice);
    REQUIRE(quoted.size() == 2);
    CHECK(quoted[0].id == "LicenseRef-Example-One");
    // Verbatim, with what would be a table or a heading outside the block.
    CHECK(quoted[0].text == "The first text.\n\n| Not | a table |\n## Not a heading");
    CHECK(quoted[1].id == "LicenseRef-Example-Two");
    CHECK(quoted[1].text == "The second.");

    // And the quotations are no part of the tables.
    CHECK(thirdPartyEntries(kNotice).size() == 5);
}

TEST_CASE("Every licence the notice points at is one the program carries", "[ui][licences]") {
    // The window shows a component's licence from the texts compiled in. A
    // row naming a file that is not among them would promise a text it cannot
    // show -- the notice and licenses/ disagreeing -- and this is where that is
    // caught rather than by somebody reading a release.
    const auto entries = thirdPartyEntries(zaro::kThirdPartyNotices);
    REQUIRE(entries.size() > 40);
    std::size_t named = 0;
    for (const ThirdPartyEntry& entry : entries) {
        for (const std::string& file : entry.texts) {
            ++named;
            INFO(entry.name << " names " << file);
            const bool carried =
                std::any_of(zaro::kLicenceTexts.begin(), zaro::kLicenceTexts.end(),
                            [&](const zaro::LicenceText& text) { return text.file == file; });
            CHECK(carried);
        }
    }
    CHECK(named >= 7);

    // The components the binary links are all there, each with a licence.
    for (const std::string_view name :
         {"FFmpeg (GPL build)", "x264", "x265", "Qt (Core, Gui, Widgets, Network, Svg)", "SDL2",
          "nlohmann/json", "zlib", "HarfBuzz-NG", "PCRE2", "ICU"}) {
        INFO(name);
        const auto found = std::find_if(entries.begin(), entries.end(),
                                        [&](const ThirdPartyEntry& e) { return e.name == name; });
        REQUIRE(found != entries.end());
        CHECK_FALSE(found->licence.empty());
    }

    // ICU, which Qt's Linux binaries carry, is under a file of several
    // licences rather than one standard text, and the program has all of it:
    // Unicode's terms first, the dictionaries' and double-conversion's after.
    const auto icu = std::find_if(entries.begin(), entries.end(),
                                  [](const ThirdPartyEntry& e) { return e.name == "ICU"; });
    REQUIRE(icu != entries.end());
    CHECK(icu->version == "73.2");
    CHECK(spdxIdentifiers(icu->licence) ==
          std::vector<std::string>{"Unicode-DFS-2016", "ICU", "BSD-3-Clause", "NAIST-2003"});
    CHECK(icu->texts == std::vector<std::string>{"ICU.txt"});
    CHECK(carried("ICU.txt").starts_with("UNICODE, INC. LICENSE AGREEMENT"));
    CHECK(carried("ICU.txt").find("Google double-conversion") != std::string_view::npos);

    // Every licence named for something the binaries carry has its words in
    // the program: an SPDX licence its standard text, a LicenseRef the
    // notice's quotation of it. A Qt upgrade that brings in a new licence
    // fails here until its text is added to licenses/spdx. A component that
    // names its own full text, as ICU does, shows that instead, and the
    // files named were checked above.
    const std::vector<QuotedLicence> quoted = quotedLicences(zaro::kThirdPartyNotices);
    std::size_t licences = 0;
    for (const ThirdPartyEntry& entry : entries) {
        if (entry.group.find("not shipped") != std::string::npos || !entry.texts.empty()) {
            continue;
        }
        for (const std::string& id : spdxIdentifiers(entry.licence)) {
            ++licences;
            INFO(entry.name << " is under " << id);
            if (id.starts_with("LicenseRef-")) {
                CHECK(std::any_of(quoted.begin(), quoted.end(), [&](const QuotedLicence& q) {
                    return q.id == id && !q.text.empty();
                }));
            } else {
                INFO("its text would be licenses/" << standardTextFile(id));
                CHECK_FALSE(carried(standardTextFile(id)).empty());
            }
        }
    }
    // Fifty when ICU was added: the code inside Qt, mostly. The components that
    // name their own texts are not counted here.
    CHECK(licences > 40);
    CHECK(carried("spdx/MIT.txt").find("Permission is hereby granted") != std::string_view::npos);

    // And the texts are the files, not empty arrays or a truncated copy.
    const auto gpl3 =
        std::find_if(zaro::kLicenceTexts.begin(), zaro::kLicenceTexts.end(),
                     [](const zaro::LicenceText& text) { return text.file == "GPL-3.0.txt"; });
    REQUIRE(gpl3 != zaro::kLicenceTexts.end());
    CHECK(gpl3->text.find("GNU GENERAL PUBLIC LICENSE") != std::string_view::npos);
    CHECK(gpl3->text.find("END OF TERMS AND CONDITIONS") != std::string_view::npos);
    CHECK(gpl3->text.size() > 30000);
}
