#include "zaro/ui/ThirdParty.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace zaro::ui {
namespace {

std::string_view trimmed(std::string_view text) {
    const auto isSpace = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!text.empty() && isSpace(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && isSpace(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

std::vector<std::string_view> linesOf(std::string_view text) {
    std::vector<std::string_view> lines;
    while (!text.empty()) {
        const std::size_t end = text.find('\n');
        lines.push_back(text.substr(0, end));
        if (end == std::string_view::npos) {
            break;
        }
        text.remove_prefix(end + 1);
    }
    return lines;
}

/// The cells of a table row: `| a | b |` is a and b.
std::vector<std::string> cellsOf(std::string_view row) {
    row = trimmed(row);
    if (row.starts_with('|')) {
        row.remove_prefix(1);
    }
    if (row.ends_with('|')) {
        row.remove_suffix(1);
    }
    std::vector<std::string> cells;
    while (true) {
        const std::size_t bar = row.find('|');
        cells.emplace_back(trimmed(row.substr(0, bar)));
        if (bar == std::string_view::npos) {
            break;
        }
        row.remove_prefix(bar + 1);
    }
    return cells;
}

bool isSeparator(const std::vector<std::string>& cells) {
    return !cells.empty() && std::all_of(cells.begin(), cells.end(), [](const std::string& cell) {
        return !cell.empty() && cell.find_first_not_of("-: ") == std::string::npos;
    });
}

/// Everything between backticks: the file names in a "Full text" cell.
std::vector<std::string> codeSpans(std::string_view cell) {
    std::vector<std::string> spans;
    while (true) {
        const std::size_t open = cell.find('`');
        if (open == std::string_view::npos) {
            break;
        }
        const std::size_t close = cell.find('`', open + 1);
        if (close == std::string_view::npos) {
            break;
        }
        spans.emplace_back(cell.substr(open + 1, close - open - 1));
        cell.remove_prefix(close + 1);
    }
    return spans;
}

/// A cell as plain words: `[text](url)` becomes the text, and backticks go.
/// The first link's address is handed back in `url`.
std::string plain(std::string_view cell, std::string* url = nullptr) {
    std::string out;
    std::size_t at = 0;
    while (at < cell.size()) {
        if (cell[at] == '[') {
            const std::size_t close = cell.find("](", at);
            const std::size_t end =
                close == std::string_view::npos ? close : cell.find(')', close + 2);
            if (end != std::string_view::npos) {
                out.append(cell.substr(at + 1, close - at - 1));
                if (url != nullptr && url->empty()) {
                    *url = std::string{cell.substr(close + 2, end - close - 2)};
                }
                at = end + 1;
                continue;
            }
        }
        if (cell[at] != '`') {
            out.push_back(cell[at]);
        }
        ++at;
    }
    return std::string{trimmed(out)};
}

std::string headingText(std::string_view line) {
    while (!line.empty() && line.front() == '#') {
        line.remove_prefix(1);
    }
    return plain(trimmed(line));
}

}  // namespace

std::vector<ThirdPartyEntry> thirdPartyEntries(std::string_view markdown) {
    std::vector<ThirdPartyEntry> entries;
    std::map<std::string, std::vector<std::string>> copyright;

    std::string group;
    bool inCopyright = false;
    std::string copyrightOf;
    std::vector<std::string> header;
    bool inTable = false;

    bool fenced = false;
    for (const std::string_view raw : linesOf(markdown)) {
        const std::string_view line = trimmed(raw);

        // A fenced block is a licence's text, quoted: whatever it holds is not
        // a heading or a table of this file's.
        if (line.starts_with("```")) {
            fenced = !fenced;
            continue;
        }
        if (fenced) {
            continue;
        }

        if (line.starts_with('#')) {
            inTable = false;
            const std::string heading = headingText(line);
            // "Copyright notices" belongs to the table above it rather than
            // being a group of its own.
            inCopyright = heading == "Copyright notices";
            if (!inCopyright && !line.starts_with("####")) {
                group = heading;
            }
            continue;
        }

        if (inCopyright) {
            // - **Name**, then its lines, indented.
            if (line.starts_with("- **") && line.ends_with("**")) {
                copyrightOf = std::string{line.substr(4, line.size() - 6)};
            } else if (!line.empty() && !copyrightOf.empty() && raw.starts_with("  ")) {
                copyright[copyrightOf].emplace_back(line);
            }
            continue;
        }

        if (!line.starts_with('|')) {
            inTable = false;
            continue;
        }
        const std::vector<std::string> cells = cellsOf(line);
        if (!inTable) {
            inTable = true;
            header = cells;
            continue;
        }
        if (isSeparator(cells)) {
            continue;
        }

        const auto column = [&](std::string_view name) -> std::string {
            for (std::size_t i = 0; i < header.size() && i < cells.size(); ++i) {
                if (header[i] == name) {
                    return cells[i];
                }
            }
            return {};
        };
        const auto hasColumn = [&](std::string_view name) {
            return std::find(header.begin(), header.end(), name) != header.end();
        };
        if (!hasColumn("Component")) {
            continue;
        }

        ThirdPartyEntry entry;
        entry.group = group;
        entry.name = plain(column("Component"), &entry.url);
        entry.version = plain(column("Version"));
        entry.licence = plain(column("Licence"));
        entry.texts = codeSpans(column("Full text"));
        entry.source = plain(column("Source"), &entry.sourceUrl);
        for (const std::string_view heading : {"What it does here", "In"}) {
            if (hasColumn(heading)) {
                entry.detailHeading = std::string{heading};
                entry.detail = plain(column(heading));
                break;
            }
        }
        if (!entry.name.empty()) {
            entries.push_back(std::move(entry));
        }
    }

    for (ThirdPartyEntry& entry : entries) {
        if (const auto found = copyright.find(entry.name); found != copyright.end()) {
            entry.copyright = found->second;
        }
    }
    return entries;
}

std::vector<std::string> spdxIdentifiers(std::string_view licence) {
    std::vector<std::string> ids;
    std::string word;
    bool expression = true;
    const auto finish = [&] {
        if (word.empty()) {
            return;
        }
        if (word != "OR" && word != "AND" && word != "WITH") {
            // An identifier is letters, digits, dots, dashes and plus signs.
            // Anything else -- "Microsoft", "Visual", "terms" are words, but
            // "redistributable terms" is not an expression -- and the whole
            // thing is prose.
            const bool shaped = std::all_of(word.begin(), word.end(), [](char c) {
                return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '-' ||
                       c == '+';
            });
            const bool hasDigitOrDash = word.find_first_of("0123456789-") != std::string::npos ||
                                        word == "MIT" || word == "Zlib" || word == "FTL" ||
                                        word == "IJG" || word == "Libpng" || word == "X11" ||
                                        word == "HPND" || word == "Imlib2" || word == "ISC" ||
                                        word == "ICU";
            if (!shaped || !hasDigitOrDash) {
                expression = false;
            } else if (std::find(ids.begin(), ids.end(), word) == ids.end()) {
                ids.push_back(word);
            }
        }
        word.clear();
    };
    for (const char c : licence) {
        if (c == ' ' || c == '(' || c == ')') {
            finish();
        } else {
            word.push_back(c);
        }
    }
    finish();
    return expression ? ids : std::vector<std::string>{};
}

std::string standardTextFile(std::string_view spdxId) {
    if (spdxId.empty() || spdxId.starts_with("LicenseRef-")) {
        return {};
    }
    // The texts CutReel carried before the standard ones, by the names its
    // notice has always used. One text serves every form of each: -only and
    // -or-later differ in what the licensor allows, not in the words.
    static constexpr std::array<std::pair<std::string_view, std::string_view>, 3> kFamilies{{
        {"GPL-2.0", "GPL-2.0.txt"},
        {"GPL-3.0", "GPL-3.0.txt"},
        {"LGPL-3.0", "LGPL-3.0.txt"},
    }};
    for (const auto& [family, file] : kFamilies) {
        if (!spdxId.starts_with(family)) {
            continue;
        }
        const std::string_view form = spdxId.substr(family.size());
        if (form == "-only" || form == "-or-later" || form.empty() || form == "+") {
            return std::string{file};
        }
    }
    if (spdxId == "Apache-2.0") {
        return "LICENSE";
    }
    return "spdx/" + std::string{spdxId} + ".txt";
}

std::vector<QuotedLicence> quotedLicences(std::string_view markdown) {
    std::vector<QuotedLicence> quoted;
    std::string id;
    bool fenced = false;
    std::string text;
    for (const std::string_view raw : linesOf(markdown)) {
        const std::string_view line = trimmed(raw);
        if (line.starts_with("```")) {
            if (fenced) {
                if (!id.empty()) {
                    while (!text.empty() && text.back() == '\n') {
                        text.pop_back();
                    }
                    quoted.push_back({std::move(id), std::move(text)});
                }
                id.clear();
                text.clear();
            }
            fenced = !fenced;
            continue;
        }
        if (fenced) {
            if (!id.empty()) {
                std::string_view kept = raw;
                if (kept.ends_with('\r')) {
                    kept.remove_suffix(1);
                }
                text.append(kept);
                text.push_back('\n');
            }
            continue;
        }
        if (line.starts_with("`LicenseRef-") && line.ends_with("`:")) {
            id = std::string{line.substr(1, line.size() - 3)};
        } else if (!line.empty()) {
            // Anything between the name and the block means the block is not
            // the name's.
            id.clear();
        }
    }
    return quoted;
}

}  // namespace zaro::ui
