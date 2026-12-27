#include "Interchange.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QStringList>
#include <utility>

#include "zaro/core/Error.h"
#include "zaro/core/io/Edl.h"
#include "zaro/core/io/FinalCutXml.h"
#include "zaro/core/io/OtioIo.h"
#include "zaro/core/io/PremiereXml.h"

#include "Say.h"

namespace zaro::app::interchange {

namespace {

/// Ask where to write, then write, then say so if it failed.
///
/// The three exports differ in a title, a suggested name, a filter and which
/// `io::save*` to call, and in nothing else. Written once over those four
/// rather than three times: a fix to how a failure is reported -- or to the
/// check that there is a sequence to export at all -- is otherwise a fix that
/// has to be made in three places and will be made in two.
template <typename Save>
QString exportThrough(QWidget* parent, const model::Project& project, model::SequenceId sequence,
                      const QString& folder, const QString& title, const QString& suggested,
                      const QString& filter, const QString& label, Save&& save) {
    if (project.findSequence(sequence) == nullptr) {
        return {};
    }
    const QString path =
        QFileDialog::getSaveFileName(parent, title, QDir(folder).filePath(suggested), filter);
    if (path.isEmpty()) {
        return {};
    }
    if (Status saved = save(project, sequence, path.toStdString()); !saved) {
        app::warn(parent, label, QString::fromStdString(saved.error().toString()));
        return {};
    }
    return path;
}

/// Ask for a file, then read it, then say so if it failed.
///
/// The mirror of `exportThrough`, and the same argument for existing.
template <typename Load>
std::optional<Imported> importThrough(QWidget* parent, const QString& title, const QString& filter,
                                      const QString& label, const QString& lost, Load&& load) {
    const QString path = QFileDialog::getOpenFileName(parent, title, {}, filter);
    if (path.isEmpty()) {
        return std::nullopt;
    }
    auto read = load(path.toStdString());
    if (!read) {
        app::warn(parent, label, QString::fromStdString(read.error().toString()));
        return std::nullopt;
    }
    return Imported{std::move(*read), label, lost, QFileInfo(path).absolutePath()};
}

}  // namespace

QString exportOtio(QWidget* parent, const model::Project& project, model::SequenceId sequence,
                   const QString& folder) {
    return exportThrough(parent, project, sequence, folder, "Export OpenTimelineIO",
                         "timeline.otio", "OpenTimelineIO (*.otio)", "OpenTimelineIO",
                         io::saveOtio);
}

QString exportPremiere(QWidget* parent, const model::Project& project, model::SequenceId sequence,
                       const QString& folder) {
    return exportThrough(parent, project, sequence, folder, "Export Premiere XML", "timeline.xml",
                         "FCP7 XML (*.xml)", "Premiere XML", io::savePremiereXml);
}

QString exportFinalCut(QWidget* parent, const model::Project& project, model::SequenceId sequence,
                       const QString& folder) {
    return exportThrough(parent, project, sequence, folder, "Export Final Cut Pro XML",
                         "timeline.fcpxml", "Final Cut Pro XML (*.fcpxml)", "Final Cut Pro XML",
                         io::saveFcpXml);
}

QString exportEdl(QWidget* parent, const model::Project& project, model::SequenceId sequence,
                  model::TrackId video, const QString& folder) {
    return exportThrough(
        parent, project, sequence, folder, "Export EDL", "timeline.edl",
        "Edit decision list (*.edl)", "EDL",
        [video](const model::Project& from, model::SequenceId which, const std::string& path) {
            return io::saveEdl(from, which, path, video);
        });
}

std::optional<Imported> importOtio(QWidget* parent) {
    // Tracks, clips, transitions and a track's enable -- read as mute -- are
    // what the reader takes from an OTIO file. The rest is this program's own
    // and has no OTIO spelling.
    return importThrough(parent, "Import OpenTimelineIO", "OpenTimelineIO (*.otio)",
                         "OpenTimelineIO", "Grades, effects, markers, keyframes and speed changes",
                         io::loadOtio);
}

std::optional<Imported> importPremiere(QWidget* parent) {
    // Transitions do cross: Premiere's own read as the nearest kind here,
    // and this program's come back exactly.
    return importThrough(parent, "Import Premiere XML", "FCP7 XML (*.xml)", "Premiere XML",
                         "Grades, effects and keyframes", io::loadPremiereXml);
}

std::optional<Imported> importFinalCut(QWidget* parent) {
    // The bundle as well as the file. Final Cut 10.6.6 began writing a
    // `.fcpxmld` directory whose `Info.fcpxml` is the document, and what
    // somebody picks in this dialog is the bundle -- so it has to be offered,
    // and `loadFcpXml` looks inside.
    return importThrough(parent, "Import Final Cut Pro XML",
                         "Final Cut Pro XML (*.fcpxml *.fcpxmld)", "Final Cut Pro XML",
                         "Grades, effects, transitions, keyframes and track mute and lock",
                         io::loadFcpXml);
}

std::optional<Imported> importEdl(QWidget* parent, const model::Sequence* current) {
    const QString path =
        QFileDialog::getOpenFileName(parent, "Import EDL", {}, "Edit decision list (*.edl)");
    if (path.isEmpty()) {
        return std::nullopt;
    }
    auto text = io::loadEdlText(path.toStdString());
    if (!text) {
        app::warn(parent, "EDL", QString::fromStdString(text.error().toString()));
        return std::nullopt;
    }

    io::EdlFormat format;
    if (current != nullptr) {
        format.rate = current->frameRate();
        format.width = current->width();
        format.height = current->height();
    }
    if (const auto stated = io::statedEdlFormat(*text)) {
        format = *stated;
    } else {
        // Asked, not guessed. A list counted at 24 and read at 25 puts every
        // cut after the first second in the wrong place, and nothing in the
        // file would say so.
        const std::pair<const char*, time::Rational> rates[] = {
            {"23.976", time::rates::fps23_976}, {"24", time::rates::fps24},
            {"25", time::rates::fps25},         {"29.97", time::rates::fps29_97},
            {"30", time::rates::fps30},         {"50", time::rates::fps50},
            {"59.94", time::rates::fps59_94},   {"60", time::rates::fps60},
        };
        QStringList names;
        int offered = 2;
        for (const auto& [name, rate] : rates) {
            if (rate == format.rate) {
                offered = static_cast<int>(names.size());
            }
            names << QString("%1 fps").arg(name);
        }
        bool chosen = false;
        const QString picked = QInputDialog::getItem(
            parent, "Import EDL",
            "An EDL does not say what frame rate it was counted at.\nRead this one at:", names,
            offered, false, &chosen);
        if (!chosen) {
            return std::nullopt;
        }
        const qsizetype index = names.indexOf(picked);
        if (index < 0) {
            return std::nullopt;
        }
        format.rate = rates[index].second;
    }

    auto read = io::readEdl(*text, format);
    if (!read) {
        app::warn(parent, "EDL", QString::fromStdString(read.error().toString()));
        return std::nullopt;
    }
    return Imported{std::move(*read), "EDL",
                    "Titles, grades, effects, markers, keyframes, fades, track mute and lock, and "
                    "every picture track but one",
                    QFileInfo(path).absolutePath()};
}

}  // namespace zaro::app::interchange
