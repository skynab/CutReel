#include "DockHost.h"

#include <QApplication>
#include <QBasicTimer>
#include <QContextMenuEvent>
#include <QDockWidget>
#include <QFrame>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QResizeEvent>
#include <QSet>
#include <QSettings>
#include <QShowEvent>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cassert>
#include <functional>

#include "chrome/Widgets.h"

namespace zaro::app {
namespace {

/// Passed to `saveState()`/`restoreState()` alongside each workspace's blob.
/// `restoreState` refuses a blob saved under a different version on its own,
/// so a real change to which docks exist or how they nest is retired by
/// bumping this number, the same way the old `-vN` suffix on the settings key
/// had to be bumped by hand.
constexpr int kDockStateVersion = 1;

/// What each pane's dock is called, in `DockHost::Pane` order.
///
/// These are stored, not just displayed: `saveState()`/`restoreState()` key a
/// dock by its object name, and an unnamed or renamed dock is one they
/// silently fail to restore -- every saved arrangement would lose it. Retire a
/// layout with `kDockStateVersion` instead of renaming anything here.
constexpr std::array<const char*, DockHost::kPaneCount> kObjectNames{
    "dock-bin",         "dock-palette", "dock-audio-side", "dock-program",  "dock-effects",
    "dock-grade-chain", "dock-channel", "dock-scopes",     "dock-timeline",
};

/// Right-click and double-click on the tabs of a tabbed dock group.
///
/// Qt's own way to pull a tab out -- drag it clear of the strip -- did not
/// start a drag here when tried (measured: a vertical and a diagonal drag out
/// of the strip both only reordered or selected the tab), which left a panel
/// docked onto another one with no way to separate them once its own header
/// was folded into the strip. So the strip gets a menu (Float, Close) and
/// double-click floats, the same gesture a header already answers to.
class DockTabBarFilter : public QObject {
public:
    DockTabBarFilter(std::function<QDockWidget*(quintptr)> resolve,
                     std::function<void(QDockWidget*)> dragOut, QObject* parent)
        : QObject{parent}, resolve_{std::move(resolve)}, dragOut_{std::move(dragOut)} {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        auto* bar = qobject_cast<QTabBar*>(watched);
        if (bar == nullptr) {
            return false;
        }
        if (synthesizing_) {
            return false;
        }
        if (event->type() == QEvent::MouseButtonPress) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            pressed_ = mouse->button() == Qt::LeftButton
                           ? dockAt(bar, bar->tabAt(mouse->position().toPoint()))
                           : nullptr;
            pulledOff_ = false;
        } else if (event->type() == QEvent::MouseMove && pressed_ != nullptr) {
            // Pulled clear of the strip, up or down: Qt's own version of this
            // never started (see the class comment), so this is it. A sideways
            // drag stays with the tab bar, which reorders the tabs.
            const QPoint pos = static_cast<QMouseEvent*>(event)->position().toPoint();
            constexpr int kPast = 12;
            if (!pulledOff_ && (pos.y() < -kPast || pos.y() > bar->height() + kPast)) {
                pulledOff_ = true;
                // The strip is mid-way through moving a tab; let it finish
                // before it loses the tab, or it is left thinking a drag is on.
                QMouseEvent release(QEvent::MouseButtonRelease, QPointF{pos},
                                    QPointF{bar->mapToGlobal(pos)}, Qt::LeftButton, Qt::NoButton,
                                    Qt::NoModifier);
                synthesizing_ = true;
                QCoreApplication::sendEvent(bar, &release);
                synthesizing_ = false;
                dragOut_(pressed_);
            }
            if (pulledOff_) {
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonRelease && pulledOff_) {
            pulledOff_ = false;
            return true;
        }
        if (event->type() == QEvent::MouseButtonDblClick) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (QDockWidget* dock = dockAt(bar, bar->tabAt(mouse->position().toPoint()))) {
                floatLater(dock, mouse->globalPosition().toPoint());
                return true;
            }
        } else if (event->type() == QEvent::ContextMenu) {
            auto* menu = static_cast<QContextMenuEvent*>(event);
            QDockWidget* dock = dockAt(bar, bar->tabAt(menu->pos()));
            if (dock == nullptr) {
                return false;
            }
            QMenu popup;
            QAction* floatIt = popup.addAction(QObject::tr("Float"));
            QAction* close = popup.addAction(QObject::tr("Close"));
            close->setEnabled(dock->features().testFlag(QDockWidget::DockWidgetClosable));
            QAction* chosen = popup.exec(menu->globalPos());
            if (chosen == floatIt) {
                floatLater(dock, menu->globalPos());
            } else if (chosen == close) {
                QTimer::singleShot(0, dock, [dock] { dock->close(); });
            }
            return true;
        }
        return false;
    }

private:
    [[nodiscard]] QDockWidget* dockAt(QTabBar* bar, int index) const {
        return index < 0 ? nullptr : resolve_(bar->tabData(index).value<quintptr>());
    }

