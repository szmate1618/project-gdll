# Vehicle dimensions and source scale

Each vehicle TOML sets the overall length (Z), full visual width (X) and
height (Y) in metres. When mirrors protrude, `body_width_m` records the width
excluding mirrors for collision and inertia. This is the width used in the
production comparison below. `width_m` includes existing modeled mirrors.
A painted or absent mirror adds no width. Tire sidewalls and mirror tips
are excluded when measuring the source body for the width fit.

The preparation tool bakes scene transforms and the reviewed yaw, then
uniformly fits length. [Passenger car fitting](../../src/vehicle_body_fit.py)
applies one linear scale per axis to the whole selected shell and its imported
interior. Y scales from the neutral tire contact plane to the roof, including
the gap beneath the body. The suspension preload already compensates for
static spring compression. The builder moves each road wheel to its own anchor and
fits both radial diameters to the tire size. Rims follow the tread even when
they use another material. The Grand Vitara's tailgate spare uses the X/Y
plane. The Acty and [Ural](#ural-4320-cargo-truck) have dedicated fits for
the cab, cargo area, mirrors, tires and axles.

The downloaded models do not share reliable meter units. Several use arbitrary
scales, and even sources close to meter scale have stylized proportions. The old
runtime preparation then fitted every car to 3.6 m, making most too short and the
Fiats too long. Original and selected source GLBs remain untouched. Runtime LoDs
are rebuilt independently from the newly fitted selected mesh.

All measurements below include active scene-node transforms and the reviewed yaw.
Original length is in authored units. The fitted dimensions below are the
TOML targets in metres, including any projecting mirrors. The initial scale
applies before the component adjustments.

| Asset | Original length | Chosen length | Full width | Fitted height | Initial uniform scale |
| --- | ---: | ---: | ---: | ---: | ---: |
| toyota-corolla-1999 | 11.5457 | 4.1000 | 1.6900 | 1.3850 | 0.355112 |
| volkswagen-golf-v-2006 | 20.2772 | 4.2040 | 1.7590 | 1.4850 | 0.207327 |
| mercedes-benz-s-500-1995 | 11.9611 | 5.1130 | 1.8860 | 1.4860 | 0.427468 |
| volvo-v70 | 8.2039 | 4.7290 | 1.7610 | 1.4280 | 0.576434 |
| suzuki-grand-vitara-2000 | 14.5439 | 4.1800 | 1.7780 | 1.7400 | 0.287406 |
| ford-focus-2005 | 0.8367 | 4.4540 | 1.6990 | 1.4470 | 5.323528 |
| volkswagen-golf-mk1-1983 | 4.2618 | 3.8150 | 1.7600 | 1.4100 | 0.895159 |
| lada-2107 | 9.2731 | 4.1450 | 1.6200 | 1.4460 | 0.446990 |
| opel-astra-2008 | 4.6327 | 4.2490 | 2.0330 | 1.4670 | 0.917323 |
| opel-corsa-b | 3.3655 | 3.7290 | 1.7700 | 1.4200 | 1.105998 |
| fiat-126p-maluch-basic | 3.0549 | 3.1290 | 1.4500 | 1.3350 | 1.031996 |
| fiat-126p-maluch-flat | 3.0549 | 3.1290 | 1.4500 | 1.3350 | 1.021680 |
| fiat-126p-maluch-tuned | 3.0178 | 3.1290 | 1.4500 | 1.3350 | 1.036859 |
| volkswagen-passat-b8 | 2.9477 | 4.7670 | 2.0830 | 1.4560 | 1.619143 |
| suzuki-swift-2024 | 3.8269 | 3.8600 | 1.8750 | 1.4950 | 1.009339 |
| skoda-octavia-2001 | 3.0378 | 4.5070 | 1.9840 | 1.4310 | 1.484909 |
| japanese-kei-truck-1990s | 3.9991 | 3.2550 | 1.7045 | 1.7150 | 0.813940 |
| ural-4320 | 7.5784 | 7.3660 | 2.8200 | 3.0050 | 0.971974 |

## Comparison with production vehicles

The table compares the previous and current LOD0 meshes against the selected
production variants, in **millimetres**. For each model measure the indexed
vertices after scene transforms, excluding the projecting side mirrors but
keeping trim. The reference height is measured from the road with the wheels
at their configured rest positions. The previous column records the original
length-only fit.

| Model | Reference | Previous L × W × H | Fitted L × W × H | Reference L × W × H |
| --- | --- | ---: | ---: | ---: |
| Ford Focus | [Mk1 estate · 1.6 16V](https://www.avto-magazin.si/media/upload/Test/fiat/stilo-multi-wagon-16-16v-actual.pdf#page=3) | 4454 × 1413.5 × 1685.5 | 4454 × 1699 × 1447 | 4454 × 1699 × 1447 |
| VW Golf V | [1.4 Trendline · 5 doors](https://www.adac.de/rund-ums-fahrzeug/autokatalog/marken-modelle/vw/golf/v/996441/) | 4204 × 1868.7 × 1708.7 | 4204 × 1759 × 1485 | 4204 × 1759 × 1485 |
| Lada 2107 | [1.6 saloon](https://auto.ru/catalog/cars/vaz/2107/2307270/2307271/specifications/2307271_6170432_5145907/) | 4145 × 1858 × 1441.6 | 4145 × 1620 × 1446 | 4145 × 1620 × 1446 |
| Fiat 126p tuned | [650 Komfort · stock proxy](https://www.otomoto.pl/news/fiat-126p) | 3129 × 1578.6 × 1530.7 | 3129 × 1382 × 1335 | 3129 × 1382 × 1335 |
| Grand Vitara | [2000 JX · Canada](https://www.auto123.com/en/new-cars/technical-specs/suzuki/grand-vitara/2000/base/jx/) | 4180 × 1579.4 × 1618.4 | 4180 × 1778 × 1740 | 4180 × 1778 × 1740 |
| Fiat 126p basic | [650 Komfort · bumper variant](https://www.otomoto.pl/news/fiat-126p) | 3129 × 1526.7 × 1440.5 | 3129 × 1382 × 1335 | 3129 × 1382 × 1335 |
| Toyota Corolla | [E11 hatch · 3 doors](https://autocatalogarchive.com/wp-content/uploads/2019/05/Toyota-Corolla-1998-UK.pdf#page=12) | 4100 × 1520.9 × 1454.6 | 4100 × 1690 × 1385 | 4100 × 1690 × 1385 |
| Fiat 126p flat | [650 Komfort · bumper variant](https://www.otomoto.pl/news/fiat-126p) | 3129 × 1511.5 × 1426 | 3129 × 1382 × 1335 | 3129 × 1382 × 1335 |
| Volvo V70 | [First generation · FWD](https://www.volvoclub.org.uk/tech/data/70Series1997-00-DataSheet-0.pdf#page=14) | 4722 × 1792.5 × 1528.9 | 4729 × 1761 × 1428 | 4729 × 1761 × 1428 |
| Mercedes S 500 | [1995 W140 · standard wheelbase](https://www.auto-data.net/en/mercedes-benz-s-class-w140-facelift-1994-s-500-v8-320hp-5g-tronic-44672) | 5113 × 1792 × 1451.7 | 5113 × 1886 × 1486 | 5113 × 1886 × 1486 |
| Škoda Octavia | [2001 liftback · 1.4](https://auta5p.eu/katalog/skoda/octavia_n19.php) | 4507 × 1788.7 × 1436.7 | 4507 × 1731 × 1431 | 4507 × 1731 × 1431 |
| Opel Astra H | [Breeze hatch · 5 doors](https://www.vauxhall.co.uk/content/dam/vauxhall/Home/PDFs/historical-brochures/discounted-models/astra-h/AstraH_December_2007.pdf#page=23) | 4249 × 1738 × 1426.5 | 4249 × 1753 × 1467 | 4249 × 1753 × 1467 |
| VW Passat B8 | [Pre-facelift saloon](https://www.volkswagen.co.uk/idhub/content/dam/onehub_pkw/importers/gb/downloads/brochures/used-cars/passat/v-iii/passat-viii-brochure-nov-2016.pdf#page=34) | 4767 × 1876.7 × 1496.7 | 4767 × 1832 × 1456 | 4767 × 1832 × 1456 |
| VW Golf I | [1980–83 hatch · standard](https://www.doppel-wobber.de/lexicon/index.php?entry-pdf-export%2F1736-allgemeine-infos-vw-golf-1%2F=#page=1) | 3815 × 1617.9 × 1371.9 | 3815 × 1610 × 1410 | 3815 × 1610 × 1410 |
| Suzuki Swift | [2024 generation · FWD](https://cdn.suzuki.co.uk/suzuki-gb/svzlmg5n/suzuki-swift-ebrochure-uk.pdf#page=18) | 3860 × 1770.9 × 1519.6 | 3860 × 1735 × 1495 | 3860 × 1735 × 1495 |
| Opel Corsa B | [1994 hatch · 3 doors](https://www.opel-team-niedersachsen.de/media/files/Corsa-B-1994-06_01006.pdf#page=22) | 3729 × 1597.6 × 1425.1 | 3729 × 1608 × 1420 | 3729 × 1608 × 1420 |
| Kei truck | [1990 Honda Acty SDX 4WD · proxy](https://global.honda/jp/news/1990/4900223a.html) | 3255 × 1395 × 1715 | 3255 × 1395 × 1715 | 3255 × 1395 × 1715 |
| Ural-4320 | [Short nose · canvas top](https://auto-fact.ru/hodovaya-chast/usovershenstvovanie-hodovoj-chasti-bazovogo-avtomobilnogo-shassi-avtomobilya-ural-4320-statya-v-sbornike-mezhdunarodnoj-nauchnoj-konferencii/) | 7366 × 2500 × 3005 | 7366 × 2500 × 3005 | 7366 × 2500 × 3005 |

The V70 uses the 4,729 mm estate column of the Volvo data sheet. The earlier
4,722 mm figure belonged to the S70. The tuned Fiat and generic kei truck use
production proxies. The Ural height includes the canvas top.

## Reference lengths and assumptions

- Corolla: European 1997–1999 3-door hatchback, **4.100 m**.
  [Toyota brochure](https://autocatalogarchive.com/wp-content/uploads/2019/05/Toyota-Corolla-1998-UK.pdf).
- Golf V: standard hatchback, **4.204 m**.
  [Volkswagen brochure](https://autocatalogarchive.com/wp-content/uploads/2023/08/VW-Golf-2006-AU.pdf).
- S 500: assume standard wheelbase, **5.113 m**. The long version is 5.213 m;
  the low-poly listing does not establish wheelbase.
  [Mercedes model history](https://mercedes-benz-publicarchive.com/marsClassic/en/instance/ko/140-series-S-Class-Saloons-1991---1994.xhtml?oid=4924).
- The first-generation V70 estate measures **4.729 m** according to the
  [Volvo data sheet](https://www.volvoclub.org.uk/tech/data/70Series1997-00-DataSheet-0.pdf#page=14).
  Exact model year and drivetrain are unspecified.
- Grand Vitara: 5-door first generation, **4.180 m**, using Canadian-market
  [Suzuki specifications](https://www.centuryu.com/uploads/1/4/4/6/144698822/2000_vitara.pdf).
  Market/body accessories and the rear spare can affect overall extent.
- Focus: visually European Mk1 estate, **4.454 m**, rather than the 4.531 m
  North American ZXW. The asset's year/name alone is ambiguous.
  [Ford manual](https://safe-manuals.com/user-manual/ford/focus-2005).
- Golf Mk1: 1983 hatchback, **3.815 m**.
  [Volkswagen archive](https://www.volkswagen-newsroom.com/en/vehicle-data-golf-1-profile-19468).
- Lada 2107: **4.145 m**.
  [Technical handbook](https://doksi.net/hu/get.php?lid=26915).
- Astra H: 5-door hatchback, **4.249 m**.
  [Vauxhall brochure](https://www.vauxhall.co.uk/content/dam/vauxhall/Home/PDFs/historical-brochures/discounted-models/astra-h/AstraH_September_2007.pdf).
- Corsa B: assume earlier 3-door body, **3.729 m**, rather than the later 3.741 m.
  [FIA homologation](https://historicdb.fia.com/sites/default/files/car_attachment/1601047801/homologation_form_number_5516_group_n.pdf).
- Fiat 126p: use the later bumper reference **3.129 m** for all three derivatives.
  Earlier cars are 3.054 m; source listings do not specify year. The tuned car
  has no factory counterpart, so its target is a gameplay approximation.
  [Model history](https://www.fiat500club.fi/126/Yleistietoa/126-126_Personal-All_the_Fiats.pdf),
  [early-car museum measurements](https://www.mit.krakow.pl/wp-content/uploads/2023/12/9dba51968f6988d6e325f722f1da6092_polski-fiat-126p-passenger-car.pdf).
- Passat B8: pre-facelift saloon, **4.767 m**.
  [Volkswagen specifications](https://www.volkswagen.ie/en/owners-and-services/previous-models/mid-size-class/passat-b8/passat-b8.html).
- Swift: 2024 reference, **3.860 m**.
  [Suzuki dimensions](https://suzuki.bg/data/files/SUZUKI_SWIFT_MY24_PRICE_LIST_20260312.pdf).
- Octavia I: 2001 facelift liftback reference, **4.507 m**. If the stylized
  asset instead represents the earlier front end, that car is 4.511 m.
  [Skoda brochure](https://www.allcarcentral.com/Skoda_pdf/Skoda_OctaviaTour_Catalogue_2009.pdf).

- Japanese kei truck: generic 1990s cab-over flatbed; use the **3.255 m** length,
  **1.395 m** body width, **1.715 m** height and **710 kg** empty mass of the
  1990 Honda Acty 4WD SDX as a
  reference, from [Honda's launch specifications](https://global.honda/jp/news/1990/4900223a.html).
  This is a fitting assumption, not an exact make/model identification. Refit
  the body and mirrors to the taller cab and correct body width; the retained
  source mirror arms give a **1.7045 m** full visual span, not a factory width
  claim. Use the **1.900 m** wheelbase and **1.205/1.215 m** front/rear tracks.
  Approximate the specified 145R12 tires with a 0.2684 m unloaded radius and
  0.145 m width, assuming an 80% sidewall ratio. Resize and reposition tires
  separately, keeping their bottoms at the shared ground plane. Two front cab
  seats use local Z=−0.817 m. The cargo bed has no seats or door entries.
  The driver remains front-left according
  to the shared game contract. The optional cabin box covers the front cab instead
  of placing a sedan roof over the bed. Single-sided runtime materials provide
  visibility from inside the opaque exterior shell. The viewer adds a
  [simple interior](README.md#simple-interiors).

## Ural-4320 cargo truck

The selected model depicts a short-nose truck with a covered platform.
The **7.366 m** length and **8,020 kg** empty mass follow the Hungarian
Ural-4320A in the [2001 military logistics report](https://epa.oszk.hu/02700/02735/00036/pdf/EPA02735_katonai_logisztika_2001_1_068-077.pdf#page=7).
The [4320 specification table](https://shron.org/server/api/core/bitstreams/cf1a966e-c81f-410b-9e74-37f8430b4b09/content#page=43)
lists the same length with a **2.715 m** cab roof and **3.005 m** canvas ridge.
Those are the height references for the covered model.

- [Factory manual, Figure 5](https://shop.uralaz.ru/upload/iblock/100/uej69u7h1gr8bqbip16f8azv7y37t910.pdf#page=28)
  shows the 4320-31 and 4320-10 cargo variants. The shorter one measures
  7.380 m. Use its shared **2.500 m** body width including latches, **2.820 m**
  mirror span, **2.000 m** track, **3.525 + 1.400 m** axle spacing and **0.400 m**
  clearance. The rear wall of the cab sits **1.625 m** behind the front axle.
  Figures 8 and 9 show the 4420 and 44202 tractor units.
- The [earlier 7.366 m drawing, Figure 2.1](https://elib.sfu-kras.ru/bitstream/handle/2311/157856/shkerinva_hti.pdf?isAllowed=y&sequence=1#page=40)
  gives a **1.247 m** front overhang. The [NIIAT handbook](https://djvu.online/file/E7JLHe1SqQfoa)
  gives a **3.900 × 2.378 m** inside floor, **0.885 m** sides and **1.420 m**
  loading height. The bed floor ends at the inner face of the tailgate.
- The [factory tire table](https://shop.uralaz.ru/upload/iblock/100/uej69u7h1gr8bqbip16f8azv7y37t910.pdf#page=23)
  includes the 14.00-20 OI-25. [Nortec's data sheet](https://nortec-tyres.ru/files/catalogues/catalog_2024.pdf#page=135)
  gives **1.260 m** unloaded diameter, **0.390 m** maximum width and a
  **0.583 m** static loaded radius. The spare stays round. The six road tires
  use the loaded axle height and flatten at the road. Their top is 1.213 m
  above ground.

[`src/ural_fit.py`](../../src/ural_fit.py) fits the selected mesh in the
yaw-corrected frame. The axle centers are at local Z = −2.436, 1.089 and
2.489 m. Six physical tires follow these axles. The rear suspension centers
sit at Z = 1.789 m. The tire cylinders use the loaded radius. Cab
collision, headlights, driver and passenger positions follow the refitted cab.
The mirrors sit outside the body collider. There are no cargo-bed seats.

## Physics and occupants

Every type retains the common chassis pivot 0.68 m above its neutral tire support
plane. This preserves ground placement and tilt without changing map sidecars.
[Collision profiles](../../src/vehicle_collision.cpp) approximate the fitted
bodies with raised boxes, sloping passenger cabins and separate truck beds.
Parked and active vehicles share the same body shapes. The Ural's 0.28 m
chassis half-height sets its inertia. The physical frame leaves 0.40 m neutral
ground clearance and the canvas underside sits 1.505 m above the cargo floor.
Its four suspension points use a 150 kg unsprung mass estimate each. Each rear
pair shares a carrier and spring. Ordinary car wheels retain 25 kg.

Passenger car TOMLs use the wheel centers and tire dimensions of the fitted
models. The resulting wheelbases follow the visible arches and may differ from
factory specifications. [Asset checks](../../tests/test_vehicle_lod_renderer.cpp)
check each passenger tire against its hub and both diameters within 0.2 mm.
The tests also cast rays from seated eyes to the actual roof and from front
seats to the windshield. The [generated cabins](README.md#simple-interiors)
use the same eye positions and [seat fits](../player/README.md#vehicle-seat-fits)
as the seated rig. Seat, light and door positions remain visual estimates.
All 18 models [use four suspension poses](README.md#moving-wheels) at close
range. Physical wheels have per-type convex hulls. The procedural
fallback scales its tires and body to the config.
Masses remain the existing gameplay values, with the kei truck using the 710 kg
empty reference and the Ural using the 8,020 kg empty reference.

## Existing side mirrors

[Mirror fitting](../../src/vehicle_mirrors.py) adjusts each original mirror
laterally about its inboard edge after the body fit. The Astra and Corsa
share geometry between stalk and door, so the boundary is approximate.
The three Fiats keep their single driver-side mirror. Their body centre
sits 34 mm to the right of the complete mesh centre. The following widths
are in millimetres.

| Model | Body | With existing mirrors | Basis for full span |
| --- | ---: | ---: | --- |
| Golf I | 1610 | 1760 | Estimated from [period drawings](https://www.volkswagenclub.cz/images/clanky/pdf-technicka-data/Technicka-data-Golf.pdf#page=1) |
| Corsa B | 1608 | 1770 | Estimated from [front elevation](https://www.opel-team-niedersachsen.de/media/files/Corsa-B-1994-06_01006.pdf#page=22) |
| Fiat 126p, all three | 1382 | 1450 | Estimated 68 mm extension, using period cars and a [replacement housing](https://tomczesci.pl/13197-lusterko-zewnetrzne-lewe-prawe-fiat-126p-czarne.html) |
| Astra H | 1753 | 2033 | [Vauxhall dimensions](https://www.vauxhall.co.uk/content/dam/vauxhall/Home/PDFs/historical-brochures/discounted-models/astra-h/AstraH_February_2008_Edition_number2.pdf#page=66) |
| Octavia I | 1731 | 1984 | [Škoda manual](https://octavia-a4.ru/wp-content/uploads/2013/10/manual.pdf#page=236) |
| Passat B8 | 1832 | 2083 | [Volkswagen brochure](https://www.volkswagen.co.uk/idhub/content/dam/onehub_pkw/importers/gb/downloads/brochures/used-cars/passat/v-iii/passat-viii-brochure-nov-2016.pdf#page=34) |
| Swift | 1735 | 1875 | [ADAC specifications](https://www.adac.de/rund-ums-fahrzeug/autokatalog/marken-modelle/suzuki/swift/7generation/333675/) |

## LoD publication

Settings and runtime LoD manifests use version **2**. The manifest records fitting
bounds and ground offset alongside source/output fingerprints. The runtime checks
these against the loaded vehicle definition, rejects old/mismatched fitting as a
whole, and uses the procedural fallback. LOD0 must match the recorded fit closely;
reduced levels may change bounds within the geometric error allowance. Each level
inherits the same fit, without a second normalization.

Run from the repository root:

```bash
.venv/bin/python tools/prepare_vehicle_lods.py
```

After changing a fitting reference, check the full span, hub positions,
seat anchors, floor depths, lights, panels and collision landmarks. Rebuild
and ship matching TOMLs and the active version-2 LoD publication to multiplayer
peers. Existing raw-byte resource fingerprints remain enforced. Old content-addressed
GLBs and downloaded originals are preserved.
