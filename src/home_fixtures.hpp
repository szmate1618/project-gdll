#pragma once

#include "inventory/item.hpp"

namespace viewer::home_fixtures {
// Colored physical box compounds in local Y-up metres, with +Z toward the
// front. Every model starts at Y=0, including props hung by a runtime mount.
Item kitchenSink();
Item washbasin();
// The full, flat support board is named "top" and ends at local Y=.58 m.
Item bedsideCabinet();
// Native definitions do not imply a mount; dropped instances remain dynamic.
Item radiator();
Item wallClock();
}