    /// Deferred a turn: floating takes the tab out of the very strip whose
    /// event is still being handled.
    static void floatLater(QDockWidget* dock, QPoint where) {
        QTimer::singleShot(0, dock, [dock, where] {
            dock->setFloating(true);
            dock->move(where - QPoint(60, 12));
        });
    }

    std::function<QDockWidget*(quintptr)> resolve_;
    std::function<void(QDockWidget*)> dragOut_;
    QPointer<QDockWidget> pressed_;
    bool pulledOff_{false};
    bool synthesizing_{false};
};

}  // namespace

DockHost::DockHost(QWidget* parent) : QMainWindow{parent} {
    setDockNestingEnabled(true);
    // Without these the bottom dock area only runs under the centre column,
    // stopping short of whatever is docked to the left -- the timeline used
    // to span the full window width under everything, and should still.
    setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
    // The panels are cards floating on a darker well, six pixels apart, as
    // the docking mockup draws them -- the well shows through the gutters
    // (see #dock-host and QMainWindow::separator in Theme.cpp).
    setObjectName("dock-host");
    // A tabbed group's strip belongs above its panel, as the mockup's group
    // headers are; Qt's default puts it underneath.
    setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);
    setContentsMargins(6, 6, 6, 6);
}

QDockWidget* DockHost::addPane(Pane pane, const QString& title, QWidget* content, bool closable,
                               QWidget* headerTools) {
    const auto index = static_cast<std::size_t>(pane);
    assert(docks_[index] == nullptr && "each pane is added once");
    auto* dock = new QDockWidget(title, this);
    dock->setObjectName(QString::fromUtf8(kObjectNames[index]));
    // Wrapped rather than set directly: Qt draws no border on a docked
    // QDockWidget, so the card's lower outline and rounded corners belong to
    // this frame (see #dock-body in Theme.cpp).
    auto* body = new QFrame(dock);
    body->setObjectName("dock-body");
    auto* bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(1, 0, 1, 1);
    bodyLayout->setSpacing(0);
    bodyLayout->addWidget(content);
    dock->setWidget(body);
    QDockWidget::DockWidgetFeatures features =
        QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable;
    if (closable) {
        features |= QDockWidget::DockWidgetClosable;
    }
    dock->setFeatures(features);
    std::function<void()> onClose;
    if (closable) {
        onClose = [dock] { dock->close(); };
    }
    dock->setTitleBarWidget(chrome::buildDockHeader(dock, title, onClose, headerTools));
    docks_[index] = dock;
    return dock;
}

void DockHost::finishPanes() {
    assert(std::ranges::none_of(docks_, [](const QDockWidget* dock) { return dock == nullptr; }) &&
           "every pane is added before finishPanes");
    // The dock a keyboard focus sits inside is the "focused" one: its header
    // underline and card border pick up the accent, as in the mockup.
    connect(qApp, &QApplication::focusChanged, this,
            [this](QWidget*, QWidget* now) { trackFocus(now); });

    applyDefaultLayout();
    // Whenever a dock moves, joins or leaves a tab group, or is shown or hidden.
    // Deferred a turn: Qt has not finished rearranging when these fire.
    const auto resync = [this] { syncHeadersLater(); };
    for (QDockWidget* dock : docks_) {
        connect(dock, &QDockWidget::dockLocationChanged, this, resync);
        connect(dock, &QDockWidget::topLevelChanged, this, resync);
        connect(dock, &QDockWidget::visibilityChanged, this, resync);
    }
    connect(this, &QMainWindow::tabifiedDockWidgetActivated, this, resync);
}

void DockHost::trackFocus(QWidget* now) {
    QDockWidget* focused = nullptr;
    for (QWidget* w = now; w != nullptr && focused == nullptr; w = w->parentWidget()) {
        focused = qobject_cast<QDockWidget*>(w);
    }
    if (focused == nullptr) {
        return;
    }
    for (QDockWidget* dock : docks_) {
        const bool on = dock == focused;
        if (dock->property("focused").toBool() == on) {
            continue;
        }
        dock->setProperty("focused", on);
        // Only the header's own widgets and the card itself: the panel
        // inside has nothing keyed to this property, and re-polishing a
        // whole inspector on every click would be pure cost.
        QList<QWidget*> restyle{dock, dock->widget()};
        if (QWidget* header = dock->titleBarWidget()) {
            restyle << header << header->findChildren<QWidget*>();
        }
        for (QWidget* w : restyle) {
            w->style()->unpolish(w);
            w->style()->polish(w);
        }
    }
}

