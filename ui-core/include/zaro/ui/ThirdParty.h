// The components THIRD-PARTY.md lists, read out of its tables.
//
// The Third-Party Licences window shows them as a list. It reads them from the
// notice itself rather than from a second list in the code, so the window, the
// About box and the file in the repository say the same thing.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace zaro::ui {

/// One row of one of the notice's tables.
struct ThirdPartyEntry {
    /// The heading the table is under: "What ships inside the binaries",
    /// "Inside Qt", "Used to build and test, but not shipped".
    std::string group;
    /// The component's name, with its link and code marks taken out.
    std::string name;
    /// Where it lives, when the notice links it.
    std::string url;
    std::string version;
    /// As the notice writes it: an SPDX expression, or words for terms that
    /// have none.
    std::string licence;
    /// The files under licenses/ that hold its licence, in the order given.
    std::vector<std::string> texts;
    /// The column that says what it is for, and its heading: "What it does
    /// here" for most tables, "In" for code inside Qt.
    std::string detailHeading;
    std::string detail;
    /// Its copyright lines, where the notice gives them under a "Copyright
    /// notices" heading.
    std::vector<std::string> copyright;
    /// Where its source is, when the table has a Source column: the words,
    /// and the address they link to. The notice a Linux or macOS package
    /// writes of what it bundled has one (scripts/bundled_notices.py).
    std::string source;
    std::string sourceUrl;
};

/// Every row of every table in `markdown` that has a Component column, in the
/// order they appear.
///
/// The tables are found by their header row, and their columns by name, so a
/// column added or moved in the notice is still read correctly.
[[nodiscard]] std::vector<ThirdPartyEntry> thirdPartyEntries(std::string_view markdown);

/// The SPDX identifiers in a licence expression, once each and in order:
/// "FTL OR GPL-2.0-only" is FTL and GPL-2.0-only, and "GPL-3.0-only WITH
/// Qt-GPL-exception-1.0" is both of those. Empty for words rather than an
/// expression, such as Microsoft's redistribution terms.
[[nodiscard]] std::vector<std::string> spdxIdentifiers(std::string_view licence);

/// The file under licenses/ that holds the standard text of the SPDX licence
/// `spdxId`: "spdx/MIT.txt" for MIT, the GPL and LGPL texts at the top of
/// licenses/ for both their -only and -or-later forms, and "LICENSE" for
/// Apache-2.0, which is CutReel's own. Empty for a LicenseRef-, which has no
/// standard text; the notice quotes it instead (see quotedLicences).
///
/// This says where the text would be, not that it is there: whether the
/// program carries it is for kLicenceTexts to say, and a test asks it of every
/// licence the notice names.
[[nodiscard]] std::string standardTextFile(std::string_view spdxId);

/// A licence the notice quotes in full because it has no SPDX identifier and
/// so no standard text: the LicenseRef- it is named by, and its words.
struct QuotedLicence {
    std::string id;
    std::string text;
};

/// Every licence `markdown` quotes, in order: a line that is only
/// `` `LicenseRef-...`: ``, then the fenced block after it.
[[nodiscard]] std::vector<QuotedLicence> quotedLicences(std::string_view markdown);

}  // namespace zaro::ui
