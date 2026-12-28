# Máriabesnyő Basilica of the Assumption

[Street façade](front.png) · [Tower, nave and monastery](preview.png) ·
[Interior views](interior.png) · [Game floor plan](floorplan.png)

The church and the attached Capuchin monastery share one footprint on the
[Máriabesnyő level](../../../maps/mariabesnyo/README.md). The clock tower,
arched windows, domes and rooflines follow the proportions in the photographs.
The [Grassalkovich Palace](../godollo-palace/README.md) sets the level of detail.
Both buildings use plain walls, simple doors and windows, and the same four
roof finishes. A single ramp represents the stairs to the north terrace.

## Finding your way inside

The front street door opens onto a long stair up to the **lower church**.
Pass the six piers and go through either door beside the altar to reach the
Grassalkovich crypt. The two side stairs near the entrance rise back towards
the **upper church**. From the vestibule, climb either short flight for a
view down the nave from the organ loft.

The Loreto chapel sits behind the high altar. The adjoining monastery wraps
around an open courtyard. Its rear street entrance lies uphill from the front
portal and has its own stair to the cloister. Both upper exterior doors open
onto balconies. The monastery windows retain their glass openings. The arched
church windows, north portal and clock hands are fixed details.

![Upper and lower churches, organ loft and family tomb in the viewer](interior.png)

## Editing and rebuilding

