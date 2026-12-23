# Pocket case

A printed case for the reader: LilyGO T-Display-S3 **Touch** plus a 1S LiPo. It is built to ride loose in a pocket with keys and coins.

- The whole display and the touch margin around it stay open, including the home key.
- Both buttons press through flexures in the bezel.
- A cover closes over the face for the pocket. While you read, it stows on the back. It has no hinge. It slides off the USB end, turns over in your hand, and slides onto the back grooves.

| | |
|---|---|
| ![Reading](images/reading.png) | ![Pocket](images/pocket.png) |
| ![Exploded](images/exploded.png) | ![Section](images/section.png) |

Moving the cover from the back to the face:

![Cover: off the USB end, over, and on](images/cover.png)

| | |
|---|---|
| Outside | 36.8 x 64.7 x 21.7 mm (23.3 mm with the cover on), with the default 8 x 30 x 42 mm cell |
| Parts | body, cradle, lid, cover; all four fit one A1 mini plate |
| Hardware | 4 x M2 x 8 countersunk screws, a strip of thin double-sided tape |
| Filament | about 26 g, PETG and PLA (upper bound, solid model) |
| Supports | none |

## Before you print

1. **Caliper the battery.** The default is the 1000 mAh "803040" cell: 8 x 30 x 42 mm with a 60 to 70 mm lead and a 1.25 mm two-pin plug. Pouch cells often run a few tenths over nominal, so measure the thickness at the thickest point and the width across the tape. The bay allows 0.3 mm each side, 0.4 mm on top for swelling, and 0.4 mm at the far end. If your cell is larger, set `BATT_T`, `BATT_W` and `BATT_L` at the top of `rsvp_case.py` and rebuild (see below). The case width and thickness follow. Every millimetre of cell thickness adds a millimetre to the case, and the cell can be up to 42 mm long without making the case longer. The reader's own cell measured 39.87 x 29.8 x 7.87 mm, with a 70 mm lead leaving from one corner. That's under nominal everywhere, so the bay stays at the nominal size and any 803040 replacement fits. The tape holds the smaller cell in place.
2. **Glass and stack: measured.** The model uses caliper readings from the reader's own board: **7.8 mm** from the top of the glass to the back of the PCB (`GLASS_TOP_ABOVE_PCB_BACK`), and a **32.07 x 55 x 1.35 mm** glass (`GLASS_W`, `GLASS_L`, `GLASS_T`). LilyGO's models give 7.78 mm and a 1.0 mm cover glass, with the touch sensor's extra 0.4 mm drawn only inboard. Measured at the edge, the glass is 1.35 mm, and the cradle rails press on the underside of that edge, so `GLASS_T` sets their height. The bezel, button stems and USB opening key off the 7.8 mm. The pocket clearance around the glass is `GLASS_FIT`, per side; step 3 sets it. For a different board, measure these again: thickness at the very edge, beside the PCB, where the rails land.
3. **Print `rsvp_case_fitcheck.3mf` first.** It is the front 5 mm of the body: the bezel, the glass pocket and both buttons. It takes about 3 g. Press the board into it face down and check three things: the glass seats flat with no rock, the opening frames the display evenly, and each button clicks with a light press. If the buttons feel dead or need a hard push, the stack height differs from 7.8 mm. Adjust `GLASS_TOP_ABOVE_PCB_BACK` and rebuild.

   Print results so far. Glass fit: at 0.15 mm a side there was slight play; a ladder at 0.10, 0.07 and 0.04 mm felt the same, with a trace of side-to-side movement on each and none end to end. A clearance change that makes no difference means the pocket wall isn't what moves: the coupon's long side walls are 5 mm tall and open at the back, and they flex. The full body's walls are 20 mm tall and tied to the lid, and the cradle clamps the glass against the lip. `GLASS_FIT` is 0.07, which leaves margin for PETG shrinking about 0.08 mm more than the glass over 55 mm at -10 C. Buttons: at `STEM_GAP` 0.15 the pads stood proud of the face and pressed very lightly, which means the stems rest on the plungers. On a 4.75 mm stem, rounding to 0.16 mm layers plus the switch's height tolerance eats a 0.15 mm gap. That matters in a pocket: a proud pad is the first thing a key hits, and the front cover clears the pads by only 0.4 mm, so it could hold KEY down. Print `rsvp_case_stem_ladder.3mf`: three coupons at 0.35, 0.50 and 0.65 mm, marked with one, two and three dimples on the back rim. Pick the one whose pads sit flush with the face, with a little free travel before the click, and set `STEM_GAP` to its value. Result: at 0.50 the pads sit flush and press easily, so `STEM_GAP` is 0.50. Print the ladder again for a different printer or filament.
4. **No pin headers.** The case assumes the header holes along the long edges are empty.

## Printing (Bambu Studio, A1 mini)

