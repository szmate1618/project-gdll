# Vehicle dimensions and source scale

Vehicle TOMLs are the runtime fitting inputs. `dimensions.length_m` is the chosen
real-car overall length. The preparation command initially applies **one uniform scale**
to the selected mesh after its reviewed yaw correction and scene transforms.
The kei truck and Ural then receive component adjustments before LoD reduction.
The Acty fit adjusts the body and mirrors separately from the four tires so the
taller cab keeps the tire profile. The [Ural fit](#ural-4320-cargo-truck)
also adjusts the covered bed, tandem axles and spare.
`width_m` and `height_m` record the final mesh bounds, including mirrors and
other protrusions. The generator checks both against the TOML before publication.
Optional `body_width_m` distinguishes a centered chassis collision/inertia
envelope from the full visual width when mirrors protrude beyond the body.

The downloaded models do not share reliable meter units. Several use arbitrary
scales, and even sources close to meter scale have stylized proportions. The old
runtime preparation then fitted every car to 3.6 m, making most too short and the
Fiats too long. Original and selected source GLBs remain untouched. Runtime LoDs
are rebuilt independently from the newly fitted selected mesh.

All measurements below include active scene-node transforms and the reviewed yaw.
Original length is in authored units. Fitted values are meters, measured from the
selected mesh; simplification can slightly change its original bounds.

| Asset | Original length | Chosen length | Fitted width | Fitted height | Initial uniform scale |
| --- | ---: | ---: | ---: | ---: | ---: |
| toyota-corolla-1999 | 11.5457 | 4.1000 | 1.5209 | 1.4546 | 0.355112 |
| volkswagen-golf-v-2006 | 20.2772 | 4.2040 | 1.8687 | 1.7087 | 0.207327 |
| mercedes-benz-s-500-1995 | 11.9611 | 5.1130 | 1.7920 | 1.4517 | 0.427468 |
| volvo-v70 | 8.2039 | 4.7220 | 1.7925 | 1.5289 | 0.575581 |
| suzuki-grand-vitara-2000 | 14.5439 | 4.1800 | 1.5794 | 1.6184 | 0.287406 |
| ford-focus-2005 | 0.8367 | 4.4540 | 1.4135 | 1.6855 | 5.323528 |
| volkswagen-golf-mk1-1983 | 4.2618 | 3.8150 | 1.9420 | 1.3719 | 0.895159 |
| lada-2107 | 9.2731 | 4.1450 | 1.8580 | 1.4416 | 0.446990 |
| opel-astra-2008 | 4.6327 | 4.2490 | 2.0657 | 1.4265 | 0.917323 |
| opel-corsa-b | 3.3655 | 3.7290 | 1.7290 | 1.4251 | 1.105998 |
| fiat-126p-maluch-basic | 3.0549 | 3.1290 | 1.5941 | 1.4405 | 1.031996 |
| fiat-126p-maluch-flat | 3.0549 | 3.1290 | 1.5782 | 1.4260 | 1.021680 |
| fiat-126p-maluch-tuned | 3.0178 | 3.1290 | 1.6202 | 1.5307 | 1.036859 |
| volkswagen-passat-b8 | 2.9477 | 4.7670 | 2.0459 | 1.4967 | 1.619143 |
| suzuki-swift-2024 | 3.8269 | 3.8600 | 1.8694 | 1.5196 | 1.009339 |
| skoda-octavia-2001 | 3.0378 | 4.5070 | 2.0331 | 1.4367 | 1.484909 |
| japanese-kei-truck-1990s | 3.9991 | 3.2550 | 1.7045 | 1.7150 | 0.813940 + component refit |
| ural-4320 | 7.5784 | 7.3660 | 2.8200 | 3.0050 | 0.971974 + component refit |

## Reference lengths and assumptions

- Corolla: European 1997–1999 3-door hatchback, **4.100 m**.
  [Toyota brochure](https://autocatalogarchive.com/wp-content/uploads/2019/05/Toyota-Corolla-1998-UK.pdf).
- Golf V: standard hatchback, **4.204 m**.
  [Volkswagen brochure](https://autocatalogarchive.com/wp-content/uploads/2023/08/VW-Golf-2006-AU.pdf).
- S 500: assume standard wheelbase, **5.113 m**. The long version is 5.213 m;
  the low-poly listing does not establish wheelbase.
  [Mercedes model history](https://mercedes-benz-publicarchive.com/marsClassic/en/instance/ko/140-series-S-Class-Saloons-1991---1994.xhtml?oid=4924).
- V70: visually first generation; use **4.722 m**, approximately the 4.72 m
  dimension in the [Volvo brochure](https://www.volvoclub.org.uk/tech/V70TechData1997.pdf).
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
  seats use local Z=-0.9115 m;
  the cargo bed has no seats or door entries. Driver remains front-left according
  to the shared game contract. The optional cabin box covers the front cab instead
  of placing a sedan roof over the bed. Single-sided runtime materials provide
  visibility from inside the opaque exterior shell; it has no detailed interior.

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
compare each horizontal center to the LOD0 hub within 1 mm and allow 16 mm
of radius variation and 5 mm of width variation for asymmetric tires. Lights
and seats remain approximate. Eye positions stay below fitted roofs.
All 18 models [use four suspension poses](README.md#moving-wheels) at close
range. Physical wheels have per-type convex hulls. The procedural
fallback scales its tires and body to the config.
Masses remain the existing gameplay values, with the kei truck using the 710 kg
empty reference and the Ural using the 8,020 kg empty reference.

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

After changing a fitting reference, update the measured final width/height and
review attachment coordinates in the TOML before regenerating. Rebuild and ship
matching TOMLs and the active version-2 LoD publication to multiplayer peers;
existing raw-byte resource fingerprints remain enforced. Old content-addressed
GLBs and downloaded originals are preserved.
