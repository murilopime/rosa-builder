# Sub Rosa Alpha 24 formats

Alpha 24 (0.24) loads loose files from its `data` folder: `city.sbc`, `building/*.sbb`, `block/*.sbl`, and `texture/*.png`. It has no CSX archives, buildblock files, portals, or item sets. Block SBL files use the same layout as newer versions ([sbl.md](sbl.md)).

The layouts come from [OpenSubRosa24's format notes](https://github.com/TheGreatVulpzin/OpenSubRosa24/blob/main/docs/formatos.md) and were checked against the files of the game. OpenSubRosa24 is GPLv3 and Pafta is GPL-2.0-only, so none of its code can be copied here.

## SBC version 6

```text
u32 version (6)
u32 count, intersections: i32 x, y, z                             (at most 1024)
u32 count, streets: i32 from, to, axis, width, width, ascii[32]    (at most 512)
u8[1024 * 1024] ground tiles, rows along x; cells 1 to 510 are used
u32 count, buildings: ascii[64] name, i32 x, y, z, turns           (at most 1024)
```

The axis is 0 for a street along X and 1 along Z. Streets run from the smaller coordinate to the larger one. In a tile, the low four bits pick the material and the high four bits pick the kind (curb, slab, block, or fence). The game ignores the stored Y of intersections (it uses 5) and buildings (it uses 6). There must be no data after the last building.

## SBB versions 6 to 10

```text
u32 version, ascii[64] name, u32 size_x, size_z, floors            (at most 63 each)
u32 count, materials: ascii[64]                                    (at most 256)
u32 count, blocks: ascii[64]                                       (at most 256)
cells, X fastest, then Z (0 to size, both included), then floors
version 9+: 16 areas of i32[6]
```

| Cell field | Type | Versions |
|---|---|---|
| exterior and interior block words | `u32[2]` | all |
| opening kind (0 to 3: test, test2, glassonly, parking) | `u32` | 7+ |
| two wall codes (0 to 12) and a floor and ceiling flag word | `u32[3]` | all |
| material of each side; the high byte is kept as it is | `u16[16]` | all |
| spare, color (ignored before version 8) | `u32[2]` | all |
| guard direction, prize | `u32[2]` | 10 |

A cell takes 60 bytes in version 6, 64 in 7 to 9, and 72 in 10. There is no anchor: a placement's X and Z are the corner of the grid.

## Saving

Saving needs no conversion and never writes `city2.sbc` or `test.csx`. Files that would not change are not written. Names keep their leftover bytes after the NUL, so an unchanged file stays byte for byte the same. Replaced files are first copied to `pafta_backups/<milliseconds since 1970>/`. A building keeps its version unless an edit needs a version 10 field. Buildings removed or renamed in the editor keep their old file on disk.

## Walls

A cell keeps its -Z wall and its -X wall. Its other two belong to the next cells. Both rooms beside a wall draw it, each with the opening kind of its own cell.

| Wall | What it is |
|---|---|
| 0 | open |
| 1 to 8 | an opening of the cell's kind; the last ones of a kind do not exist |
| 9 | solid |
| 10 | doorway between rooms |
| 11 | corner strip (the game makes these by itself) |
| 12 | door to the outside |

`test` and `parking` have five openings, `test2` and `glassonly` four. Parking openings have no glass. Pafta draws them with the rooms of the newer game, after turning the codes into that game's (`alpha24_as_newer`). Placing a block puts opening 1 where it meets empty cells and removes the walls between it and other blocks, except walls 9 and up. Erasing sets the same walls again.

## In the editor

Roads lie at cell level 5 and everything else starts at level 6, so Pafta keeps those heights while you edit and writes the Y values the file had. A quarter turn moves cell `(x, z)` to `(size_z - 1 - z, x)` and swaps the sizes, so a turned building stays in the corner its placement names. The ground is solid over 512 x 512 cells, with Z 136 to 151 left open for the train track, which the editor does not draw.

| Tile kind (high four bits) | What the game builds on level 6 |
|---|---|
| 0, 7 | nothing; the cell below is flat asphalt |
| 1 | sidewalk plate, with an edge toward every neighbour that is not kind 1 |
| 2 to 5 | ramp to the plate's height: low side at -Z, +X, +Z, -X |
| 6 | solid block |
| 8 to 11 | low wall on a plate, at -Z, +X, +Z, -X |
| 12 to 15 | corner post on a plate, clockwise from -X -Z |

A tile other than 0 also replaces the road cell under it. Buildings replace tiles. The hills outside the city are only similar to the game's.
