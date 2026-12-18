// Handing a cut to another program, and taking one back.
//
// Four formats, eight commands, and the knowledge of which file extension and
// which dialog title belongs to which of them. That was six methods on
// PreviewWindow, and with them four `zaro/core/io` headers on a header that
// 105 files and every GUI test already parse. None of it is about the window.
//
// **What is here and what is not.** Reading and writing a file is here.
// *Adopting* what was read -- making it the open project, retitling the window,
// saying what did not cross -- is not: that is the window's business, and it is
// the half that has to know about autosave, the command stack and the lock. So
// an import returns what it read and the window decides what to do with it,
// which is also what makes the reading testable without a window to adopt into.
//
// **Named for the program, not the format.** "FCP7 XML" is what the file is;
// "the one Premiere opens" is what somebody came here for. Four entries rather
// than two with a format picker: the formats have no version in common -- Final
// Cut cannot read what Premiere reads -- so what somebody is choosing is which
// program the cut is going to, and making them pick that twice would be asking
// a question they have already answered.
#pragma once

#include <QString>
#include <optional>

#include "zaro/core/model/Ids.h"
#include "zaro/core/model/Project.h"

class QWidget;

namespace zaro::app::interchange {

/// Write the sequence out, asking where first.
///
/// Each shows its own file dialog, opened in `folder`, and reports its own
/// failure, because there is nothing for the caller to do about either. Silent
/// when cancelled.
///
/// Returns the path written, or empty when nothing was: that is what the caller
/// keeps as the place the next export starts.
[[nodiscard]] QString exportOtio(QWidget* parent, const model::Project& project,
                                 model::SequenceId sequence, const QString& folder);
[[nodiscard]] QString exportPremiere(QWidget* parent, const model::Project& project,
                                     model::SequenceId sequence, const QString& folder);
[[nodiscard]] QString exportFinalCut(QWidget* parent, const model::Project& project,
                                     model::SequenceId sequence, const QString& folder);
/// One picture track as an edit decision list, with the first two sound
/// tracks: a list holds no more. An empty `video` is the first.
[[nodiscard]] QString exportEdl(QWidget* parent, const model::Project& project,
                                model::SequenceId sequence, model::TrackId video,
                                const QString& folder);

/// A cut read back from another program, and the plain truth about it.
struct Imported {
    model::Project project;
    /// What to call the format when telling somebody about it.
    QString format;
    /// What this format does not carry, phrased to be read in a sentence.
    ///
    /// Carried with the project rather than looked up by the caller because it
    /// is a fact about the format, and the format is what this file knows. It
    /// is the sort of absence somebody finds an hour later, in a grade that is
    /// not there, so it is not optional and not the window's to remember.
    QString lost;
    /// The folder the imported file was read from.
    ///
    /// A path in an interchange file is almost never a path this machine has:
    /// a different drive letter, a different mount, a Mac path opened on
    /// Windows. The one place worth looking without being asked is beside the
    /// file that was just read -- that is where an editor exporting for
    /// another program, or handing a project back and forth, tends to put the
    /// media too.
    QString sourceFolder;
};

/// Ask for a file and read it.
///
/// Empty when cancelled or unreadable; an unreadable file has already been
/// reported, so an empty return needs no message of its own.
[[nodiscard]] std::optional<Imported> importOtio(QWidget* parent);
[[nodiscard]] std::optional<Imported> importPremiere(QWidget* parent);
[[nodiscard]] std::optional<Imported> importFinalCut(QWidget* parent);
/// An edit decision list, which does not say what rate it was counted at. One
/// this program wrote says so in a comment; any other is read at a rate asked
/// for, `current`'s offered first, and is sized as `current` is.
[[nodiscard]] std::optional<Imported> importEdl(QWidget* parent, const model::Sequence* current);

}  // namespace zaro::app::interchange
