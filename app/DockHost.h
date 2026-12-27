// Where the window's panels sit, and how they are arranged.
//
// An embedded QMainWindow, used purely for its dock-area machinery -- drag,
// drop, float, tab, and versioned save/restore keyed by each dock's object
// name. It has a parent, so it is an ordinary child widget of the preview
// window rather than a top-level window, and that window's own title bar, tool
// bar and status bar are untouched by it.
//
// Out of PreviewWindow because none of this is about editing: which dock
// exists, the shipped default arrangement, the per-dock headers that fold into
// a tab strip, and four workarounds Qt's dock layout turned out to need (each
// explained where it is made, in DockHost.cpp). All of it had grown back into
// the largest class in the program after the splitters it replaced had been
// taken out.
//
// **It arranges panes and decides nothing about them.** Which panes a
// workspace shows reads the grading target, the mixer and the viewer well,
// which are the window's, so PreviewWindow::setWorkspace still owns that rule.
// This keeps each workspace's arrangement and gives it back when asked.
#pragma once

#include <QBasicTimer>
#include <QByteArray>
#include <QMainWindow>
#include <QString>
#include <array>
#include <cstddef>
#include <cstdint>

class QDockWidget;
class QSettings;

namespace zaro::app {

class DockHost : public QMainWindow {
public:
    /// The nine panels that can be dragged anywhere, tabbed together or
    /// floated. Everything else in the window stays a plain sub-widget of one
    /// of these (the mixer and the shot strip inside Program, for instance)
    /// rather than becoming independently dockable.
    ///
    /// In the order the Panes menu lists them.
    enum class Pane : std::uint8_t {
        Bin,
        Palette,
        AudioSide,
        Program,
        Effects,
        GradeChain,
        Channel,
        Scopes,
        Timeline,
    };
    static constexpr std::size_t kPaneCount = 9;

    explicit DockHost(QWidget* parent);

    /// Wrap one panel in its dock: a title, the content, and the panel's own
    /// row lifted into the header (see `chrome::liftFirstRow`), if it has one.
    /// Closeable unless `closable` is false. Each pane is added once.
    QDockWidget* addPane(Pane pane, const QString& title, QWidget* content, bool closable = true,
                         QWidget* headerTools = nullptr);

    [[nodiscard]] QDockWidget* dock(Pane pane) const {
        return docks_[static_cast<std::size_t>(pane)];
    }
    /// All nine, in one place, so code that means "every dock" says so once.
    /// Two call sites hand-listing the same nine pointers is how
    /// `setGradeTarget` was once left toggling the bin's panel instead of its
    /// dock: one list was updated and the other was not.
    [[nodiscard]] const std::array<QDockWidget*, kPaneCount>& docks() const { return docks_; }

    /// Once every pane has been added: lay out the default arrangement and
    /// start keeping the headers and the focus accent in step with it.
    void finishPanes();

    /// Rebuild the shipped default arrangement, for a first run, for
    /// "reset-panels" and for choosing a layout.
    void applyDefaultLayout();

    /// Bring the headers into line with the tab groups, once Qt has finished
    /// whatever rearrangement is under way. See `syncHeaders`.
    void syncHeadersLater();

    /// Where a workspace's arrangement is kept in the settings.
    ///
    /// One key per workspace, holding one `saveState()` blob for the whole
    /// host -- which pane is where, tabbed with what, floating and at what
    /// geometry -- keyed by each dock's object name rather than by its
    /// position in a list. Retiring a stale layout after a real change to the
    /// docks is `kDockStateVersion`'s job (DockHost.cpp), not this string's.
    static QString settingsKey(const QString& workspace);
    void saveLayout(QSettings& settings, const QString& workspace) const;
    /// Put that workspace's saved arrangement back (see restoreArrangement).
    /// One with nothing saved keeps the panes where they are.
    ///
    /// Before the window has been shown this only remembers what to restore:
    /// the arrangement is fitted to the host's size, which is not the real one
    /// until then. showEvent takes it up.
    void restoreLayout(const QSettings& settings, const QString& workspace);

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void timerEvent(QTimerEvent* event) override;

private:
    /// Every pane out of the layout, then `state` restored in its place.
    void restoreArrangement(const QByteArray& state);
    /// Apply a restore that was waiting for the window's size, and go on
    /// re-applying it for a moment while that size settles.
    void takePending();
    /// Hide the per-dock header on any dock sharing a tab strip with another
    /// shown one -- the strip is that group's header -- and show it again on a
    /// dock alone in its group, or floating.
    void syncHeaders();
    /// A tab has been pulled off its strip with the pointer still down: float
    /// its dock and carry on dragging it by its header.
    void dragOut(QDockWidget* dock);
    /// Mark the dock that holds the keyboard focus, for the accent on its
    /// header and card.
    void trackFocus(QWidget* now);

    std::array<QDockWidget*, kPaneCount> docks_{};

    /// Waiting: a restore was asked for before the first show. Settling: it has
    /// been applied, and is applied again on each resize until `settle_` fires.
    enum class Pending : std::uint8_t { None, Waiting, Settling };
    Pending pending_{Pending::None};
    QByteArray pendingState_;
    QBasicTimer settle_;
    bool shownOnce_{false};
    bool applying_{false};
};

}  // namespace zaro::app
