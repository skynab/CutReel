// The value fields every page of the inspector is built from.
//
// Out of EffectControls.cpp so the pages that have left it make their fields
// the same way the ones still in it do. A spin box sized by a different rule on
// one page would be the first thing to make the column ragged.
#pragma once

#include <QString>

class QDoubleSpinBox;

namespace zaro::app::inspector {

/// The width a spin box needs to show any value in [minimum, maximum] whole,
/// with its suffix.
///
/// A field that shrinks with the panel eventually cuts the unit off, and
/// "0.00 E" reads as a different number rather than as a shorter label -- which
/// has now happened twice, once to " stops" and once to " EV".
[[nodiscard]] int widthForRange(const QDoubleSpinBox* spin, double minimum, double maximum,
                                int decimals, const QString& suffix, int pad = 34);

/// A value field with this range, step, precision and unit, wide enough for
/// the largest value it can hold, that only takes the keyboard on a click.
[[nodiscard]] QDoubleSpinBox* makeSpin(double minimum, double maximum, double step, int decimals,
                                       const QString& suffix = {});

}  // namespace zaro::app::inspector