void DockHost::dragOut(QDockWidget* dock) {
    // Deferred a turn: floating takes the tab out of the strip whose event is
    // still being handled.
    QTimer::singleShot(0, dock, [dock] {
        dock->setFloating(true);
        // The full header, at once: syncHeaders waits for the button to come
        // up, and the drag is carried by this header.
        if (QWidget* header = dock->titleBarWidget()) {
            header->setProperty("collapsed", false);
            header->setVisible(true);
            for (const char* name : {"dock-header-tab", "dock-header-close"}) {
                if (QWidget* part = header->findChild<QWidget*>(name)) {
                    part->setVisible(true);
                }
            }
            header->updateGeometry();
        }
        // Once the floating window has been laid out and shown.
        QTimer::singleShot(30, dock, [dock] { chrome::beginDockDrag(dock, QPoint{60, 15}); });
    });
}

void DockHost::syncHeadersLater() {
    QTimer::singleShot(0, this, [this] { syncHeaders(); });
}

void DockHost::syncHeaders() {
    // Qt makes a tab strip when a group forms and drops it when it dissolves,
    // so this is where a new one is found (see DockTabBarFilter).
    for (QTabBar* bar : findChildren<QTabBar*>(QString{}, Qt::FindDirectChildrenOnly)) {
        // Otherwise a long tab name is cut short ("Grade Ch...") with the
        // strip empty beside it.
        bar->setElideMode(Qt::ElideNone);
        if (!bar->property("dockTabHook").toBool()) {
            bar->setProperty("dockTabHook", true);
            bar->installEventFilter(new DockTabBarFilter(
                [this](quintptr id) -> QDockWidget* {
                    for (QDockWidget* dock : docks_) {
                        if (reinterpret_cast<quintptr>(dock) == id) {
                            return dock;
                        }
                    }
                    return nullptr;
                },
                [this](QDockWidget* dock) { dragOut(dock); }, bar));
        }
    }
    // Never mid-drag: querying tab groups while Qt holds a gap item in place
    // of the dragged dock crashed inside QMainWindow's layout (Qt6Widgets,
    // access violation, redocking panes). Try again once the button is up.
    if (QApplication::mouseButtons() != Qt::NoButton) {
        QTimer::singleShot(50, this, [this] { syncHeaders(); });
        return;
    }
    for (QDockWidget* dock : docks_) {
        QWidget* header = dock->titleBarWidget();
        if (header == nullptr) {
            continue;
        }
        // "Checked" rather than visible: the tabs behind the current one are
        // hidden by Qt but still logically shown, while a dock a workspace
        // has put away is unchecked.
        bool sharesStrip = false;
        for (QDockWidget* other : tabifiedDockWidgets(dock)) {
            sharesStrip = sharesStrip || other->toggleViewAction()->isChecked();
        }
        // Three states. Alone (or floating) the header is whole. Sharing a
        // tab strip, the strip already names the panel and closes it, so the
        // name and close button go -- and a header with a panel's own row
        // lifted into it (see chrome::liftFirstRow) keeps just that row,
        // since the panel is unusable without it; one without folds away.
        const bool whole = dock->isFloating() || !sharesStrip;
        const bool keepRow = !whole && header->property("hasTools").toBool();
        const bool show = whole || keepRow;
        header->setVisible(show);
        for (const char* name : {"dock-header-tab", "dock-header-close"}) {
            if (QWidget* part = header->findChild<QWidget*>(name)) {
                part->setVisible(whole);
            }
        }
        // Hidden is not enough: the dock still reserves the header's
        // sizeHint for its title area, leaving a blank band under the tab
        // strip (see DockHeader in Widgets.cpp).
        header->setProperty("collapsed", !show);
        header->updateGeometry();
    }
}

