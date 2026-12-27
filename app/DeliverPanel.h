#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QWidget>
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#include "zaro/core/model/AudioRole.h"
#include "zaro/core/model/Project.h"
#include "zaro/core/time/RationalTime.h"
#include "zaro/platform/ffmpeg/FFmpegRender.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSlider;
class QVBoxLayout;

#include "zaro/ui/SequenceBinding.h"

namespace zaro::app {

class PillSwitch;

/// The Deliver workspace: what gets made, where it goes, and what is rendering.
///
/// Three columns, as the design has them -- presets, the settings for the one
/// that is picked, and the render queue. Everything on screen is something the
/// renderer actually honours: a menu offering a resolution or a frame rate this
/// program cannot change would be a promise the file then breaks, so the
/// sequence's own numbers are shown as facts rather than as controls.
class DeliverPanel : public QWidget, public ui::SequenceBound {
    Q_OBJECT

public:
    explicit DeliverPanel(QWidget* parent = nullptr);
    ~DeliverPanel() override;

    /// Neither is owned. The project is read when a job is queued, not when it
    /// renders -- see `queueCurrent`.
    void bind(const ui::SequenceBinding& binding) override;
    void setPlayhead(const time::RationalTime& position);

    /// Re-read what the sequence says: its size, its rate, its output curve.
    void refresh();

    /// Put the current settings on the queue as a job.
    void queueCurrent();
    /// Start rendering, or stop what is rendering now.
    void toggleRendering();
    [[nodiscard]] bool rendering() const noexcept { return rendering_; }
    /// One line for the window's status bar.
    [[nodiscard]] QString statusSummary() const;
    /// What the tool bar shows while this workspace is up.
    [[nodiscard]] QString rangeSummary() const;

    /// Where the next queued job writes. For the self-test, which cannot use a
    /// file dialog, and for anything else that wants to aim the panel.
    void setDestination(const QString& folder, const QString& name);
    /// Pick the preset of this name, as clicking it would. False when there is
    /// none: for the self-test, like `setDestination`.
    bool choosePreset(const QString& name);
    [[nodiscard]] int queueLength() const { return static_cast<int>(jobs_.size()); }
    /// How many jobs finished cleanly.
    [[nodiscard]] int finishedCount() const;
    /// The last thing a job said, which is where a failure's reason ends up.
    [[nodiscard]] QString lastMessage() const;

signals:
    /// The queue, or what it is doing, changed: the window's chrome follows it.
    void queueChanged();

protected:
    /// Re-read the sequence on the way in.
    ///
    /// This panel is a page of a stack and the sequence can change while
    /// another page is up -- a resize, most of all, which is the one edit that
    /// changes what the settings here are settings *for*. Without this the
    /// Resolution menu would go on offering the ladder for a size the sequence
    /// no longer is.
    void showEvent(QShowEvent* event) override;

private:
    struct Preset;
    struct Job;

    void buildPresets(QVBoxLayout* into);
    void buildSettings(QVBoxLayout* into);
    void buildQueue(QVBoxLayout* into);

    void applyPreset(int index);
    void updateDerived();
    void rebuildQueueView();
    void startNext();
    void jobProgress(std::size_t index, std::int64_t done, std::int64_t total, double elapsed);
    void jobFinished(std::size_t index, bool ok, const QString& message);
    void stopCurrent();
    void chooseFolder();

