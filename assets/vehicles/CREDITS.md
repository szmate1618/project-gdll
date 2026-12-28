# Vehicle asset credits

All listed assets are supplied under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
The following attribution text is retained from the official downloaded archives.
Current listing author/profile names are additionally recorded in `sources.json`.
Keep these notices and the modification notice with redistributed assets.

Modification notice: source glTF files were packed into self-contained GLBs.
Variants were separated, unused binary data was removed, and selected meshes were
reduced with meshoptimizer 1.3 as recorded in `preparation.json`. The Swift selected
output also joins identical solid-material parts and bakes their transforms.
Passenger car bodies, including imported cabins, were refitted to the selected
length, width and height references using one scale per axis. Existing side
mirrors were adjusted to separate span references. Tires and rims were resized independently
of the bodies and aligned with the suspension hubs.
Runtime LoDs use filtered base-color textures and adjusted material colors
for the town palette, with the Golf Mk1 as the unchanged color reference.
Wheel finishes use local texture filtering and vertex shading. The nearest
level groups road wheels separately for [animation](README.md#moving-wheels).
The viewer instances one fitted wheel per model, reuses the credited rim
textures or modeled spokes and masks flat panels behind the front tires
where necessary. [Thirteen variants](README.md#close-wheel-meshes) use
rounded replacement tires.
The Swift's runtime levels assign separate glass and rubber materials to the
existing window and tire triangles after simplification.
Its [lamp artwork](swift-lamps.png) projects and colors the original lamp meshes
by tonielpro520, credited below. The body uses newly generated texture coordinates.
The Corolla, Golf V, S 500, V70 and Grand Vitara textures were enlarged
from 128×128 to 512×512 before preparing the smaller levels.
The viewer adds simple vertex-colored interiors, seats and turning steering wheels
to the twelve empty passenger car shells and kei truck. It omits obstructing
internal faces of the Swift, S 500 and V70 in close views.
Original source archives and their notices are retained without modification.

## Toyota Corolla 1999

This work is based on "Toyota Corolla - PS1 Low Poly" (https://sketchfab.com/3d-models/toyota-corolla-ps1-low-poly-472028eb6e7d471a9f20bb7d3eef9a64) by Wersaus33 (https://sketchfab.com/wersaus33) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [Wersaus33](https://sketchfab.com/wersaus33).

## Volkswagen Golf V 2006

This work is based on "Volkswagen Golf V - PS1 Low Poly" (https://sketchfab.com/3d-models/volkswagen-golf-v-ps1-low-poly-680c5577ea724f7aa3248946c998c7f1) by Wersaus33 (https://sketchfab.com/wersaus33) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [Wersaus33](https://sketchfab.com/wersaus33).

## Mercedes-Benz S 500 1995

This work is based on "Mercedes-Benz S 500 - PS1 Low Poly" (https://sketchfab.com/3d-models/mercedes-benz-s-500-ps1-low-poly-7a0ca42d43b5455a8f5d91e4f7f6a4c9) by Wersaus33 (https://sketchfab.com/wersaus33) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [Wersaus33](https://sketchfab.com/wersaus33).

## Volvo V70

This work is based on "Volvo V70 - PS1 Low Poly" (https://sketchfab.com/3d-models/volvo-v70-ps1-low-poly-d0fad02a54fc4221b19a11eb9d2050b2) by Wersaus33 (https://sketchfab.com/wersaus33) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [Wersaus33](https://sketchfab.com/wersaus33).

## Suzuki Grand Vitara 2000

This work is based on "Suzuki Grand Vitara - PS1 Low Poly" (https://sketchfab.com/3d-models/suzuki-grand-vitara-ps1-low-poly-03e3db7b0d4a42d5a52f6740a3d5657d) by Wersaus33 (https://sketchfab.com/wersaus33) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [Wersaus33](https://sketchfab.com/wersaus33).

## Ford Focus 2005

This work is based on "2005 Ford Focus (Super Low-Poly)" (https://sketchfab.com/3d-models/2005-ford-focus-super-low-poly-076d01878b084b6489d3f2ac24bba4f4) by 3DCars (https://sketchfab.com/3DCarss) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [ImperialBlue3D](https://sketchfab.com/ImperialBlue3D).

## Volkswagen Golf Mk1 1983

This work is based on "Volkswagen Golf Mk1 (1983) — Low Poly 3D Model" (https://sketchfab.com/3d-models/volkswagen-golf-mk1-1983-low-poly-3d-model-5ec88817d7a64f76b14e06e18a7c0923) by Yuriy Melnikov (https://sketchfab.com/melnikov.yuriy) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [Yuriy Melnikov](https://sketchfab.com/melnikov.yuriy).

The viewer separates the road wheels at the closest detail level and instances
the original front-right wheel with steering, suspension and spin.

## Lada 2107

This work is based on "Lada-2107 (Zhiguli) Low-Poly" (https://sketchfab.com/3d-models/lada-2107-zhiguli-low-poly-2496c57dce2e47d59fe6f5a2adf516c9) by AnonimProdaction228 (https://sketchfab.com/AnonimuProdaction) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [AnonimProdaction228](https://sketchfab.com/AnonimuProdaction).

## Opel Astra 2008

This work is based on "Opel Astra 2008 (From scan)" (https://sketchfab.com/3d-models/opel-astra-2008-from-scan-4591ce5c3b444d0197e8cea7d6cd033c) by Exidnost (https://sketchfab.com/exidnost) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [Exidnost](https://sketchfab.com/exidnost).

## Opel Corsa B

This work is based on "Opel Corsa B - Low Poly" (https://sketchfab.com/3d-models/opel-corsa-b-low-poly-773b1c83b4a240f2ac415c351d3a65c6) by JiggleSticks (https://sketchfab.com/JiggleSticks) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [JiggleSticks](https://sketchfab.com/JiggleSticks).

## Fiat 126p Maluch

This work is based on "Fiat 126p Maluch - free" (https://sketchfab.com/3d-models/fiat-126p-maluch-free-907fe3ed09694c71b6b0e8b001d25d8d) by NETRUNNER_pl (https://sketchfab.com/NETRUNNER_pl) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [NETRUNNER_pl](https://sketchfab.com/NETRUNNER_pl).

## Volkswagen Passat B8

This work is based on "low-poly Volkswagen Passat B8" (https://sketchfab.com/3d-models/low-poly-volkswagen-passat-b8-de203c04b4da40c8beb9a460ffe3eb7e) by D.U. (https://sketchfab.com/D.U.) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [D_U](https://sketchfab.com/DU1701).

## Suzuki Swift 2024

This work is based on "2024 Suzuki Swift 1.2 CVT GLX PLUS" (https://sketchfab.com/3d-models/2024-suzuki-swift-12-cvt-glx-plus-a04dd58415f949d78dea020a27202407) by tonielpro520 (https://sketchfab.com/tonielpro520) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [tonielpro520](https://sketchfab.com/tonielpro520).

## Skoda Octavia 2001

This work is based on "Skoda Octavia 2001 Low Poly Pixel Art" (https://sketchfab.com/3d-models/skoda-octavia-2001-low-poly-pixel-art-7f2a74dc21524af1a7d7a19faffbdfb8) by Kuutti Siitonen (https://sketchfab.com/kuuttisiitonen) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Current listing credit: [Kuutti Siitonen](https://sketchfab.com/kuuttisiitonen).

## Japanese kei truck (1990s)

This work is based on "Ps1 90s Japanese truck" (https://sketchfab.com/3d-models/ps1-90s-japanese-truck-bffd56034d8b45528fc7147dfeb6a51d) by Dorumin666 (https://sketchfab.com/Dorumin666) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Modifications: packed the official glTF into GLB, applied a uniform real-length
fit and 180-degree yaw correction, refitted body height/width, mirrors, wheelbase,
tracks and separate tires to a 1990 Honda Acty reference, generated four mesh/texture LoDs, and made the
runtime exterior single-sided for visibility from the seated camera. The original
archive, textures and notices are retained unchanged. The viewer adds a two-seat cab.

## Ural-4320

This work is based on "Ural 4320" (https://sketchfab.com/3d-models/ural-4320-f953c51a5dbc4a15949f4dcc0905c4e8) by Brout (https://sketchfab.com/davidbroutian) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)

Modifications: packed the official glTF into GLB, reduced the complete mesh from
8,492 to 2,996 triangles with meshoptimizer, applied a 180-degree yaw correction
and a uniform 7.366 m length fit, then adjusted the cab, covered bed, axles,
tires and spare. Added two mirror brackets using the original artwork, generated
four mesh/texture LoDs and made the runtime exterior single-sided for visibility
from the seated camera. The original archive, textures and license notice are
retained unchanged. The viewer instances the original hub fittings with a
rounded tire mapped to the source atlas for close wheel animation.
