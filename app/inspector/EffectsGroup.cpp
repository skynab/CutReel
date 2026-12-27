#include "inspector/EffectsGroup.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <algorithm>
#include <utility>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"

namespace zaro::app::inspector {

EffectsGroup::EffectsGroup(QWidget* panel) : ClipGroup{panel} {
    list_ = new QListWidget(panel);
    list_->setObjectName("effect-list");
    list_->setMaximumHeight(90);
    kind_ = new QComboBox(panel);
    kind_->setObjectName("effect-kind");
    for (const model::EffectKind kind : model::allEffectKinds()) {
        kind_->addItem(QString::fromUtf8(model::toString(kind)), static_cast<int>(kind));
    }
    add_ = new QPushButton("Add", panel);
    add_->setObjectName("effect-add");
    remove_ = new QPushButton("Remove", panel);
    up_ = new QPushButton("Up", panel);
    down_ = new QPushButton("Down", panel);
    enabled_ = new QCheckBox("Enabled", panel);
    enabled_->setObjectName("effect-enabled");

    auto* box = new QGroupBox("Effects", panel);
    auto* form = new QFormLayout(box);
    form->addRow(list_);
    auto* addRowWidget = new QWidget(panel);
    auto* addLayout = new QHBoxLayout(addRowWidget);
    addLayout->setContentsMargins(0, 0, 0, 0);
    addLayout->addWidget(kind_, 1);
    addLayout->addWidget(add_);
    form->addRow(addRowWidget);
    auto* orderRow = new QWidget(panel);
    auto* orderLayout = new QHBoxLayout(orderRow);
    orderLayout->setContentsMargins(0, 0, 0, 0);
    orderLayout->addWidget(up_);
    orderLayout->addWidget(down_);
    orderLayout->addWidget(remove_);
    form->addRow(orderRow);
    form->addRow(enabled_);
    for (int i = 0; i < kMaxParams; ++i) {
        const auto slot = static_cast<std::size_t>(i);
        paramLabels_[slot] = new QLabel(panel);
        paramSpins_[slot] = makeSpin(0.0, 1.0, 0.1, 3);
        paramSpins_[slot]->setObjectName(QString("effect-param-%1").arg(i));

        // The same two diamonds every other animatable row has, so an effect
        // parameter animates the way a position does rather than being a
        // parameter people have to learn is different.
        auto* stopwatch = new QToolButton(panel);
        stopwatch->setText(QString::fromUtf8("⏱"));
        stopwatch->setCheckable(true);
        stopwatch->setAutoRaise(true);
        stopwatch->setToolTip("Animate this parameter");
        stopwatch->setObjectName(QString("effect-stopwatch-%1").arg(i));
        auto* keyframe = new QToolButton(panel);
        keyframe->setText(QString::fromUtf8("◆"));
        keyframe->setCheckable(true);
        keyframe->setAutoRaise(true);
        keyframe->setToolTip("Keyframe at the playhead");
        keyframe->setObjectName(QString("effect-keyframe-%1").arg(i));
        const int side = stopwatch->fontMetrics().height() + 8;
        for (QToolButton* button : {stopwatch, keyframe}) {
            button->setFixedSize(side, side);
        }
        paramStopwatches_[slot] = stopwatch;
        paramKeyframes_[slot] = keyframe;

        auto* line = new QWidget(panel);
        auto* row = new QHBoxLayout(line);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(4);
        row->addWidget(stopwatch);
        row->addWidget(keyframe);
        row->addWidget(paramSpins_[slot], 1);
        form->addRow(paramLabels_[slot], line);

        connect(paramSpins_[slot], &QDoubleSpinBox::valueChanged, this, [this] { push(); });
        connect(stopwatch, &QToolButton::clicked, this,
                [this, i](bool on) { toggleAnimated(i, on); });
        connect(keyframe, &QToolButton::clicked, this, [this, i] { toggleKeyframe(i); });
    }
    group_ = box;
    box->setObjectName("inspector-group-effects");

    connect(add_, &QPushButton::clicked, this, [this] {
        const model::Clip* clip = selectedClip();
        if (clip == nullptr) {
            return;
        }
        std::vector<model::Effect> stack = clip->effects;
        model::Effect added;
        added.kind = static_cast<model::EffectKind>(kind_->currentData().toInt());
        // Appended rather than inserted at the selection: an effect goes on top
        // of what is there, which is what "add" means everywhere else.
        stack.push_back(added);
        const auto last = static_cast<int>(stack.size()) - 1;
        if (apply(stack)) {
            {
                const QSignalBlocker quiet{list_};
                list_->addItem(QString::fromUtf8(model::toString(added.kind)));
                list_->setCurrentRow(last);
            }
            showStack();
        }
    });
    connect(remove_, &QPushButton::clicked, this, [this] {
        const model::Clip* clip = selectedClip();
        const int row = list_->currentRow();
        if (clip == nullptr || row < 0 || row >= static_cast<int>(clip->effects.size())) {
            return;
        }
        std::vector<model::Effect> stack = clip->effects;
        stack.erase(stack.begin() + row);
        if (apply(stack)) {
            list_->setCurrentRow(std::min(row, static_cast<int>(stack.size()) - 1));
            showStack();
        }
    });
    const auto move = [this](int delta) {
        const model::Clip* clip = selectedClip();
        const int row = list_->currentRow();
        const int to = row + delta;
        if (clip == nullptr || row < 0 || to < 0 || to >= static_cast<int>(clip->effects.size())) {
            return;
        }
        std::vector<model::Effect> stack = clip->effects;
        std::swap(stack[static_cast<std::size_t>(row)], stack[static_cast<std::size_t>(to)]);
        if (apply(stack)) {
            list_->setCurrentRow(to);
            showStack();
        }
    };
    connect(up_, &QPushButton::clicked, this, [move] { move(-1); });
    connect(down_, &QPushButton::clicked, this, [move] { move(1); });
    connect(list_, &QListWidget::currentRowChanged, this, [this] { showStack(); });
    connect(enabled_, &QCheckBox::toggled, this, [this] { push(); });
}

void EffectsGroup::clearControls() {
    list_->clear();
    showStack();
}

void EffectsGroup::fillControls(const model::Clip& /*clip*/) {
    // From the selection rather than from the argument, because `showStack` is
    // also what the list and the buttons call, and they have no clip to hand.
    showStack();
}

bool EffectsGroup::apply(const std::vector<model::Effect>& stack) {
    if (commands_ == nullptr || !clip_.isValid()) {
        return false;
    }
    auto built = edit::makeSetEffects(*project_, {sequenceId_, track_}, clip_, stack);
    if (!built) {
        return false;
    }
    commands_->execute(*project_, std::move(*built));
    emit edited();
    return true;
}

void EffectsGroup::showStack() {
    const model::Clip* clip = selectedClip();
    const bool wasFilling = filling_;
    filling_ = true;

    const int wanted = list_->currentRow();
    {
        // Blocked while rebuilding: clearing a list emits currentRowChanged,
        // which is wired back to this function -- so without this it re-enters
        // itself halfway through, having already thrown away the selection it
        // is in the middle of restoring.
        const QSignalBlocker quiet{list_};
        list_->clear();
        if (clip != nullptr) {
            for (const model::Effect& effect : clip->effects) {
                QString label = QString::fromUtf8(model::toString(effect.kind));
                if (!effect.enabled) {
                    label += " (off)";
                }
                list_->addItem(label);
            }
            if (wanted >= 0 && wanted < static_cast<int>(clip->effects.size())) {
                list_->setCurrentRow(wanted);
            }
        }
    }

    const int row = list_->currentRow();
    const model::Effect* chosen =
        clip != nullptr && row >= 0 && row < static_cast<int>(clip->effects.size())
            ? &clip->effects[static_cast<std::size_t>(row)]
            : nullptr;
    enabled_->setChecked(chosen != nullptr && chosen->enabled);
    enabled_->setEnabled(chosen != nullptr);
    remove_->setEnabled(chosen != nullptr);
    up_->setEnabled(chosen != nullptr && row > 0);
    down_->setEnabled(clip != nullptr && chosen != nullptr &&
                      row + 1 < static_cast<int>(clip->effects.size()));

    std::size_t shown = 0;
    if (chosen != nullptr) {
        for (const model::EffectParamInfo& info : model::parametersOf(chosen->kind)) {
            if (shown >= static_cast<std::size_t>(kMaxParams)) {
                break;
            }
            QLabel* label = paramLabels_[shown];
            QDoubleSpinBox* spin = paramSpins_[shown];
            QString name = QString::fromUtf8(model::toString(info.param));
            name[0] = name[0].toUpper();
            label->setText(name);
            spin->setRange(info.minimum, info.maximum);
            spin->setSingleStep(info.step);
            paramOf_[shown] = info.param;

            // The value at the playhead, not the static one: an animated
            // parameter reads differently on every frame, and a control showing
            // the value it had before it was animated is a control that lies.
            const model::Clip* owner = selectedClip();
            const double seconds = owner != nullptr ? owner->sourceSecondsAt(position_) : 0.0;
            spin->setValue(chosen->valueAt(info.param, seconds));

            const bool animated = chosen->isAnimated(info.param);
            const auto when = keyframeTime();
            paramStopwatches_[shown]->setChecked(animated);
            paramStopwatches_[shown]->setEnabled(when.has_value());
            paramKeyframes_[shown]->setEnabled(animated && when.has_value());
            paramKeyframes_[shown]->setChecked(animated && when.has_value() &&
                                               chosen->curve(info.param)->at(*when) != nullptr);

            label->setVisible(true);
            spin->setVisible(true);
            paramStopwatches_[shown]->setVisible(true);
            paramKeyframes_[shown]->setVisible(true);
            ++shown;
        }
    }
    for (std::size_t i = shown; i < static_cast<std::size_t>(kMaxParams); ++i) {
        paramLabels_[i]->setVisible(false);
        paramSpins_[i]->setVisible(false);
        paramStopwatches_[i]->setVisible(false);
        paramKeyframes_[i]->setVisible(false);
    }

    filling_ = wasFilling;
}

void EffectsGroup::toggleAnimated(int row, bool on) {
    const model::Clip* clip = selectedClip();
    const int chosen = list_->currentRow();
    const auto when = keyframeTime();
    if (filling_ || clip == nullptr || !when.has_value() || chosen < 0 ||
        chosen >= static_cast<int>(clip->effects.size())) {
        showStack();  // put the button back where the model says it is
        return;
    }
    const model::EffectParam param = paramOf_[static_cast<std::size_t>(row)];

    std::vector<model::Effect> stack = clip->effects;
    model::Effect& effect = stack[static_cast<std::size_t>(chosen)];
    const double showing = effect.valueAt(param, clip->sourceSecondsAt(position_));
    if (on) {
        model::Keyframe key;
        key.time = *when;
        key.value = showing;
        effect.animation[param].set(key);
    } else {
        effect.animation.erase(param);
        effect.setValue(param, showing);
    }
    if (apply(stack)) {
        commands_->breakMerge();
        showStack();
        emit keyframesChanged();
    }
}

void EffectsGroup::toggleKeyframe(int row) {
    const model::Clip* clip = selectedClip();
    const int chosen = list_->currentRow();
    const auto when = keyframeTime();
    if (filling_ || clip == nullptr || !when.has_value() || chosen < 0 ||
        chosen >= static_cast<int>(clip->effects.size())) {
        showStack();
        return;
    }
    const model::EffectParam param = paramOf_[static_cast<std::size_t>(row)];
    if (!clip->effects[static_cast<std::size_t>(chosen)].isAnimated(param)) {
        // A keyframe on a parameter that is not animated has nowhere to go.
        // Rather than quietly turning animation on, the button is inert until
        // the stopwatch is -- which is what makes the two mean different things.
        showStack();
        return;
    }

    std::vector<model::Effect> stack = clip->effects;
    model::Effect& effect = stack[static_cast<std::size_t>(chosen)];
    model::Curve& curve = effect.animation[param];
    if (curve.at(*when) != nullptr) {
        curve.removeAt(*when);
        if (curve.empty()) {
            // The last keyframe gone is no animation, and a curve with nothing
            // in it must not linger as a parameter that reads zero everywhere.
            effect.animation.erase(param);
        }
    } else {
        model::Keyframe key;
        key.time = *when;
        key.value = effect.valueAt(param, clip->sourceSecondsAt(position_));
        curve.set(key);
    }
    if (apply(stack)) {
        commands_->breakMerge();
        showStack();
        emit keyframesChanged();
    }
}

void EffectsGroup::push() {
    const model::Clip* clip = selectedClip();
    const int row = list_->currentRow();
    if (filling_ || clip == nullptr || row < 0 || row >= static_cast<int>(clip->effects.size())) {
        return;
    }
    std::vector<model::Effect> stack = clip->effects;
    model::Effect& chosen = stack[static_cast<std::size_t>(row)];
    chosen.enabled = enabled_->isChecked();

    const auto when = keyframeTime();
    std::size_t index = 0;
    bool keyed = false;
    for (const model::EffectParamInfo& info : model::parametersOf(chosen.kind)) {
        if (index >= static_cast<std::size_t>(kMaxParams)) {
            break;
        }
        const double typed = paramSpins_[index]->value();
        if (chosen.isAnimated(info.param)) {
            // Editing an animated parameter writes a keyframe at the playhead
            // rather than a static value nothing would read. Anything else
            // means turning a knob and watching the number spring back the
            // moment the playhead moves.
            if (when.has_value()) {
                model::Keyframe key;
                key.time = *when;
                key.value = typed;
                chosen.animation[info.param].set(key);
                keyed = true;
            }
        } else {
            chosen.setValue(info.param, typed);
        }
        ++index;
    }
    if (apply(stack)) {
        showStack();
        if (keyed) {
            emit keyframesChanged();
        }
    }
}

}  // namespace zaro::app::inspector