void DockHost::applyDefaultLayout() {
    QDockWidget* const bin = dock(Pane::Bin);
    QDockWidget* const palette = dock(Pane::Palette);
    QDockWidget* const audioSide = dock(Pane::AudioSide);
    QDockWidget* const program = dock(Pane::Program);
    QDockWidget* const effects = dock(Pane::Effects);
    QDockWidget* const gradeChain = dock(Pane::GradeChain);
    QDockWidget* const channel = dock(Pane::Channel);
    QDockWidget* const scopes = dock(Pane::Scopes);
    QDockWidget* const timeline = dock(Pane::Timeline);

    // A floating dock ignores addDockWidget/splitDockWidget silently rather
    // than rejoining the layout -- measured directly, driving reset-panels
    // on a panel that had been dragged out left it floating right where it
    // was, the one case "reset" most needs to undo. Un-floating every dock
    // first, before rebuilding the arrangement below, is what makes this
    // call a real reset rather than one that works only when nothing has
    // been pulled out.
    // Which were up going in: removing a dock from the layout hides it, and
    // what the workspace has put away has to stay away while the arrangement
    // is sized (below) -- shown for the sizing and hidden afterwards, a
    // hidden group's minimum height still counted and grew the whole window
    // past the screen, taking the timeline with it.
    QSet<QDockWidget*> wasUp;
    for (QDockWidget* dock : docks_) {
        if (!dock->isHidden()) {
            wasUp.insert(dock);
        }
        dock->setFloating(false);
    }
    // Then out of the layout altogether, so what is built below starts from
    // an empty tree rather than being grafted onto whatever grouping the
    // panes were dragged into -- the state the restoreState below, and one
    // that crashed, would otherwise have to make sense of. They come back
    // visible or not by the workspace's own rules (PreviewWindow::setWorkspace)
    // and the show() below.
    for (QDockWidget* dock : docks_) {
        removeDockWidget(dock);
    }
    // A first-pass approximation of the old fixed arrangement -- audio side
    // | palette | bin, tabbed together since at most one of the three is
    // ever visible in a given workspace; the viewer; the grade chain over
    // the parameters, tabbed with scopes and the channel strip; the timeline
    // the full width of the bottom. Not a pixel-parity goal, just somewhere
    // sane to start before anybody has dragged anything.
    addDockWidget(Qt::LeftDockWidgetArea, bin);
    splitDockWidget(bin, program, Qt::Horizontal);
    splitDockWidget(program, gradeChain, Qt::Horizontal);
    splitDockWidget(gradeChain, effects, Qt::Vertical);
    tabifyDockWidget(bin, palette);
    tabifyDockWidget(bin, audioSide);
    tabifyDockWidget(gradeChain, scopes);
    tabifyDockWidget(effects, channel);
    addDockWidget(Qt::BottomDockWidgetArea, timeline);
    // Back up as they were, so `resizeDocks` -- which ignores a hidden dock,
    // and left the timeline a sliver when they were all hidden -- sees the
    // arrangement the workspace will show. The viewer is always up: no
    // workspace puts it away (Audio swaps its picture for the mixer inside
    // the same dock), so nothing else would bring a closed one back.
    for (QDockWidget* dock : docks_) {
        if (wasUp.contains(dock) || dock == program) {
            dock->show();
        }
    }
    // The ratios the deleted splitters' stretch factors used to hold: the
    // viewer three times as wide as either side column, and the panel row
    // three units tall against the timeline's two. `resizeDocks` wants every
    // dock in the split named, not just the one that differs, or the sizes
    // it does not mention are left to whatever Qt's own even split gives
    // them.
    //
    // In pixels, worked out from the host's size. `resizeDocks` takes pixels,
    // not ratios: given {3, 2} it asked for a monitor row three pixels tall,
    // was clamped up to the docks' minimums, and left the split to Qt -- a
    // timeline taller than the monitor row above it, and a viewer no wider
    // than the bin.
    const int wide = std::max(1, width());
    const int tall = std::max(1, height());
    resizeDocks({bin, program, gradeChain}, {wide / 5, (wide * 3) / 5, wide / 5}, Qt::Horizontal);
    resizeDocks({program, timeline}, {(tall * 3) / 5, (tall * 2) / 5}, Qt::Vertical);
    // Built incrementally above, a nested split can be left reporting sane,
    // in-bounds geometry for a dock that still does not actually paint --
    // measured directly, on a column produced by a split-inside-a-split
    // (effects under the grade chain) specifically, on a genuinely fresh
    // settings file. Round-tripping the whole arrangement through
    // `saveState`/`restoreState` once, immediately after building it,
    // forces `QMainWindow` to commit a real layout pass the same way
    // restoring a previously-saved workspace already does -- which is why
    // *that* path never showed the bug, only the from-scratch one.
    restoreState(saveState(kDockStateVersion), kDockStateVersion);
    // Reset Panels run from an already-large custom layout (as opposed to
    // the from-scratch case the round-trip above fixes) can leave stale
    // pixels from the program monitor -- a QRhiWidget -- composited into the
    // backing store where docks now smaller than before used to be: measured
    // directly, the old frame stayed visibly bled across the Grade
    // Chain/Scopes tab strip and the Inspector dock until an unrelated
    // workspace switch forced a genuine full repaint. Nudging the monitor's
    // own size was not enough to reproduce that repaint. Nudging the
    // top-level window's was, but it also briefly un-maximizes a maximized
    // window by a pixel, leaving a sliver of desktop showing at the edge --
    // measured directly as well. This host is a plain child widget, not the
    // top-level, so nudging it forces the same full repaint of the dock area
    // without touching the real window's geometry at all.
    resize(size() + QSize(1, 0));
    resize(size() - QSize(1, 0));
}

