# Máriabesnyő Basilica of the Assumption

[Street façade](front.png) · [Tower, nave and monastery](preview.png)

The church and the attached Capuchin monastery share one footprint on the
[Máriabesnyő level](../../../maps/mariabesnyo/README.md). The clock tower,
arched windows, domes and rooflines follow the proportions in the photographs.
The [Grassalkovich Palace](../godollo-palace/README.md) sets the level of detail.
Both buildings use plain walls, simple doors and windows, and the same four
roof finishes. A single ramp represents the stairs to the north terrace.

The existing interior generator still supplies the rooms. The front and rear
entrances each retain an upper and a lower hinged door. The campaign uses
the two lower doors. The monastery windows retain their glass openings.
The arched church windows, north portal and clock hands are fixed details.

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
building shell and keeps the tower out of the generated storey count.

- [basilica.py](../../../src/basilica.py) projects the anchors into the
  configured map and groups the exterior solids by material.
- [basilica_facade.py](../../../src/basilica_facade.py) fits the arched
  panes and north terrace to the masonry and terrain.
- [basilica_roof.py](../../../src/basilica_roof.py) builds the belfry,
  domes, hips, chimneys and ridge turret.
- [architectural_solids.py](../../../src/architectural_solids.py) provides
  the roof materials and curved profiles shared with the palace.

Run the [complete level rebuild](../../../maps/mariabesnyo/README.md#rebuild-the-complete-level)
after edits. The map embeds the geometry and materials. The game needs no
source JSON, reference images or separate building pack. Run the focused
checks from the repository root with

```sh
.venv/bin/python -m unittest discover -s tests -p 'test_basilica.py' -v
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

## Historical floor plan for the interior pass

**Figure 351, printed page 406** in Dezső Dercsényi (ed.),
[*Pest megye műemlékei*, vol. I](https://real-eod.mtak.hu/18046/)
(Akadémiai Kiadó, Budapest, 1958). Open
[PDF page 412](https://real-eod.mtak.hu/18046/1/AkademiaiKiado_002803.pdf#page=412)
(722 MB) and look below the photograph. The caption dates Gyula Wälder’s
copy of the plan to 1925.

The entrance is on the left. The drawing shows the two spiral stairs by
the choir, the two vaulted nave bays and the sanctuary. The monastery rooms
surround the courtyard at the top of the drawing. Start by aligning the
entrance, outer walls and courtyard to the mapped footprint. Verify dimensions
independently before using the scale bar or assigning modern room uses.

Printed pages 404–408 describe the building, including the lower church
and crypt. A separate complete floor plan for those spaces is still missing.
