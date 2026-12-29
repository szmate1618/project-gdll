# Inventory item photographs

The PNG files here are prepared from every `*.inventory.toml` definition and its
actual model. Native firearm/grenade/stake models come from the existing weapon
assets. The Laser Sword shares its [two procedural prisms](../../src/sword_geometry.cpp)
with the equipped model. Other items use their authored primitive parts. The four ammunition
types have simple case/rim/tip shapes, and the canopy has a folded storage view.
Native weapon asset credits remain in [the weapon asset guide](../../assets/weapons/README.md).

Regenerate after changing a model, footprint or thumbnail renderer:

```sh
cmake --build build -j4 --target render_item_previews
./build/render_item_previews . build/assets/weapons storage/previews
ctest --test-dir build -R '^viewer_item_previews$' --output-on-failure
```

Rendering is offline and does not need a display or GPU. Each filename is a
SHA-256 key of the visible geometry, colors, footprint and renderer version.
Identical appearances can share an image. Instance IDs, physical world poses,
quantity labels, mass and grip markers do not change the picture. Commit the
prepared PNGs with their model changes; ordinary client and content packaging
includes them under `storage/previews`.

Generated items render locally on first discovery in carried storage, or in the
reachable ground inventory while its page is open. One new raster is processed
per HUD frame. Images persist in `userdata/cache/item-previews`, and remain usable
in memory if that directory is unwritable. Cached images are reused across menu
openings and sessions. A changed crafted model gets a new appearance key. The
server only replicates item geometry and never produces or transmits thumbnails.
