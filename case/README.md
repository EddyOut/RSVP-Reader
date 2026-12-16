# Pocket case

A printed case for the reader: LilyGO T-Display-S3 **Touch** plus a 1S LiPo. It is built to ride loose in a pocket with keys and coins.

- The whole display and the touch margin around it stay open, including the home key.
- Both buttons press through flexures in the bezel.
- A slide-on cover closes over the face for the pocket. While you read, it stows on the back.

| | |
|---|---|
| ![Reading](images/reading.png) | ![Pocket](images/pocket.png) |
| ![Exploded](images/exploded.png) | ![Section](images/section.png) |

| | |
|---|---|
| Outside | 35.9 x 64.7 x 21.7 mm (22.9 mm with the cover on), with the default 8 mm cell |
| Parts | body, cradle, lid, cover; all four fit one A1 mini plate |
| Hardware | 4 x M2 x 8 countersunk screws, optional 25 x 40 mm piece of 0.5 mm foam |
| Filament | about 26 g PETG (upper bound, solid model) |
| Supports | none |

## Before you print

1. **Check your battery.** The default is the common 1000 mAh "802540" cell: 8 x 25 x 40 mm with a 1.25 mm two-pin plug. If yours is different, set `BATT_T`, `BATT_W` and `BATT_L` at the top of `rsvp_case.py` and rebuild (see below). Every millimetre of cell thickness adds a millimetre to the case. The bay takes cells up to 26 mm wide and about 42 mm long.
2. **Measure one height.** With calipers, measure from the top of the glass to the back of the PCB, at a spot with no components. The model assumes **7.8 mm** (`GLASS_TOP_ABOVE_PCB_BACK`). LilyGO publishes the board and the touch glass as separate models, so this is the one stack dimension that is derived rather than read directly. The bezel, button stems and USB opening all key off it.
3. **Print `rsvp_case_fitcheck.3mf` first.** It is the front 5 mm of the body: the bezel, the glass pocket and both buttons. It takes under 3 g. Press the board into it face down and check three things: the glass seats flat with no rock, the opening frames the display evenly, and each button clicks with a light press. If the buttons feel dead or need a hard push, the stack height differs from 7.8 mm. Adjust `GLASS_TOP_ABOVE_PCB_BACK` and rebuild.
4. **No pin headers.** The case assumes the header holes along the long edges are empty.

## Printing (Bambu Studio, A1 mini)

Open `print/rsvp_case_all_parts.3mf` for the full set on one plate, or each part's own file. All parts are already oriented. The files are plain 3MF geometry, so choose the material, plate and process in Bambu Studio.

| Part | Faces the plate | Material | Process |
|---|---|---|---|
| Body | bezel face | PETG | 0.16 mm layers, 4 walls, 20% gyroid |
| Cover | outer face | PETG | 0.20 mm, 3 walls, 20% gyroid |
| Cradle | rail tops | PETG or PLA | 0.20 mm, 3 walls, 25%; the shelf bridges 27 mm |
| Lid | outer face | PETG or PLA | 0.20 mm, 3 walls, 20% |

- Use the **textured PEI plate**. The bezel prints face down, so the plate's texture becomes the front finish. The button marks are engraved into that face: a dot on KEY, a ring on BOOT.
- **Print the body in PETG.** Each button is a 0.7 mm cantilever cut into the bezel. In PETG the root stress per press is about 17 MPa. In PLA it is about 30 MPa, close to its fatigue limit, so the flexures would eventually crack at the root. PETG also takes pocket knocks and a hot car better.
- No supports and no brim are needed. If the cradle's rails lift at the corners, add a 3 mm brim to that part only.

## Assembly

1. **Battery to board.** Plug the cell into the board's battery socket. Check the red wire against the + mark first (see the main README).
2. **Board into body.** Put the USB end in first, tilted, so the USB-C nose slides into its opening in the end wall. Then lay the glass down into the bezel pocket. It should sit flat.
3. **Cradle.** Lower it in from the back. Its rails land on the glass overhang beside the PCB, the crossbar bridges the two connectors at the USB end, and two posts sit behind the switches.
4. **Cell.** Lay it on the shelf with the lead end toward the USB end. Tuck the slack wire into the space above the connectors. A 0.5 mm foam pad on top of the cell is optional.
5. **Lid.** Its locating ring presses down on the cradle rails, clamping the glass edge against the bezel. Drive the four M2 x 8 countersunk screws until snug, then stop. Thread-forming screws for plastic are ideal. Plain M2 machine screws also cut a thread in the 1.7 mm pilot holes.
6. **Cover.** Slide it on from the USB end until it clicks. To read, slide it off and onto the back, where it clicks the same way.

RST is behind the small hole in the side wall, near the USB end. To force download mode, hold BOOT and push a paper clip into that hole.

## How it works

- **Glass retention.** The glass is the reference for the whole case. It sits in a pocket that follows its rounded top edge, under a 0.8 mm bezel rim. The cradle rails clamp its long edges from behind, and small crush ribs on the rails take up print tolerance. The PCB hangs off the display as LilyGO assembles it. Nothing in the case presses on the board itself.
- **Buttons.** The switches face forward on the PCB ledge, 4.9 mm below the face. Each flexure carries a stem that rests 0.15 mm above its plunger. Posts on the cradle back the PCB behind each switch, so a press never flexes the board or loads the display bond.
- **Pocket protection.**
  - Keys and coins: the cover leaves a 0.8 mm air gap over the glass.
  - Pocket pressure: the cover has relief pockets over the flexures, so pressure on it lands on the bezel and never presses KEY. KEY wakes the reader from deep sleep, so pocket presses would drain the battery.
- **Battery.** The cell rests on a shelf 0.6 mm above the tallest component under it, with 0.4 mm of headroom for swelling. The lid presses the cradle, never the cell.
- **Cover.** It runs in 45-degree dovetail grooves on both long sides, front and back. A small bump near the USB end of each groove gives the detent. The lip only rides that bump during the last few millimetres of travel, so it does not wear.

## Changing the design

`rsvp_case.py` is a parametric [CadQuery](https://cadquery.readthedocs.io) model. Rebuild the print files with:

```
pip install cadquery
python case/rsvp_case.py
```

This writes `print/*.3mf` (oriented for printing) and `print/*.step` (in assembly position, for Fusion 360 or another CAD tool). The constants you are most likely to change:

| Constant | Default | Effect |
|---|---|---|
| `BATT_T`, `BATT_W`, `BATT_L` | 8.0, 25.0, 40.0 | Cell size; case thickness follows `BATT_T` |
| `GLASS_TOP_ABOVE_PCB_BACK` | 7.78 | Measured stack height (see above) |
| `FIT` | 0.15 | Clearance around the glass |
| `STEM_GAP` | 0.15 | Button stem to plunger at rest; lower for a lighter press |
| `BTN_T` | 0.7 | Flexure thickness; thinner is lighter and less durable |
| `COVER_FIT`, `DETENT` | 0.2, 0.2 | Cover slide clearance and snap strength |
| `RIM` | 0.8 | Bezel height above the glass |

Board geometry comes from LilyGO's published STEP models (`dimensions/` in [Xinyuan-LilyGO/T-Display-S3](https://github.com/Xinyuan-LilyGO/T-Display-S3)). The parts were checked against those models in three ways:

- Static interference between every part and the board, glass and LCD module.
- Clearance along the insertion path, so the board and cradle can actually go in.
- The cover's fit and detent in both its front and back positions.