    [[nodiscard]] const model::Sequence* sequence() const;
    /// The range the Range control asks for, as a start frame and a count.
    [[nodiscard]] std::pair<std::int64_t, std::int64_t> chosenRange() const;
    [[nodiscard]] std::int64_t bitRate() const;
    [[nodiscard]] std::string outputPath() const;
    /// What the current settings make: a movie, a picture per frame, or the
    /// sound alone. The renderer's own answer for the path, so the panel and
    /// the file cannot disagree.
    [[nodiscard]] platform::ffmpeg::OutputKind outputKind() const;
    /// Whether the next job is the sound split by role, a file each, rather
    /// than one mix. Only sound alone can be: a movie has one sound track, and
    /// a picture sequence none.
    [[nodiscard]] bool deliversStems() const;
    /// The roles the chosen range has sound of: one stem each.
    [[nodiscard]] std::vector<model::AudioRole> stemRoles() const;
    /// What the current file, codec and coverage can be written at: the
    /// encoder's own answer, so the menu cannot offer a depth that will not
    /// open. Nothing for sound alone.
    [[nodiscard]] platform::ffmpeg::PictureDepths pictureDepths() const;
    /// The depth the next job asks for: zero when it is the file's own, so an
    /// export at the depth it always had takes exactly the path it always took,
    /// the smart-render copy included.
    [[nodiscard]] std::int32_t chosenDepth() const;
    /// Where one role's stem goes: beside the mix, named for its role.
    [[nodiscard]] std::string stemPath(model::AudioRole role) const;
    /// Whether the current settings make a file that can hold transparency:
    /// ProRes in a MOV, or a PNG or TIFF sequence.
    [[nodiscard]] bool canKeepAlpha() const;
    /// Whether the next job keeps it: asked for, and possible.
    [[nodiscard]] bool keepsAlpha() const;
    /// The size the file will be written at, in pixels.
    ///
    /// The sequence's own size unless the Resolution menu says otherwise; the
    /// menu offers reductions only, since enlarging a delivery invents detail
    /// that was never shot.
    [[nodiscard]] std::pair<std::int32_t, std::int32_t> outputResolution() const;
    /// Refill the Resolution menu for the sequence's shape and size.
    ///
    /// Does nothing while the size it was last built for still holds, because
    /// rebuilding it would throw away whatever the user picked.
    void rebuildResolutions();

    const model::Project* project_{nullptr};
    model::SequenceId sequenceId_;
    time::RationalTime playhead_{};

    std::vector<Preset> presets_;
    std::vector<QListWidget*> presetLists_;
    int preset_{0};

    QLabel* presetName_{nullptr};
    QLabel* presetDescription_{nullptr};
    QLabel* estimateSize_{nullptr};
    QLabel* estimateBitrate_{nullptr};
    QLabel* estimateDuration_{nullptr};
    QLabel* estimateColour_{nullptr};

    QLineEdit* fileName_{nullptr};
    QLineEdit* folder_{nullptr};
    QLabel* fullPath_{nullptr};

    QComboBox* container_{nullptr};
    QComboBox* codec_{nullptr};
    QComboBox* resolution_{nullptr};
    /// The sequence size the Resolution menu was last filled in for, so it is
    /// refilled when the sequence changes and left alone when it has not.
    std::int32_t builtForWidth_{0};
    std::int32_t builtForHeight_{0};
    QLabel* frameRate_{nullptr};
    QLabel* depth_{nullptr};
    /// In place of `depth_` when the file can be written at more than one
    /// depth: 8 or 16 bits for PNG and TIFF, 8 or 10 for an H.264 or H.265
    /// whose encoder was built for both.
    QComboBox* depthChoice_{nullptr};
    PillSwitch* alphaOn_{nullptr};
    QSlider* quality_{nullptr};
    QLabel* qualityName_{nullptr};
    QLabel* qualityRate_{nullptr};

    PillSwitch* audioOn_{nullptr};
    PillSwitch* stemsOn_{nullptr};
    QComboBox* audioCodec_{nullptr};
    QLabel* audioChannels_{nullptr};
    QLabel* audioRate_{nullptr};
    QLabel* loudness_{nullptr};

    PillSwitch* smartRender_{nullptr};
    PillSwitch* useGpu_{nullptr};
    PillSwitch* revealWhenDone_{nullptr};

    std::vector<QWidget*> rangeButtons_;
    int range_{0};

    QLabel* queueSummary_{nullptr};
    QVBoxLayout* queueLayout_{nullptr};
    QLabel* machineSpace_{nullptr};
    QLabel* machineJob_{nullptr};
    QLabel* machineSpeed_{nullptr};

    std::vector<std::unique_ptr<Job>> jobs_;
    bool rendering_{false};
    /// The job the worker is on, or -1.
    int active_{-1};

    /// How long since the queue's cards were last rebuilt, so progress from a
    /// render that reports every frame does not rebuild them every frame.
    QElapsedTimer progressClock_;

    std::thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> shuttingDown_{false};
};

}  // namespace zaro::app