[exterior.json](exterior.json) records the façade anchors, outside ring,
courtyard, roof sections, chimneys and spire. The rings come from
[relation 4124682](https://www.openstreetmap.org/relation/4124682) ©
[OpenStreetMap contributors](https://www.openstreetmap.org/copyright)
under [ODbL 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
The override requires the complete relation. If its outline or courtyard
changes, check the alignment before updating the recorded coordinates.

The origin is the centre of the street façade at eave height. Looking at the
entrance, +X runs right, +Y goes towards the sanctuary and +Z goes up, in metres.
Each hip is `[left, front, right, back, rise]`. Each spire ring is
`[height, half_width]`. The flat cap underneath the roofs closes the original
building shell and keeps the tower out of the occupied floors.

[layout.json](layout.json) uses the same horizontal axes. Room rows give the
label, room type and rectangle `[left, front, right, back]` in metres. Earlier
rows claim their area first. The fitted boundaries follow the exterior and
leave the courtyard open. Stair rows give the starting level, room, axis
(`0` for X or `1` for Y), whether the flight rises along that axis and the
rectangle. Level 0 is the front landing, 1 the lower church and rear entry,
2 the principal floor and 3 the gallery and residence. The door sills and
eaves set the elevations. An opening over the nave preserves both vaults.

- [basilica.py](../../../src/basilica.py) projects the anchors into the
  configured map and groups the exterior solids by material.
- [basilica_facade.py](../../../src/basilica_facade.py) fits the arched
  panes and north terrace to the masonry and terrain.
- [basilica_roof.py](../../../src/basilica_roof.py) builds the belfry,
  domes, hips, chimneys and ridge turret.
- [basilica_floorplan.py](../../../src/basilica_floorplan.py) fits the
  different floor areas, partitions, doorways and stairs to the shell.
- [basilica_fittings.py](../../../src/basilica_fittings.py) builds the
  vaults, piers, altars, pews, organ and furniture. The map contains their
  solid geometry and the room boundaries used for navigation.
- [architectural_solids.py](../../../src/architectural_solids.py) provides
  the roof materials and curved profiles shared with the palace.

Run the [complete level rebuild](../../../maps/mariabesnyo/README.md#rebuild-the-complete-level)
after edits. The map embeds the geometry and materials. The game needs no
source JSON, reference images or separate building pack. Run the focused
checks from the repository root with

```sh
.venv/bin/python -m unittest discover -s tests -p 'test_basilica.py' -v
cmake -S . -B build
cmake --build build -j4 --target test_basilica_floorplan
ctest --test-dir build -R '^viewer_basilica_floorplan$' --output-on-failure
```

## Photo references

Attila Terbócs (Pasztilla) photographed the [front][front], [south side][south]
and [north side][north] in 2024. [Civertan’s aerial view][flight] and the
[Szallas.hu gallery][gallery] help locate the roof breaks, courtyard and
smaller turret. The model uses original geometry and materials.

[front]: https://commons.wikimedia.org/wiki/File:G%C3%B6d%C3%B6ll%C5%91%2C_m%C3%A1riabesny%C5%91i_r%C3%B3mai_katolikus_kegytemplom_2024_03.jpg
[south]: https://commons.wikimedia.org/wiki/File:G%C3%B6d%C3%B6ll%C5%91%2C_m%C3%A1riabesny%C5%91i_r%C3%B3mai_katolikus_kegytemplom_2024_04.jpg
[north]: https://commons.wikimedia.org/wiki/File:G%C3%B6d%C3%B6ll%C5%91%2C_m%C3%A1riabesny%C5%91i_r%C3%B3mai_katolikus_kegytemplom_2024_06.jpg
[flight]: https://commons.wikimedia.org/wiki/File:Mariabesnyocivertanlegifoto2.jpg
[gallery]: https://szallas.hu/programok/mariabesnyoi-nagyboldogasszony-bazilika-godollo-p6979

## Historical plan and interpretation

**Figure 351, printed page 406** in Dezső Dercsényi (ed.),
[*Pest megye műemlékei*, vol. I](https://real-eod.mtak.hu/18046/)
(Akadémiai Kiadó, Budapest, 1958). Open
[PDF page 412](https://real-eod.mtak.hu/18046/1/AkademiaiKiado_002803.pdf#page=412)
(722 MB) and look below the photograph. The caption dates Gyula Wälder’s
copy of the plan to 1925.

The [game plan](floorplan.png) uses the same orientation as the drawing.
The entrance is on the left and the monastery courtyard above the church.
The vestibule, paired choir stairs, two vaulted bays, narrower sanctuary
and cloister follow the drawing, fitted to the mapped footprint. Straight
flights replace the tight spirals so a player can climb them.

The [written survey on page 408][survey] describes the lower church, its
three aisles, six piers, six pews and two side altars on the left.
The available plan omits that level.
The dimensions of the lower church and crypt, their stair
connections, the gallery height, individual monastery room uses and furniture
placement are estimates. This is a playable interpretation of the site.

The [nave photograph][nave] and [upper church gallery][upper] informed the
paired pews, red runner, pulpit and side altars. [Tamás Thaler’s photograph
of the high altar][shrine] shows the gilded surround of the central shrine.
The [lower vaults][vaults]
and [altar][altar] informed the blue ceiling, ribs and gold backdrop.
[Photographs of the restored crypt][crypt] informed the central tomb and
coffins along the walls. Plain coloured panels suggest painted surfaces.
All game geometry is original. The photographs and survey scan stay outside
the asset pack.

[survey]: https://real-eod.mtak.hu/18046/1/AkademiaiKiado_002803.pdf#page=414
[shrine]: https://commons.wikimedia.org/wiki/File:Besnyo7FotoThalerTamas.JPG
[nave]: https://commons.wikimedia.org/wiki/File:Capuchin_church._Listed_ID_7063._Nave._-_M%C3%A1riabesny%C5%91-G%C3%B6d%C3%B6ll%C5%91%2C_Hungary.JPG
[upper]: https://commons.wikimedia.org/wiki/Category:Interior_of_Our_Lady_of_Assumption_basilica_in_G%C3%B6d%C3%B6ll%C5%91,_M%C3%A1riabesny%C5%91
[vaults]: https://baratsagklub.hu/m%C3%A1riabesny%C5%91-l%C3%A1z%C3%A1r-lovaspark-g%C3%B6d%C3%B6ll%C5%91i-kir%C3%A1lyi-kast%C3%A9ly
[altar]: https://commons.wikimedia.org/wiki/File:G%C3%B6d%C3%B6ll%C5%91%2C_m%C3%A1riabesny%C5%91i_r%C3%B3mai_katolikus_kegytemplom_altemploma_2024_01.jpg
[crypt]: https://www.magyarkurir.hu/hazai/megujult-grassalkovich-sirbolt-mariabesnyoi-bazilikaban
