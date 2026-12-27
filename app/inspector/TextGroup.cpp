#include "inspector/TextGroup.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFont>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFontInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>

#include "zaro/core/edit/CommandStack.h"
#include "zaro/core/edit/Operations.h"
#include "zaro/core/model/Project.h"

#include "inspector/Fields.h"
#include "inspector/ParamRows.h"

namespace zaro::app::inspector {

TextGroup::TextGroup(QWidget* panel, ParamRows& rows) : ClipGroup{panel} {
    // What a title says, and in what. The box it says it in is the graphic
    // group above, which a title shares with a shape.
    auto* text = new QGroupBox("Text", panel);
    auto* form = new QFormLayout(text);

    body_ = new QPlainTextEdit(panel);
    body_->setObjectName("text-body");
    body_->setTabChangesFocus(true);
    body_->setPlaceholderText("Title");
    // Four lines: enough for a lower third without taking the panel over, and
    // it scrolls past that. A field that grew with the text would move every
    // control under it while somebody was typing.
    body_->setFixedHeight(body_->fontMetrics().lineSpacing() * 4 + 12);

    family_ = new QFontComboBox(panel);
    family_->setObjectName("text-family");
    size_ = makeSpin(1.0, 2000.0, 1.0, 1, " pt");
    size_->setObjectName("text-size");
    bold_ = new QCheckBox("Bold", panel);
    bold_->setObjectName("text-bold");
    italic_ = new QCheckBox("Italic", panel);
    italic_->setObjectName("text-italic");
    align_ = new QComboBox(panel);
    align_->setObjectName("text-align");
    align_->addItem("Left", -1);
    align_->addItem("Centre", 0);
    align_->addItem("Right", 1);

    form->addRow(body_);
    form->addRow("Font", family_);

    // What happens when a project arrives from a machine with a different set
    // of fonts. The family is stored as a name and resolved when the text is
    // drawn -- deliberately, so the title comes back to itself on a machine
    // that has the typeface -- but the substitution is otherwise silent, and a
    // silent substitution is a delivery somebody signs off without noticing.
    fontNote_ = new QLabel(panel);
    fontNote_->setObjectName("text-font-note");
    fontNote_->setWordWrap(true);
    fontNote_->setProperty("muted", true);
    fontNote_->hide();
    form->addRow(fontNote_);
    form->addRow("Size", size_);
    auto* styleRow = new QWidget(panel);
    auto* style = new QHBoxLayout(styleRow);
    style->setContentsMargins(0, 0, 0, 0);
    style->addWidget(bold_);
    style->addWidget(italic_);
    style->addStretch(1);
    form->addRow(styleRow);
    form->addRow("Align", align_);

    // A typewriter, as a parameter rather than an effect: it animates with the
    // same stopwatch as everything else, and a title showing all of itself is
    // the value it has when nobody has touched it.
    reveal_ = makeSpin(0.0, 1.0, 0.05, 3);
    reveal_->setObjectName("text-reveal");
    reveal_->setToolTip("How much of the line is shown. Animate it for a typewriter.");
    rows.add(form, "Reveal", model::Param::TextReveal, reveal_);
    group_ = text;
    text->setObjectName("inspector-group-text");

    connect(body_, &QPlainTextEdit::textChanged, this, [this] {
        if (filling_) {
            return;
        }
        dirty_ = true;
    });
    body_->installEventFilter(this);

    connect(family_, &QFontComboBox::currentFontChanged, this, [this] { push(); });
    connect(size_, &QDoubleSpinBox::valueChanged, this, [this] { push(); });
    connect(bold_, &QCheckBox::toggled, this, [this] { push(); });
    connect(italic_, &QCheckBox::toggled, this, [this] { push(); });
    connect(align_, &QComboBox::currentIndexChanged, this, [this] { push(); });
}

bool TextGroup::eventFilter(QObject* watched, QEvent* event) {
    if (watched == body_ && event->type() == QEvent::FocusOut) {
        commit();
    }
    return ClipGroup::eventFilter(watched, event);
}

void TextGroup::commit() {
    if (!dirty_) {
        return;
    }
    dirty_ = false;
    push();
    // Its own undo step: the next thing typed is a separate edit, and merging
    // them would make one undo take back a paragraph.
    if (commands_ != nullptr) {
        commands_->breakMerge();
    }
}

void TextGroup::fillControls(const model::Clip& clip) {
    if (!clip.graphic.isSet()) {
        return;
    }
    // Only if it differs. Writing the same words back would move the cursor to
    // the start of the field, which is what a re-read triggered by a keystroke
    // elsewhere in the panel would do to somebody midway through typing a
    // title.
    const QString said = QString::fromStdString(clip.graphic.text);
    if (body_->toPlainText() != said) {
        body_->setPlainText(said);
    }
    dirty_ = false;
    const QString wanted = QString::fromStdString(clip.graphic.family);
    family_->setCurrentFont(QFont{wanted});
    // The combo lists what is installed, so a family this machine does not
    // have cannot be shown in it: it silently reads back as whichever font Qt
    // substituted. The note is what keeps the panel honest.
    const bool missing =
        !wanted.isEmpty() && !QFontDatabase::families().contains(wanted, Qt::CaseInsensitive);
    if (missing) {
        const QString instead = QFontInfo{QFont{wanted}}.family();
        fontNote_->setText(QString("%1 is not on this machine — showing %2.").arg(wanted, instead));
    }
    fontNote_->setVisible(missing);
    size_->setValue(clip.graphic.pointSize);
    bold_->setChecked(clip.graphic.bold);
    italic_->setChecked(clip.graphic.italic);
    reveal_->setValue(clip.parameterAt(model::Param::TextReveal, position_));
    const int alignIndex = align_->findData(clip.graphic.alignment);
    align_->setCurrentIndex(alignIndex >= 0 ? alignIndex : align_->findData(0));
}

void TextGroup::push() {
    if (!writable()) {
        return;
    }
    const model::Clip* clip = selectedClip();
    if (clip == nullptr || clip->graphic.kind != model::GraphicKind::Text) {
        return;
    }
    // From what the clip already says, so nothing the graphic group owns --
    // the box, the fill -- is dropped by an edit made here. One `Graphic` is
    // written by two groups, and each has to leave the other's fields alone.
    model::Graphic graphic = clip->graphic;
    graphic.text = body_->toPlainText().toStdString();
    graphic.family = family_->currentFont().family().toStdString();
    graphic.pointSize = size_->value();
    graphic.bold = bold_->isChecked();
    graphic.italic = italic_->isChecked();
    graphic.alignment = align_->currentData().toInt();

    auto built = edit::makeSetGraphic(*project_, {sequenceId_, track_}, clip_, graphic);
    if (!built) {
        return;
    }
    commands_->execute(*project_, std::move(*built));
    emit edited();
}

}  // namespace zaro::app::inspector