Open `print/rsvp_case_all_parts.3mf` for the full set on one plate, or each part's own file. All parts are already oriented. The files are plain 3MF geometry, so choose the material, plate and process in Bambu Studio.

| Part | Faces the plate | Material | Process |
|---|---|---|---|
| Body | bezel face | PETG | 0.16 mm layers, 4 walls, 20% gyroid |
| Cover | outer face | PETG, two colours | 0.20 mm, 3 walls, 20% gyroid; label inlay on filament 2 |
| Cradle | wall tops | PLA | 0.20 mm, 3 walls, 25%; the shelf bridges 31 mm |
| Lid | outer face | PETG or PLA | 0.20 mm, 3 walls, 20% |

- **Cover label.** "RSVP READER" (Inter Display Black, strokes about 1.2 mm) is a flush inlay, 0.4 mm deep, in the cover's outer face. In `rsvp_case_cover.3mf` it is a separate part on filament 2, so with the AMS lite the cover prints red and the label black. In Bambu Studio's object list the cover shows two parts, `cover` and `label`. The label is on the face that prints against the plate, so the default view from above won't show it: tilt the view to look underneath, or check layer 1 in the sliced preview. The cover prints outer face down, so the label is only the first two layers and needs few filament changes. Flush lettering won't wear off in a pocket the way raised text would. If it ever opens as a single part, right-click it, choose Split > To parts, then select the letter parts and set them to black. Without the AMS, print the cover in one colour: the letters stay as a 0.4 mm engraving. Before printing, drag the layer slider to layer 1 and check that every letter is solid black. The first two label prints came out with the S red: the exporter wrote each mesh face with its own vertices, and the slicer couldn't close the S outline. Meshes are now welded, and a PrusaSlicer test fills the S on layer 1 like every other letter (94 percent against 2 to 8 percent before). It reads correctly with the reader held buttons and USB on the left; for the other way round (KEY on top, USB on the right) set `LABEL_USB_SIDE = "right"`. Change the text with `LABEL_TEXT` and `LABEL_SIZE`, or set `LABEL_TEXT = ""` for none.
- Use the **textured PEI plate**. The bezel prints face down, so the plate's texture becomes the front finish. The button marks are engraved into that face: a dot on KEY, a ring on BOOT.
- **Print the body in PETG.** Each button is a 0.7 mm cantilever cut into the bezel. In PETG the root stress per press is about 17 MPa. In PLA it is about 30 MPa, close to its fatigue limit, so the flexures would eventually crack at the root. PETG also takes pocket knocks and a hot car better.
- **Print the cradle in PLA.** Its shelf is a 31 mm bridge, printed after the walls on either side of the cell. PLA spans that cleanly, and PETG tends to sag. A sag faces the cell, so lay a straightedge across the shelf. A droop of more than 0.3 mm eats the swelling allowance.
- No supports and no brim are needed. If the cradle lifts at the corners, add a 3 mm brim to that part only.

## Assembly

1. **Battery to board.** Plug the cell into the board's battery socket. Check the red wire against the + mark first (see the main README).
2. **Board into body.** Put the USB end in first, tilted, so the USB-C nose slides into its opening in the end wall. Then lay the glass down into the bezel pocket. It should sit flat.
3. **Cradle.** Lower it in from the back. Its rails land on the glass overhang beside the PCB, the crossbar bridges the two connectors at the USB end, and two posts sit behind the switches.
4. **Cell.** Put a strip of thin double-sided tape on the shelf and lay the cell in its bay, lead end toward the USB end, pushed against the far end wall. A cell shorter than 42 mm then leaves its spare length at the lead end, where the lead folds, and the centre stop stays off the protection board under the tape. Use tape about 0.1 to 0.2 mm thick; foam tape uses up the swelling room. The plug's wires rise through the gap at the USB end of the shelf. Fold the spare lead into the space in front of the cell, on either side of the centre stop. A lead leaving from a corner runs along that side wall, past the stop. A lead leaving from the centre of the cell's end would hit the stop. Keep it below the top of the cradle walls, or the lid will pinch it.
5. **Lid.** Its locating ring presses down on the cradle, clamping the glass edge against the bezel. Drive the four M2 x 8 countersunk screws until snug, then stop. Thread-forming screws for plastic are ideal. Plain M2 machine screws also cut a thread in the 1.7 mm pilot holes.
6. **Cover.** Slide it on over the face from the USB end until it clicks. To read, slide it off the USB end, turn it over, and slide it onto the back from the same end, where it clicks the same way.

RST is behind the small hole in the side wall, near the USB end. To force download mode, hold BOOT and push a paper clip into that hole.

## How it works

