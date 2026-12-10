# Game icons

The gameplay HUD uses downloaded [Game-icons.net](https://game-icons.net)
white-on-transparent PNGs. The icon pack, its license and the prepared textures
live in `data/assets/game-icons/`, alongside other downloaded assets and already
ignored by Git. No custom font is needed.

Prepare them from the repository root:

```bash
.venv/bin/python tools/prepare_hud_icons.py
```

This requires the existing Pillow dependency. The script reuses the downloaded
archive, verifies its SHA-256, and downsizes the selected artwork to 128×128.
It also prepares the 20 character-creation faces listed in
[`character-faces.json`](character-faces.json) as 256×256 transparent PNGs under
`data/assets/game-icons/character-faces/`. Both sets use the same pinned archive.
It downloads the pack only when absent. `hud-icons.json` records the source,
author and original page for each selection. It does not contain artwork.

The PNGs are ordinary straight-alpha images on disk. The HUD loader premultiplies
them once before upload to match RmlUi's blending; RmlUi caches and reuses them.
The C++ backend uses the existing stb image decoder. There is no SVG runtime.
Missing icons do not stop the game; prepare them before running or packaging it.

These icons appear on the gameplay HUD and the action shortcuts in Inventory
and Skills. Item details use [rendered previews](../storage/previews/README.md).
Health uses Delapouite's Rod of Asclepius (snake and staff), tinted green with
the health bar. Stamina is blue. Strain uses Delapouite's heart-beats icon in red.
Yellow and the tired-eye icon remain reserved for weariness when it is added to
the Health screen.
Standing, kneeling and crawling symbols represent the three player stances;
the minimap uses a position dot, without implying a facing direction.

Icons made by sbed, Lorc, Delapouite, John Colburn and Skoll. Available on
[Game-icons.net](https://game-icons.net), licensed under
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/).
See [the shipped attribution](../credits/assets/HUD_ICONS.txt).
The character stamps have their own [attribution](../credits/assets/CHARACTER_FACES.txt).

## Health silhouette

[The SVG source](health-body.svg) contains 29 separate masks in the order
used by [the Health view](../src/gui/health_view.cpp). The game crops and
tints each area of [the PNG atlas](../ui/health-body.png) independently.
Regenerate the 3× atlas from the repository root with this command.

```bash
gdk-pixbuf-thumbnailer -s 1800 gui/health-body.svg ui/health-body.png
```

## Modern menu artwork

The [evening street](../ui/menu-evening.jpg) is an illustration generated
with the built-in Imagegen tool and saved as a JPEG at quality 94.
[The menu](../multiplayer/client/menu_rain.cpp) draws moving rain over it.
The sky lighting comes from [the Modern stylesheet](../ui/main-menu-modern.rcss).
The original generation prompt follows.

> A wide 16:9 full-bleed atmospheric environment painting for a survival game's title screen, Gödöllő, Hungary. No lettering or UI. A deserted, rain-soaked Hungarian suburban street at blue hour receding toward the right third of the frame. On the right, a single warmly glowing streetlamp, red tiled houses with stucco walls, utility poles with overhead wires, and beyond them twin baroque church towers rising from misty wooded hills. Wet asphalt reflects muted amber and a small streak of coral red. Distant layered slate blue storm clouds with a faint band of pale evening light near the horizon. Painterly, slightly stylized, cinematic video game key art with crisp architectural silhouettes and fine atmospheric depth. The entire left 42 percent must be very dark, subdued, low detail, framed by a deeply shadowed foreground tree canopy and hedge, naturally fading into the open street on the right. Keep all focal detail between 55 and 82 percent across and in the central vertical band. Ominous stillness after a summer storm. No humans, no weapons, no visible text, no signage, no watermarks, no borders.
