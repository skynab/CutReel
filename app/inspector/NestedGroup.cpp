#include "inspector/NestedGroup.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>

#include "zaro/core/model/Project.h"

namespace zaro::app::inspector {

NestedGroup::NestedGroup(QWidget* panel) : ClipGroup{panel} {
    auto* nested = new QGroupBox("Sequence", panel);
    nested->setObjectName("inspector-group-nested");
    auto* form = new QFormLayout(nested);

    name_ = new QLabel(QString::fromUtf8("—"), panel);
    name_->setObjectName("nested-name");
    name_->setWordWrap(true);
    form->addRow("Made of", name_);

    open_ = new QPushButton("Open it", panel);
    open_->setObjectName("nested-open");
    open_->setToolTip("Show the sequence this clip is made of, so it can be edited");
    form->addRow(open_);
    group_ = nested;

    connect(open_, &QPushButton::clicked, this, [this] {
        const model::Clip* clip = selectedClip();
        if (clip != nullptr && clip->nested.isValid()) {
            emit openRequested(clip->nested);
        }
    });
}

void NestedGroup::clearControls() {
    name_->setText(QString::fromUtf8("—"));
}

void NestedGroup::fillControls(const model::Clip& clip) {
    if (clip.nested.isValid()) {
        const model::Sequence* inner = project_->findSequence(clip.nested);
        name_->setText(inner == nullptr ? QString::fromUtf8("—")
                                        : QString::fromStdString(inner->name()));
        open_->setEnabled(inner != nullptr);
    }
}

}  // namespace zaro::app::inspector
