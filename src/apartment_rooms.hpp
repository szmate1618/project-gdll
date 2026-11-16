#pragma once

#include "house_layout.hpp"

namespace viewer::apartment_layout {
// Turn each individual apartment region into an exclusive set of semantic
// subrooms. Common circulation is retained; flat entrances keep their original
// positions and record ownership in the opening metadata. A region without
// usable body-clearance routes is rejected instead of publishing broken rooms.
bool subdivideRooms(house_layout::Layout& layout,
                    const std::vector<house_layout::Rectangle>& windows);
}
