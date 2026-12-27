#include "inspector/Fields.h"

#include <QDoubleSpinBox>

namespace zaro::app::inspector {

int widthForRange(const QDoubleSpinBox* spin, double minimum, double maximum, int decimals,
                  const QString& suffix, int pad) {
    QString widest = QString::number(minimum, 'f', decimals) + suffix;
    if (QString::number(maximum, 'f', decimals).size() > widest.size()) {
        widest = QString::number(maximum, 'f', decimals) + suffix;
    }
    return spin->fontMetrics().horizontalAdvance(widest) + pad;
}

QDoubleSpinBox* makeSpin(double minimum, double maximum, double step, int decimals,
                         const QString& suffix) {
    auto* spin = new QDoubleSpinBox;
    spin->setRange(minimum, maximum);
    spin->setSingleStep(step);
    spin->setDecimals(decimals);
    if (!suffix.isEmpty()) {
        spin->setSuffix(suffix);
    }
    // Keyboard focus only on click, so scrolling the panel does not silently
    // change whatever value happens to be under the pointer.
    spin->setFocusPolicy(Qt::StrongFocus);

    // Wide enough for the largest value it can hold. `EffectControls::addRow`
    // narrows this again for a parameter whose slider covers less than its
    // spin box allows: the field only has to fit the values it will actually
    // show.
    spin->setMinimumWidth(widthForRange(spin, minimum, maximum, decimals, suffix));
    return spin;
}

}  // namespace zaro::app::inspector