- **Glass retention.** The glass is the reference for the whole case. It sits in a pocket that follows its rounded top edge, under a 0.8 mm bezel rim. The cradle rails clamp its long edges from behind, against the underside of the 1.35 mm edge, and 0.25 mm crush ribs on the rails take up print tolerance. The PCB hangs off the display as LilyGO assembles it. Nothing in the case presses on the board itself.
- **Buttons.** The switches face forward on the PCB ledge, 4.9 mm below the face. Each flexure carries a stem that rests 0.5 mm above its plunger in the model. Rounding to layer height and the switch's tolerance take up most of that, so the printed pads sit flush with a little free travel. Posts on the cradle back the PCB behind each switch, so a press never flexes the board or loads the display bond.
- **Pocket protection.**
  - Keys and coins: the cover leaves a 0.8 mm air gap over the glass.
  - Pocket pressure: the cover has relief pockets over the flexures, so pressure on it lands on the bezel and never presses KEY. KEY wakes the reader from deep sleep, so pocket presses would drain the battery.
- **Battery.** The cell sits in its own bay in the cradle: a shelf 0.6 mm above the tallest component under it, walls on both long sides, a stop wall at the far end (2.4 mm thick across its middle, so it survives support removal), and a centre stop at the lead end. Above it there is 0.4 mm of headroom for swelling. The lid's ring presses the cradle walls, never the cell. Above the board the case is 0.9 mm wider than the glass needs, to make room for those walls beside a 30 mm cell. The case width is computed from `BATT_W`.
- **Cover.** It is a separate part, not a hinged one. It runs in 45-degree dovetail grooves on both long sides, near the face and near the back. Both pairs of grooves have the same profile, so the cover fits either face. It always enters and leaves at the USB end, and it is clear of the case before it turns over. The plate is 1.6 mm, with a 1.0 mm round on the outer face edge and 0.5 mm rounds on the rim and the open end. Its walls run straight to the open end, so the wall ends are a full 1.2 mm, not a knife edge. A small bump near the USB end of each groove gives the detent. The lip only rides that bump during the last few millimetres of travel, so it does not wear.

## Changing the design

`rsvp_case.py` is a parametric [CadQuery](https://cadquery.readthedocs.io) model. Rebuild the print files with:

```
pip install cadquery
python case/rsvp_case.py
```

This writes `print/*.3mf` (oriented for printing) and `print/*.step` (in assembly position, for Fusion 360 or another CAD tool). The constants you are most likely to change:

| Constant | Default | Effect |
|---|---|---|
| `BATT_T`, `BATT_W`, `BATT_L` | 8.0, 30.0, 42.0 | Cell size; case thickness follows `BATT_T`, width follows `BATT_W` |
| `BATT_SIDE`, `BATT_SPARE` | 0.3, 0.4 | Clearance beside and above the cell |
| `STOP_T` | 2.4 | Far-end stop wall thickness, grown away from the cell (centre 26 mm, clear of the screw-boss gussets) |
| `GLASS_TOP_ABOVE_PCB_BACK` | 7.80 | Measured stack height (see above) |
| `GLASS_W`, `GLASS_T` | 32.07, 1.35 | Measured glass width and edge thickness; `GLASS_T` sets where the rails clamp |
| `GLASS_FIT` | 0.07 | Glass to pocket wall, per side |
| `FIT` | 0.15 | Lid ring to cavity wall |
| `STEM_GAP` | 0.50 | Button stem to plunger at rest in the model; confirmed flush by print. Re-check with the stem ladder on another printer |
| `BTN_T` | 0.7 | Flexure thickness; thinner is lighter and less durable |
| `COVER_FIT`, `DETENT` | 0.2, 0.2 | Cover slide clearance and snap strength |
| `COVER_T`, `COVER_EDGE_R`, `COVER_RIM_R` | 1.6, 1.0, 0.5 | Cover plate thickness (grows outward, fit unchanged) and edge rounds |
| `LABEL_TEXT`, `LABEL_SIZE`, `LABEL_DEPTH` | "RSVP READER", 7.5, 0.4 | Cover label inlay (about 52 x 5.6 mm), printed as its own part |
| `LABEL_USB_SIDE` | "left" | Which side the USB end and buttons are on as you read the label |
| `FRONT_GROOVE_SHIFT` | 0.25 | Front groove moved away from the face. Stowed on the back the cover was snug, but on the front it had 0.28 mm of play. 0.25 leaves about 0.04 mm; 0.28 is zero and above that is preload. The snap bump stays on the lip's centre line |
| `RIM` | 0.8 | Bezel height above the glass |

Board geometry comes from LilyGO's published STEP models (`dimensions/` in [Xinyuan-LilyGO/T-Display-S3](https://github.com/Xinyuan-LilyGO/T-Display-S3)). The parts were checked against those models in three ways:

- Static interference between every part and the board, glass and LCD module.
- Clearance along the insertion path, so the board and cradle can actually go in.
- The cover's fit and detent in both its front and back positions.