QString DockHost::settingsKey(const QString& workspace) {
    return QString("workspace/%1/dock").arg(workspace);
}

void DockHost::saveLayout(QSettings& settings, const QString& workspace) const {
    // A restore still waiting for the window's real size has not been put on
    // screen yet, so what is on screen is the default built in its place.
    // Saving that would replace somebody's arrangement with it -- which is
    // what a project opened and closed again before the window settled (a
    // self-test, a crash on open) would otherwise do.
    if (pending_ == Pending::Waiting) {
        if (!pendingState_.isEmpty()) {
            settings.setValue(settingsKey(workspace), pendingState_);
        }
        return;
    }
    settings.setValue(settingsKey(workspace), saveState(kDockStateVersion));
}

void DockHost::restoreLayout(const QSettings& settings, const QString& workspace) {
    const QByteArray state = settings.value(settingsKey(workspace)).toByteArray();
    if (!shownOnce_) {
        // Not yet: the host is a hundred pixels by thirty until the window is
        // shown, and QMainWindow fits a restored arrangement to whatever size
        // it has at the time. Restored now, a timeline saved 490 pixels tall
        // came back 230 once the window was maximised, with the difference
        // handed to the monitor -- so the Edit somebody launched into was not
        // the Edit the tabs brought back. Taken up in showEvent instead.
        pendingState_ = state;
        pending_ = Pending::Waiting;
        return;
    }
    // A workspace never left before has nothing saved, and keeps the panes
    // where they are with the workspace's own shown. Building the default for
    // it instead grew a window that was not maximised: Audio's default wants
    // more height than an ordinary window has, and the window grew to give it
    // (998 pixels to 1257, measured).
    if (!state.isEmpty()) {
        restoreArrangement(state);
    }
}

void DockHost::restoreArrangement(const QByteArray& state) {
    // Out of the layout first, so the state is restored onto no arrangement
    // at all rather than onto the one the last workspace left: restoring onto
    // panes grouped differently crashed inside QMainWindow::restoreState
    // (September 2026, after panes had been docked together). restoreState
    // finds the docks by name among the host's children and puts back which
    // are shown, so nothing is lost by taking them out.
    for (QDockWidget* dock : docks_) {
        removeDockWidget(dock);
    }
    // Twice. The first puts every pane in its place but lands the sizes as
    // they fall out of the arrangement it replaced -- measured: a timeline
    // saved 470 tall came back 396 -- and the second, onto an arrangement that
    // now matches the state, lands them as saved.
    restoreState(state, kDockStateVersion);
    layout()->activate();
    restoreState(state, kDockStateVersion);
}

void DockHost::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    shownOnce_ = true;
    takePending();
}

void DockHost::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    takePending();
}

void DockHost::takePending() {
    // Not from inside one: applyDefaultLayout ends by nudging the host's size,
    // and the resize that sends would apply it again, without end.
    if (pending_ == Pending::None || !isVisible() || applying_) {
        return;
    }
    applying_ = true;
    // With nothing saved, the default -- built again now, at the size it is
    // for. The one built before the show was fitted to a hundred by thirty.
    if (pendingState_.isEmpty()) {
        applyDefaultLayout();
    } else {
        restoreArrangement(pendingState_);
    }
    applying_ = false;
    // And again on every resize for a moment after. A window being shown
    // maximised can arrive at its size in more than one step, and an
    // arrangement fitted to a step on the way is the same squeeze as one
    // fitted before the show. The same allowance QMainWindow makes for a
    // top-level window restored while hidden.
    pending_ = Pending::Settling;
    settle_.start(150, this);
}

void DockHost::timerEvent(QTimerEvent* event) {
    if (event->timerId() == settle_.timerId()) {
        settle_.stop();
        pending_ = Pending::None;
        pendingState_.clear();
        return;
    }
    QMainWindow::timerEvent(event);
}

}  // namespace zaro::app
