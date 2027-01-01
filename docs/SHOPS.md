# Small shops and convenience stores

Small-shop interiors run through the same open-door streaming, collision,
navigation and multiplayer paths as other generated interiors. Classification
and room fitting live in [shop_floorplan.cpp](../src/shop_floorplan.cpp);
[shop_furnishing.cpp](../src/shop_furnishing.cpp) places the physical contents.

## Eligibility and layout

Only direct building/activity metadata selects a shop. Convenience,
supermarket, grocery and superette tags select refrigerated grocery displays.
General, variety-store, newsagent and kiosk tags, plus retail buildings without
a subtype, select general merchandise. Explicit residential priority remains
unchanged. Vehicle businesses, vacant shops and unrelated retail types retain
their existing interiors.

The specialization covers 12–600 m² of ground-floor space and at most three
storeys supported by original level tags. It preserves the existing building
type, upper floors, basements, stairs, footprint and courtyard rules.

Fitting produces a sales floor plus a stockroom and staff toilet where window,
door and walking clearance permit. All prepared ground exterior entrances stay
in the sales area; facade door positions do not establish delivery access.
Small or awkward footprints can keep an open sales floor. Candidates rejected
by the specialization retain the existing utility/basic-floor fallback.

Shop room purposes are explicit. Two cold door slots are reserved per eligible
building before streaming, and the generated doors keep their identities after
reentry. `shopFloorplanVersion` participates in the content fingerprint because
clients generate the same partitions locally.

## Physical contents

The [native shop models](../src/shop_furniture.cpp) use colored boxes with exact
Box3D compound colliders, explicit part masses and no textures. Local frames
use Y-up metres, Y=0 at the floor and +Z toward customers; the register's +Z
faces its operator.

| Item | Placement |
| --- | --- |
| Retail wall rack | Freestanding shelf near a wall, with four open bays |
| Double-sided gondola | Customer aisles with at least 1.1 m clearance |
| Checkout counter | Near a sales entrance, with access for customer and cashier |
| Cash register | Separate body on the counter's named register platform |
| Open-front shop refrigerator | Grocery profiles, with independently stocked boards |
| Stock carton | Stockroom racks and floor storage |
| Packaged goods | Separate small bodies on actual display shelves |

Staff toilets reuse the native toilet and washbasin. Stockrooms use one to three
freestanding storage racks according to their area. Fixtures and staff-room
contents precede optional display goods within the **80-item shop budget**.
The checkout is shared across connected sales rooms.

Placement preserves original navigation routes, door swings, stair approaches,
checkout access and browsing aisles. Stable building identity and session seed
select the initial arrangement. Native prototypes retain the ordinary
grabbing, dragging, inventory and multiplayer behavior, including lift limits.
`furnitureCatalogVersion` is bumped when compiled models change.

`InteriorObjects` furnishes a resident shop once per session when a player
enters or comes within 3 m of the building. Moving or
collecting merchandise does not refill the store, including after geometry
eviction and reentry. [Interior streaming](FLOORPLANS.md) retains the
supporting floors until the stock can unload together. A fresh scenario
can populate the shop again after clearing the previous contents.

## Checks and previews

```bash
cmake --build build -j4 --target test_shop_floorplan test_shop_furniture test_shop_furnishing test_shop_renderer audit_shop_interiors
ctest --test-dir build -R '^viewer_shop_(floorplan|furniture|furnishing)$' --output-on-failure
./build/audit_shop_interiors output/godollo.glb --furnish
./build/test_shop_renderer build/shop-preview/shop
./build/test_shop_renderer build/shop-preview/published output/godollo.glb building_way_1339109106_0
```

The read-only audit reports metadata eligibility, fitted roles, navigation and
generic fallback outcomes. `--furnish` also samples a standing-player capsule
along original graph edges against the newly placed props. The rendering check
uses production generation and activation, settles the physical contents, then
captures an interior view and a visual floor cutaway. GPU checks need a display.
The [published-map validation report](benchmarks/shop-interiors-2026-11-16.md)
records fitted shops, safe fallback cases and the physical-route audit.
