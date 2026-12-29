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
Delapouite's [Dead Head](https://game-icons.net/1x1/delapouite/dead-head.html)
marks fallen operators on the death screen, briefing roster and operator list.
The ragdoll uses this stamp with the character's own base and ink colors.
The selectable faces in the character editor stay separate.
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

**Above Town** uses a fixed view of the Gödöllő map. The scene was rendered
offline with the game renderer at twice the output resolution on each axis.
The shot uses warm window lights, darker zombie silhouettes, the game's walk
animations and forked lightning. Walkers travel in groups at different depths
and speeds. The extra forest layer was omitted to leave the skyline clear.

The [title video](../ui/above-town.m1v) contains 510 frames at 1280×720 and
30 fps. The last frame leads into the first without a duplicate endpoint.
The [opening still](../ui/above-town.jpg) covers startup, loading and video
failure. Keep the [rain](../multiplayer/client/menu_rain.cpp), shade, text and
audio out of the video. The [RmlUi element](../multiplayer/client/menu_video.cpp)
uses a single texture and crops it to cover the viewport. The
[decoder](../multiplayer/client/menu_movie.cpp) verifies the shipped file,
decodes on a worker and cues one thunder event at frame 114 (3.8 seconds).
The client uses the existing OpenAL recordings. No system video player is required.

For a replacement capture, start with a clean 30 fps sequence, use BT.601
limited-range YUV and encode an MPEG-1 elementary video stream without B-frames.

```sh
ffmpeg -framerate 30 -i 'frame-%04d.ppm' -frames:v 510 -vf 'scale=1280:720:out_color_matrix=bt601:out_range=tv,format=yuv420p' -c:v mpeg1video -q:v 3 -g 60 -bf 0 -f mpeg1video above-town.m1v
```

Update the still and the SHA-256 in the decoder together. Check the strike
timing and loop boundary with `multiplayer_menu_movie` and `multiplayer_main_menu`.

### Previous artwork

The archived [evening street](menu-evening.jpg) is an illustration generated
with the built-in Imagegen tool and saved as a JPEG at quality 94.
The original generation prompt follows.

> A wide 16:9 full-bleed atmospheric environment painting for a survival game's title screen, Gödöllő, Hungary. No lettering or UI. A deserted, rain-soaked Hungarian suburban street at blue hour receding toward the right third of the frame. On the right, a single warmly glowing streetlamp, red tiled houses with stucco walls, utility poles with overhead wires, and beyond them twin baroque church towers rising from misty wooded hills. Wet asphalt reflects muted amber and a small streak of coral red. Distant layered slate blue storm clouds with a faint band of pale evening light near the horizon. Painterly, slightly stylized, cinematic video game key art with crisp architectural silhouettes and fine atmospheric depth. The entire left 42 percent must be very dark, subdued, low detail, framed by a deeply shadowed foreground tree canopy and hedge, naturally fading into the open street on the right. Keep all focal detail between 55 and 82 percent across and in the central vertical band. Ominous stillness after a summer storm. No humans, no weapons, no visible text, no signage, no watermarks, no borders.
