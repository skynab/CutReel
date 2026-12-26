// The Third-Party Licences window: what CutReel is made of, and on what terms.
#pragma once

#include <QDialog>
#include <QString>
#include <vector>

#include "zaro/ui/ThirdParty.h"

class QTextBrowser;
class QTreeWidget;

namespace zaro::app {

/// Where a Linux or macOS package keeps its notice of the libraries it carries
/// from the machine that built it, relative to this executable:
/// share/doc/CutReel/BUNDLED.md beside bin/ on Linux, and
/// Contents/Resources/BUNDLED.md in the macOS bundle. scripts/bundled_notices.py
/// writes it when the package is built. There is none in a build tree, and none
/// on Windows, where everything the installer carries is in THIRD-PARTY.md.
[[nodiscard]] QString bundledNoticePath();

/// Every library in the program, its version and licence, and the licence's
/// full text.
///
/// The list is THIRD-PARTY.md's tables, read through `ui::thirdPartyEntries`,
/// and the texts are licenses/ compiled in through <zaro/Licences.h>: nothing
/// here is a second copy of either. Where the program can ask a library what it
/// is -- FFmpeg its version, its licence and what it was built with, Qt its
/// version -- the answer is shown beside what the notice says. On Linux and
/// macOS those are the distribution's and Homebrew's builds, and the notice can
/// only say what the Windows build pins. What else those packages carry from
/// the machine that built them is the package's own notice, `bundledNotice`,
/// read from disk with the texts beside it, and listed where it exists.
class ThirdPartyLicences : public QDialog {
    Q_OBJECT

public:
    /// One component as the window lists it, and where its texts are: compiled
    /// in when `textDir` is empty, else files under that directory.
    struct Component {
        ui::ThirdPartyEntry entry;
        QString textDir;
    };

    explicit ThirdPartyLicences(QWidget* parent = nullptr,
                                const QString& bundledNotice = bundledNoticePath());

    /// Show the component of this name, as the list would on a click.
    /// For tests; false when there is none.
    bool choose(const QString& name);

private:
    void showSelected();

    std::vector<Component> components_;
    QTreeWidget* list_{nullptr};
    QTextBrowser* detail_{nullptr};
};

}  // namespace zaro::app
