#include "zaro/core/edit/CommandStack.h"

#include <memory>
#include <utility>
#include <vector>

#include "zaro/core/Check.h"

namespace zaro::edit {
namespace {

/// Several commands that are undone and redone as one step.
///
/// What a group becomes when what it gathered cannot merge: a project edit --
/// an import, a new sequence -- beside a sequence edit, or edits to two
/// sequences. Each keeps its own snapshots, so each still restores exactly
/// what it changed; they are simply walked together, forwards to redo and
/// backwards to undo.
class StepGroup final : public Command {
public:
    StepGroup(CommandPtr first, CommandPtr second) {
        parts_.push_back(std::move(first));
        parts_.push_back(std::move(second));
    }

    void add(CommandPtr next) { parts_.push_back(std::move(next)); }

    void apply(model::Project& project) override {
        for (const CommandPtr& part : parts_) {
            part->apply(project);
        }
    }
    void revert(model::Project& project) override {
        for (auto it = parts_.rbegin(); it != parts_.rend(); ++it) {
            (*it)->revert(project);
        }
    }

    /// The latest part's, as a merged command takes its newest description.
    [[nodiscard]] std::string description() const override { return parts_.back()->description(); }
    [[nodiscard]] bool mergeWith(const Command& newer) override {
        return parts_.back()->mergeWith(newer);
    }

    [[nodiscard]] const std::vector<CommandPtr>& parts() const noexcept { return parts_; }

private:
    std::vector<CommandPtr> parts_;
};

std::size_t bytesOf(const Command& command) {
    if (const auto* sequenceCommand = dynamic_cast<const SequenceCommand*>(&command)) {
        return sequenceCommand->snapshotBytes();
    }
    std::size_t bytes = 0;
    if (const auto* group = dynamic_cast<const StepGroup*>(&command)) {
        for (const CommandPtr& part : group->parts()) {
            bytes += bytesOf(*part);
        }
    }
    return bytes;
}

}  // namespace

void CommandStack::execute(model::Project& project, CommandPtr command) {
    push(project, std::move(command));
    changed();
}

void CommandStack::push(model::Project& project, CommandPtr command) {
    ZARO_CHECK(command != nullptr, "executing a null command");

    // Anything that was undone is now unreachable: the timeline has diverged
    // from the branch those commands described.
    if (savedKnown_ && savedPosition_ > position_) {
        // The saved state was on that branch. It cannot be returned to, so it
        // cannot be recognised either.
        savedKnown_ = false;
    }
    commands_.resize(position_);

    command->apply(project);

    // Inside a group, everything folds into the step the group opened --
    // regardless of key, which is the whole point: five clips is five keys and
    // one gesture. Outside one, only commands that name the same thing merge.
    const std::string key = command->mergeKey();
    const bool joinsGroup = groupDepth_ > 0 && groupJoined_;
    const bool joinsByKey =
        !key.empty() && !mergeBroken_ && !commands_.empty() && commands_.back()->mergeKey() == key;
    if ((joinsGroup || joinsByKey) && !commands_.empty() && commands_.back()->mergeWith(*command)) {
        // Folded into the previous step, so position_ does not move -- but the
        // project did. If the saved state was this position, it no longer is:
        // without this, dragging a value that merges would leave the project
        // reading as unmodified while it had changed.
        if (savedKnown_ && savedPosition_ == position_) {
            savedKnown_ = false;
        }
        return;
    }
    if (joinsGroup && !commands_.empty()) {
        // The group's step could not take it in -- an import beside a cut,
        // say, which no merge can combine. It goes into the same step all the
        // same, beside what is there: a group that split in two at the first
        // edit of another kind would be a group in name only.
        if (auto* group = dynamic_cast<StepGroup*>(commands_.back().get())) {
            group->add(std::move(command));
        } else {
            commands_.back() =
                std::make_unique<StepGroup>(std::move(commands_.back()), std::move(command));
        }
        if (savedKnown_ && savedPosition_ == position_) {
            savedKnown_ = false;
        }
        return;
    }

    commands_.push_back(std::move(command));
    position_ = commands_.size();
    mergeBroken_ = false;
    if (groupDepth_ > 0) {
        groupJoined_ = true;
    }

    while (commands_.size() > maxDepth_) {
        commands_.erase(commands_.begin());
        --position_;
        // The state before the dropped command can no longer be undone back to.
        if (savedKnown_) {
            if (savedPosition_ == 0) {
                savedKnown_ = false;
            } else {
                --savedPosition_;
            }
        }
    }
}

void CommandStack::beginGroup() noexcept {
    if (groupDepth_ == 0) {
        // Nothing before the group joins it: a group is one gesture, and the
        // one that came before it was another.
        mergeBroken_ = true;
        groupJoined_ = false;
    }
    ++groupDepth_;
}

void CommandStack::endGroup() noexcept {
    if (groupDepth_ == 0) {
        return;
    }
    --groupDepth_;
    if (groupDepth_ == 0) {
        groupJoined_ = false;
        mergeBroken_ = true;
    }
}

bool CommandStack::undo(model::Project& project) {
    if (!canUndo()) {
        return false;
    }
    --position_;
    commands_[position_]->revert(project);
    mergeBroken_ = true;
    changed();
    return true;
}

bool CommandStack::redo(model::Project& project) {
    if (!canRedo()) {
        return false;
    }
    commands_[position_]->apply(project);
    ++position_;
    mergeBroken_ = true;
    changed();
    return true;
}

std::string CommandStack::undoDescription() const {
    return canUndo() ? commands_[position_ - 1]->description() : std::string{};
}

std::string CommandStack::redoDescription() const {
    return canRedo() ? commands_[position_]->description() : std::string{};
}

std::vector<std::string> CommandStack::history() const {
    std::vector<std::string> out;
    out.reserve(commands_.size());
    for (auto it = commands_.rbegin(); it != commands_.rend(); ++it) {
        out.push_back((*it)->description());
    }
    return out;
}

void CommandStack::clear() {
    commands_.clear();
    position_ = 0;
    mergeBroken_ = true;
    // Throwing away the history throws away the ability to recognise the saved
    // state within it. A caller that clears because it just loaded a file marks
    // the result saved itself.
    savedKnown_ = false;
    savedPosition_ = 0;
    changed();
}

void CommandStack::markSaved() {
    savedPosition_ = position_;
    savedKnown_ = true;
    changed();
}

bool CommandStack::isModified() const noexcept {
    return !savedKnown_ || position_ != savedPosition_;
}

std::size_t CommandStack::snapshotBytes() const {
    std::size_t bytes = 0;
    for (const CommandPtr& command : commands_) {
        bytes += bytesOf(*command);
    }
    return bytes;
}

}  // namespace zaro::edit
