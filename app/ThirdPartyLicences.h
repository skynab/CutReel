// The Third-Party Licences window: what CutReel is made of, and on what terms.
#pragma once

#include <QDialog>

class QTextBrowser;
class QTreeWidget;

namespace zaro::app {

/// Every library in the program, its version and licence, and the licence's
/// full text.
///
/// The list is THIRD-PARTY.md's tables, read through `ui::thirdPartyEntries`,
/// and the texts are licenses/ compiled in through <zaro/Licences.h>: nothing
/// here is a second copy of either. Where the program can ask a library what it
/// is -- FFmpeg its version, its licence and what it was built with, Qt its
/// version -- the answer is shown beside what the notice says. On Linux and
/// macOS those are the distribution's and Homebrew's builds, and the notice can
/// only say what the Windows build pins.
class ThirdPartyLicences : public QDialog {
    Q_OBJECT

public:
    explicit ThirdPartyLicences(QWidget* parent = nullptr);

    /// Show the component of this name, as the list would on a click.
    /// For tests; false when there is none.
    bool choose(const QString& name);

private:
    void showSelected();

    QTreeWidget* list_{nullptr};
    QTextBrowser* detail_{nullptr};
};

}  // namespace zaro::app
