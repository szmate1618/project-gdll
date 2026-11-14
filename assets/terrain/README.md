# Terrain grass detail

`Grass004_1K-JPG_Color.jpg` is the unmodified 1024×1024 color map from
[Grass 004 by Lennart Demes / ambientCG](https://ambientcg.com/view?id=Grass004).
Downloaded from `https://ambientcg.com/get?file=Grass004_1K-JPG.zip`.
SHA-256: `9e1c60da44b34a9738b1256ba827541f097dc583521b1d281e61b5f4b4217bc5`.
The published tile covers approximately 1.4×1.4 metres.

Released under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/),
including commercial use, modification and redistribution without attribution.
See [ambientCG's license statement](https://docs.ambientcg.com/license/) and
[the shipped notice](../../credits/assets/TERRAIN_GRASS.txt).

At loading, `src/terrain_grass.cpp` converts the color map into a shared linear
R8 luminance texture normalized around one. The shader uses that fine detail
to modulate the existing satellite color, preserving its tint. Contrast is
limited to approximately ±28%, with one filtered detail lookup per nearby
grass fragment, mipmaps, and a smooth fade between 25 and 65 metres.

Only terrain draws (names beginning with `terrain`, matching the terrain
collision convention) receive detail. Coverage comes from green dominance in
the original linear terrain color; red/brown, neutral and blue areas receive
none. This is a visual color heuristic, not a vegetation map. Geometry,
collision, source imagery and the minimap remain unchanged. No normal,
displacement, grass cards, additional draw calls or per-frame uploads are used.
