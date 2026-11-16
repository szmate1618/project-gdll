#pragma once

#include "inventory/item.hpp"

namespace viewer::household_clutter {
// Native, texture-free household items. Models use local Y-up metres with
// support at Y=0; the photograph and slipper face +Z. Slippers spawn as
// independently movable items so a pair need not remain artificially joined.
Item mug();
Item plate();
Item pottedPlant();
Item familyPhotograph();
Item slipper();
}
