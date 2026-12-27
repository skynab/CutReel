// The typography of a text layer: what it says, and in what.
//
// Its own group beside the graphic one rather than inside it, because the box
// and the fill are shared with a shape and the typeface is not. What a title
// needs is the union of the two, and what a rectangle needs is the first of
// them. Both write the same `model::Graphic` -- see GraphicGroup.h.
//
// The words reach the model when somebody stops typing them, not while they
// are: a command per character would be a hundred undo steps for one line of a
// title, and re-reading the model after each one would fight the cursor for
// where it is. So typing marks the field dirty, and `commit` -- on focus out,
// and from the panel before the selection moves -- writes it.
#pragma once

#include "inspector/ClipGroup.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFontComboBox;
class QLabel;
class QPlainTextEdit;

namespace zaro::app::inspector {

class ParamRows;

class TextGroup : public ClipGroup {
public:
    /// The controls are made as children of `panel`, the way the rest of the
    /// panel's are, and the reveal is added to `rows`.
    TextGroup(QWidget* panel, ParamRows& rows);

    /// Send the typed words, if any have changed since the last time.
    ///
    /// Before the selection moves, not after: the words in the field belong to
    /// the clip being left, and a title typed and then clicked away from should
    /// not depend on the field having been given up focus first. Focus-out is
    /// the usual path; the panel calling this is the one that catches
    /// everything else.
    void commit();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void fillControls(const model::Clip& clip) override;
    /// Send what the text controls say to the model. The same command as the
    /// graphic group's -- a title's words and its box are one `model::Graphic`
    /// -- so each starts from the clip and neither can drop what the other set.
    void push();

    QPlainTextEdit* body_{nullptr};
    QFontComboBox* family_{nullptr};
    /// Says so when the family a title asks for is not on this machine.
    QLabel* fontNote_{nullptr};
    /// How much of the line is shown: a typewriter, animated like any other
    /// parameter.
    QDoubleSpinBox* reveal_{nullptr};
    QDoubleSpinBox* size_{nullptr};
    QCheckBox* bold_{nullptr};
    QCheckBox* italic_{nullptr};
    QComboBox* align_{nullptr};
    /// Whether the text field holds something the model has not been told
    /// about yet.
    bool dirty_{false};
};

}  // namespace zaro::app::inspector
