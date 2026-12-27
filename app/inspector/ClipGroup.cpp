#include "inspector/ClipGroup.h"

namespace zaro::app::inspector {

void ClipGroup::clear() {
    filling_ = true;
    clearControls();
    filling_ = false;
}

void ClipGroup::fill(const model::Clip& clip) {
    filling_ = true;
    fillControls(clip);
    filling_ = false;
}

}  // namespace zaro::app::inspector
