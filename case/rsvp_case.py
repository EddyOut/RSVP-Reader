#!/usr/bin/env python3
"""
Pocket case for the RSVP Reader (LilyGO T-Display-S3 Touch + 1S LiPo).

Parametric CadQuery model. Run it to rebuild the print files:

    pip install cadquery
    python case/rsvp_case.py            # writes case/print/*.3mf and *.step

Coordinate frame (the board's own, taken from LilyGO's STEP model):
    x  across the board, 0 on the centreline. +x is the side with the RST switch.
    y  along the board, 0 at the USB-C edge of the PCB, increasing toward the far end.
    z  through the board, 0 at the PCB back face. The display faces -z, so the
       front of the case is at negative z and the back cover at positive z.

Parts:
    body    front shell: bezel, glass pocket, flexure buttons, USB and RST openings
    cradle  inner sled: clamps the glass edge to the bezel, backs up the buttons,
            carries the battery clear of the PCB
    lid     back cover, four M2 countersunk screws
    cover   slide-on face guard; rides in grooves on the front, stows on the back
"""
from __future__ import annotations

import math
import os
import sys
import zipfile
from dataclasses import dataclass

import cadquery as cq

# ---------------------------------------------------------------------------
# Board geometry. Measured from LilyGO's published STEP files
# (dimensions/t-display-s3-full.stp and CapacitiveTouchScreen.stp) and
# cross-checked against LilyGO's product photo of the touch version.
# ---------------------------------------------------------------------------
PCB_W = 25.5            # x
PCB_L = 60.7            # y, 0..PCB_L
PCB_T = 1.2             # z, -PCB_T..0

# Touch cover glass: 32 x 55 (32.07 measured), elliptical corners (6 x 8),
# rounded top edge. It overhangs the PCB by about 3.3 mm on each long side.
GLASS_W = 32.07         # measured; LilyGO's model says 32.0
GLASS_L = 55.0
GLASS_Y0 = 4.16         # USB-end edge of the glass
GLASS_CA = 6.0          # corner ellipse, x semi-axis
GLASS_CB = 8.0          # corner ellipse, y semi-axis
GLASS_T = 1.35          # measured at the edge: cover glass plus touch sensor (model: 1.0 + 0.4 inboard)
                        # The cradle rails bear on the underside, so this sets their height.
# The real corners are slightly fuller than an ellipse; the pocket uses tighter
# corner axes so the corners get clearance too (checked against LilyGO's STEP).
POCKET_CORNER = (5.4, 7.3)

# Height of the glass top above the PCB back face: LilyGO's LCD module (5.18
# above the PCB front) + the touch stack. Measured with calipers, glass top to
# PCB back away from components: 7.8 (7.78 derived from the models).
GLASS_TOP_ABOVE_PCB_BACK = 7.80

ACTIVE = (-11.35, 11.35, 12.18, 54.90)   # LCD active area x0, x1, y0, y1

# Front-side parts on the USB-end ledge
USB_CX, USB_CZ = -0.15, -2.78            # USB-C receptacle centre (x, z)
USB_TIP_Y = -1.2                         # receptacle protrudes past the PCB edge
SW_TOP_Z = -3.70                         # tactile switch plunger tops
SW_KEY = (-9.35, 2.40)                   # IO14 "KEY": play/pause, wakes from sleep
SW_BOOT = (8.75, 2.25)                   # IO0 "BOOT": back one sentence
# Back-side parts
STEMMA_TOP_Z = 2.80                      # JST-SH connector behind the BOOT switch
JST_TOP_Z = 3.50                         # battery connector, x -3.6..3.4, y 0.3..5.5
BACK_PARTS_MAX_Z = 2.00                  # tallest part under the battery shelf (y > 13)
RST = (10.3, 0.9, 13.2)                  # side switch: y, z, tip x

# ---------------------------------------------------------------------------
# Battery. Default: the 1000 mAh "803040" cell (8 x 30 x 42, lead and 1.25 mm
# two-pin plug at one end) that the reader is built with. Change these three
# numbers to your calipered cell; the bay, case width, lid height and screw
# bosses all follow. The lead end faces the USB end, where the spare lead
# folds into the bay in front of the cell.
# ---------------------------------------------------------------------------
BATT_T = 8.0
BATT_W = 30.0
BATT_L = 42.0
BATT_SPARE = 0.4        # swelling allowance above the cell
BATT_SIDE = 0.3         # clearance each side of the cell
BAY_WALL = 1.0          # cradle side walls beside the cell
BAY_GAP = 0.3           # cradle side wall to case wall
STOP_T = 2.4            # far-end battery stop wall; grows away from the cell (was 0.8, broke on support removal)
STOP_HALF_W = 13.0      # thickened part of the stop wall, |x|; clear of the boss gussets

# ---------------------------------------------------------------------------
# Case design parameters
# ---------------------------------------------------------------------------
FIT = 0.15              # printed-part to printed-part clearance (lid ring)
GLASS_FIT = 0.07        # glass to pocket wall, per side. The 0.10/0.07/0.04 ladder felt
                        # the same; 0.07 keeps margin for PETG shrinking onto the glass in the cold.
WALL = 1.8              # side walls
END_WALL_USB = 1.6
END_WALL_FAR = 1.8
RIM = 0.8               # bezel height above the glass
FACE_PLATE = 1.2        # bezel thickness away from the glass
CORNER_R = 3.5          # outer plan corner radius
EDGE_CHAMFER = 0.6
LID_T = 1.4
SHELF_Z = 2.6           # underside of the battery shelf (0.6 over the tallest part)
SHELF_T = 0.7

# Flexure buttons (cantilevers cut into the bezel over each switch)
BTN_T = 0.7             # tongue thickness
BTN_SLOT = 0.45
BTN_Y = (-0.2, 3.3)     # tongue extent along y
BTN_X_IN = 6.2          # free end, |x|
BTN_X_HINGE = 16.0      # root, |x|
STEM_R = 1.0
STEM_GAP = 0.50         # stem tip to plunger at rest in the model; confirmed by print: pads flush, light press
# 0.15 printed with the pads standing proud: the stems rest on the plungers. Layer
# rounding on a 4.75 mm stem and switch height tolerance eat a 0.15 gap. One coupon per
# value, marked with 1, 2, 3 dimples on the back rim; pick the one with flush pads.
# Re-run it on another printer or filament.
STEM_GAP_LADDER = (0.35, 0.50, 0.65)
STEM_Y = 2.0

# Slide cover and its grooves
GROOVE_FROM_FACE = 2.7  # groove centre below the front face / above the back face
GROOVE_HALF = 1.0       # half-height at the wall surface
GROOVE_DEPTH = 0.8      # 45 degree flanks, so 0.2 half-height at the bottom
COVER_T = 1.6            # plate; 1.2 behind the 0.4 label. Grows outward only, fit unchanged
COVER_WALL = 1.2
COVER_EDGE_R = 1.0       # round on the outer face perimeter (the plate side; prints on the bed)
COVER_RIM_R = 0.5        # round on the outer rim edge and the open end
COVER_FIT = 0.2
DETENT = 0.2            # interference of the snap bump
# Front groove offset from the face, beyond nominal. The cover was snug stowed on the
# back (the lid's stack-up pulls its lips against the groove flanks) but loose on the
# front, where it had the full 0.28 mm of lip play. Moving the body's front groove away
# from the face takes that play out: 0.28 is zero play, more is preload. Body only.
# At 0.25 the front cover has about 0.04 mm of lift and side play left.
FRONT_GROOVE_SHIFT = 0.25
DETENT_Y = 3.6           # near the USB end: the lip rides the bump only for the last 3 mm

# Cover label: a flush inlay in the cover's outer face, its own part in the 3MF so
# Bambu Studio can print it in a second filament (black on a red cover). The cover
# prints outer face down, so the label is in the first LABEL_DEPTH of the print
# and needs only a couple of filament changes. Reads along the long axis, the way
# the reader is held (LABEL_USB_SIDE).
LABEL_TEXT = "RSVP READER"
LABEL_SIZE = 7.5        # font size; about 52 x 5.7 mm for "RSVP READER" in Inter Display Black
LABEL_DEPTH = 0.4       # two 0.2 mm layers; the cover plate is 1.2
# Black weight: strokes about 1.2 mm, three 0.42 mm lines. Bold's 0.85 mm curves
# printed with gaps; the S came out red.
LABEL_FONTS = ("/usr/share/fonts/opentype/inter/InterDisplay-Black.otf",
               "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf")
# Which side the USB end (and the buttons) is on as you read the label from the front.
# "left": held with the buttons on the left. "right": held with KEY on top, USB at the right.
LABEL_USB_SIDE = "left"
LABEL_DEFLECTION = 0.01  # glyph curves become polygons this close to the true outline

# Screws: M2 x 8 countersunk, thread-forming into the bosses.
BOSS_R = 1.75
PILOT_D = 1.7
SCREW_D = 2.3
CSK_D = 4.2

# ---------------------------------------------------------------------------
# Derived
# ---------------------------------------------------------------------------
Z_GLASS_TOP = -GLASS_TOP_ABOVE_PCB_BACK
Z_GLASS_BOT = Z_GLASS_TOP + GLASS_T
Z_FACE = Z_GLASS_TOP - RIM
Z_PLATE_UNDER = Z_FACE + FACE_PLATE
Z_BAY0 = SHELF_Z + SHELF_T
Z_LID_IN = Z_BAY0 + BATT_T + BATT_SPARE
Z_BACK = Z_LID_IN + LID_T

GLASS_CY = GLASS_Y0 + GLASS_L / 2
CAV_X = GLASS_W / 2 + GLASS_FIT               # 16.105, around the glass
# Above the board the cavity widens if the cell needs it (16.6 for a 30 mm cell).
CAV_XB = max(CAV_X, BATT_W / 2 + BATT_SIDE + BAY_WALL + BAY_GAP)
Z_WIDE = SHELF_Z - 0.4
CAV_Y0 = -0.3
CAV_Y1 = PCB_L + 0.25
OUT_X = CAV_XB + WALL
OUT_Y0 = CAV_Y0 - END_WALL_USB
OUT_Y1 = CAV_Y1 + END_WALL_FAR
INNER_R = CORNER_R - WALL

ZC_FRONT = Z_FACE + GROOVE_FROM_FACE
ZC_BACK = Z_BACK - GROOVE_FROM_FACE

RAIL_X0 = PCB_W / 2 + 0.6                    # 13.35, clear of the PCB edge
RAIL_X1 = CAV_X - 0.3                         # 15.805
# Bosses sit outside the board's plan silhouette, so the board drops in past them.
BOSSES = [(sx * (OUT_X - 3.3), y) for y in (1.3, CAV_Y1 - 0.95) for sx in (-1, 1)]
SPIGOT = 1.0            # lid locating ring depth; it also presses the cradle rails
Z_BOSS0 = 4.0
BATT_Y1 = CAV_Y1 - 4.35
BATT_Y0 = BATT_Y1 - BATT_L
BAY_X = BATT_W / 2 + BATT_SIDE                # cell clearance, |x|
BAY_Y0 = 5.4                                  # bay starts just past the crossbar
SHELF_Y0 = 10.0                               # open below this: the lead rises from the plug


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
def box(x0, x1, y0, y1, z0, z1) -> cq.Workplane:
    return cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))


def rrect(x0, x1, y0, y1, z0, z1, r) -> cq.Workplane:
    w = cq.Workplane("XY").box(x1 - x0, y1 - y0, z1 - z0, centered=False).translate((x0, y0, z0))
    return w.edges("|Z").fillet(r) if r > 0 else w


def cyl(cx, cy, r, z0, z1) -> cq.Workplane:
    return cq.Workplane("XY").workplane(offset=z0).center(cx, cy).circle(r).extrude(z1 - z0)


def glass_prism(grow: float, z0: float, z1: float) -> cq.Workplane:
    """Glass outline (rectangle with elliptical corners), grown by `grow`, as a prism."""
    hw, hl = GLASS_W / 2 + grow, GLASS_L / 2 + grow
    a, b = POCKET_CORNER[0] + grow, POCKET_CORNER[1] + grow
    h = z1 - z0
    s = box(-hw, hw, GLASS_CY - hl + b, GLASS_CY + hl - b, z0, z1)
    s = s.union(box(-hw + a, hw - a, GLASS_CY - hl, GLASS_CY + hl, z0, z1))
    for sx in (-1, 1):
        for sy in (-1, 1):
            e = (cq.Workplane("XY").workplane(offset=z0)
                 .center(sx * (hw - a), GLASS_CY + sy * (hl - b)).ellipse(a, b).extrude(h))
            s = s.union(e)
    return s


def outline(grow: float, z0: float, z1: float, open_usb_end: bool = False) -> cq.Workplane:
    """Body plan outline grown by `grow`."""
    s = rrect(-OUT_X - grow, OUT_X + grow, OUT_Y0 - grow, OUT_Y1 + grow, z0, z1, CORNER_R + grow)
    if open_usb_end:
        s = s.union(box(-OUT_X - grow, OUT_X + grow, OUT_Y0 - 20, (OUT_Y0 + OUT_Y1) / 2, z0, z1))
    return s


def groove_profile(zc: float, x_surface: float, depth: float, half_top: float, y0: float, y1: float,
                   side: int) -> cq.Workplane:
    """Trapezoid running along y; wide at the wall surface, 45 degree flanks."""
    xs, xd = side * x_surface, side * (x_surface - depth)
    hb = half_top - depth
    pts = [(xs + side * 0.5, zc - half_top - 0.5), (xs, zc - half_top), (xd, zc - hb),
           (xd, zc + hb), (xs, zc + half_top), (xs + side * 0.5, zc + half_top + 0.5)]
    prof = cq.Workplane("XZ").polyline(pts).close().extrude(-(y1 - y0))
    return prof.translate((0, y0, 0))


# ---------------------------------------------------------------------------
# Parts
# ---------------------------------------------------------------------------
def make_body() -> cq.Workplane:
    body = rrect(-OUT_X, OUT_X, OUT_Y0, OUT_Y1, Z_FACE, Z_LID_IN, CORNER_R)
    body = body.faces("<Z").edges().chamfer(EDGE_CHAMFER)

    # Main cavity, open at the back, starting at the glass underside.
    body = body.cut(rrect(-CAV_X, CAV_X, CAV_Y0, CAV_Y1, Z_GLASS_BOT, Z_BACK + 1, INNER_R))
    if CAV_XB > CAV_X:
        body = body.cut(rrect(-CAV_XB, CAV_XB, CAV_Y0, CAV_Y1, Z_WIDE, Z_BACK + 1, INNER_R))
    # Space under the bezel at the USB end (switches, USB receptacle, stems).
    body = body.cut(box(-CAV_X, CAV_X, CAV_Y0, GLASS_Y0 - GLASS_FIT - 0.25, Z_PLATE_UNDER, Z_GLASS_BOT + 0.01))

    # Glass pocket, stepped to follow the glass's rounded top edge.
    # (inset from glass edge, depth of the step below the glass top; the last
    # step is the 0.9 mm lip that holds the glass, 0.06 clear of it)
    for inset, d in ((-GLASS_FIT, 0.20), (0.30, 0.05), (0.90, -0.06)):
        body = body.cut(glass_prism(-inset, Z_GLASS_TOP + d, Z_GLASS_BOT + 0.3))

    # Display opening: the whole active area, the home-key ring and the glass's
    # touch margin stay uncovered. 45 degree lead-in at the face.
    ox, oy0, oy1, orad = 13.2, 5.5, 56.3, 3.5
    body = body.cut(rrect(-ox, ox, oy0, oy1, Z_FACE - 1, Z_GLASS_TOP, orad))
    lead = 0.55
    body = body.cut(
        cq.Workplane("XY").workplane(offset=Z_FACE - 0.01).sketch()
        .rect(2 * (ox + lead), oy1 - oy0 + 2 * lead).vertices().fillet(orad + lead).finalize()
        .extrude(lead + 0.01, taper=45).translate((0, (oy0 + oy1) / 2, 0)))

    # Flexure buttons
    for (sx, (swx, swy)) in ((-1, SW_KEY), (1, SW_BOOT)):
        xin, xh = sx * BTN_X_IN, sx * BTN_X_HINGE
        xa, xb = min(xin, xh), max(xin, xh)
        y0, y1 = BTN_Y
        s = BTN_SLOT
        # U-shaped slot: both long sides plus the free end
        body = body.cut(box(xa - (s if sx < 0 else 0), xb + (s if sx > 0 else 0),
                            y0 - s, y0, Z_FACE - 1, Z_PLATE_UNDER + 0.01))
        body = body.cut(box(xa - (s if sx < 0 else 0), xb + (s if sx > 0 else 0),
                            y1, y1 + s, Z_FACE - 1, Z_PLATE_UNDER + 0.01))
        fx0, fx1 = (xin, xin + s) if sx < 0 else (xin - s, xin)
        body = body.cut(box(fx0, fx1, y0 - s, y1 + s, Z_FACE - 1, Z_PLATE_UNDER + 0.01))
        # thin the tongue from below
        body = body.cut(box(xa, xb, y0, y1, Z_FACE + BTN_T, Z_PLATE_UNDER + 0.01))
        # stem down to the switch plunger
        body = body.union(cyl(swx, STEM_Y, STEM_R, Z_FACE + BTN_T - 0.01, SW_TOP_Z - STEM_GAP))
        # tactile mark over the stem: KEY a dot, BOOT a ring (0.3 deep, printed on the bed)
        if sx < 0:
            body = body.cut(cyl(swx, 1.55, 0.75, Z_FACE - 0.1, Z_FACE + 0.3))
        else:
            body = body.cut(cyl(swx, 1.55, 0.95, Z_FACE - 0.1, Z_FACE + 0.3)
                            .cut(cyl(swx, 1.55, 0.5, Z_FACE - 0.2, Z_FACE + 0.4)))

    # USB-C opening (12.6 x 7.0 clears the common overmoulds), lead-in on the outside
    ux0, ux1 = USB_CX - 6.3, USB_CX + 6.3
    uz0, uz1 = USB_CZ - 3.5, USB_CZ + 3.5
    body = body.cut(box(ux0, ux1, OUT_Y0 - 1, CAV_Y0 + 0.5, uz0, uz1).edges("|Y").fillet(2.4))
    body = body.cut(
        cq.Workplane("XZ").workplane(offset=-OUT_Y0 - 0.01).sketch()
        .rect(12.6 + 1.0, 7.0 + 1.0).vertices().fillet(2.9).finalize()
        .extrude(0.5, taper=45).translate((USB_CX, 0, USB_CZ)))

    # RST: paper-clip hole in the +x wall, countersunk
    ry, rz, _ = RST
    pin = cq.Workplane("YZ").workplane(offset=CAV_X - 1).center(ry, rz).circle(0.9).extrude(WALL + 2)
    body = body.cut(pin)
    body = body.cut(cq.Workplane("YZ").workplane(offset=OUT_X + 0.01).center(ry, rz).circle(1.6)
                    .workplane(offset=-0.7).circle(0.9).loft())

    # Screw bosses for the lid, hung off the walls with 45 degree gussets
    for (bx, by) in BOSSES:
        sx = 1 if bx > 0 else -1
        sy = -1 if by < 30 else 1
        body = body.union(cyl(bx, by, BOSS_R, Z_BOSS0, Z_LID_IN))
        # gusset apex buried in the wall corner
        cx = sx * (CAV_XB - INNER_R + 1.6)
        cy = (CAV_Y0 + INNER_R - 1.6) if sy < 0 else (CAV_Y1 - INNER_R + 1.6)
        g = (cq.Workplane("XY").workplane(offset=Z_BOSS0 - 3.6).center(cx, cy).circle(0.4)
             .workplane(offset=3.6).center(bx - cx, by - cy).circle(BOSS_R).loft())
        body = body.union(g)
        body = body.cut(cyl(bx, by, PILOT_D / 2, Z_LID_IN - 6.5, Z_LID_IN + 0.1))

    # Cover grooves on both long sides, front and back, with snap bumps
    for side in (-1, 1):
        # (groove centre, bump centre): the front bump stays on the lip's centre line
        for zc, zb in ((ZC_FRONT + FRONT_GROOVE_SHIFT, ZC_FRONT), (ZC_BACK, ZC_BACK)):
            body = body.cut(groove_profile(zc, OUT_X, GROOVE_DEPTH, GROOVE_HALF, OUT_Y0 - 5, OUT_Y1 + 5, side))
            xf = side * (OUT_X - GROOVE_DEPTH)
            bump = (cq.Workplane("XY").workplane(offset=zb - 0.2)
                    .polyline([(xf - side * 0.05, DETENT_Y - 1.6), (xf + side * (DETENT + 0.25), DETENT_Y),
                               (xf - side * 0.05, DETENT_Y + 1.6)]).close().extrude(0.4))
            body = body.union(bump)
    return body


def make_cradle() -> cq.Workplane:
    zb = Z_GLASS_BOT
    z_top = Z_LID_IN - SPIGOT
    y_end = BATT_Y1 + BATT_SPARE + 0.8        # far end of the rails, side walls and full-width stop wall
    parts = []
    for sx in (-1, 1):
        xa, xb = (-RAIL_X1, -RAIL_X0) if sx < 0 else (RAIL_X0, RAIL_X1)
        rail = box(xa, xb, 3.9, y_end, zb, z_top)
        # Contact with the glass only along its straight edge; relieved elsewhere.
        rail = rail.cut(box(xa - 1, xb + 1, 0, 13.0, zb - 1, zb + 0.5))
        rail = rail.cut(box(xa - 1, xb + 1, 50.5, 70, zb - 1, zb + 0.5))
        # Crush ribs on the contact face take up print tolerance.
        for y in (16.0, 24.0, 32.0, 40.0, 48.0):
            rail = rail.union(box(xa + 0.6, xb - 0.6, y - 0.6, y + 0.6, zb - 0.25, zb + 0.01))
        # Side wall beside the cell, out in the wider part of the case
        wa, wb = (-(CAV_XB - BAY_GAP), -BAY_X) if sx < 0 else (BAY_X, CAV_XB - BAY_GAP)
        rail = rail.union(box(wa, wb, 3.9, y_end, SHELF_Z, z_top))
        if sx > 0:  # paper-clip path to RST
            ry, rz, _ = RST
            rail = rail.cut(cq.Workplane("YZ").workplane(offset=xa - 1).center(ry, rz).circle(1.25).extrude(4))
        parts.append(rail)
    c = parts[0].union(parts[1])
    # Battery shelf, bridging the rails, and the stop wall at the far end
    c = c.union(box(-RAIL_X1, RAIL_X1, SHELF_Y0, y_end, SHELF_Z, Z_BAY0))
    c = c.union(box(-RAIL_X1, RAIL_X1, BATT_Y1 + BATT_SPARE, y_end, Z_BAY0 - 0.01, z_top))
    # Thicken the stop wall away from the cell, between the screw bosses: their
    # gussets sit outboard of |x| 13.2 and the cradle must drop in past them.
    y_stop = BATT_Y1 + BATT_SPARE + STOP_T
    assert y_stop <= CAV_Y1 - 0.6, "stop wall too thick for the cavity"
    c = c.union(box(-STOP_HALF_W, STOP_HALF_W, y_end - 0.01, y_stop, SHELF_Z, z_top))
    # The bay for the cell and its folded lead
    c = c.cut(box(-BAY_X, BAY_X, BAY_Y0, BATT_Y1 + BATT_SPARE, Z_BAY0, z_top + 1))
    # Stop at the lead end: central, so the lead passes on either side
    c = c.union(box(-7.0, 7.0, BATT_Y0 - 1.2, BATT_Y0 - BATT_SPARE, Z_BAY0 - 0.01, z_top))
    # Crossbar over the USB-end connectors, with posts that back up the PCB
    # behind each button so presses do not flex the board.
    c = c.union(box(-RAIL_X1, RAIL_X1, 3.9, 4.9, 3.8, 5.4))
    c = c.union(box(-12.0, 12.0, 0.4, 4.9, 3.8, 5.4))
    # legs from the crossbar to the lid ring: carry it in print and in use
    for sx in (-1, 1):
        c = c.union(box(min(sx * 11.0, sx * 12.0), max(sx * 11.0, sx * 12.0), 0.4, 4.9, 5.39, z_top))
    c = c.union(cyl(SW_KEY[0], STEM_Y + 0.3, 1.5, 0.15, 3.81))
    c = c.union(cyl(SW_BOOT[0], STEM_Y + 0.3, 1.5, STEMMA_TOP_Z + 0.15, 3.81))
    for (bx, by) in BOSSES:  # keep clear of the screw bosses
        c = c.cut(cyl(bx, by, BOSS_R + 0.35, Z_BOSS0 - 4, Z_LID_IN + 1))
    return c


def make_lid() -> cq.Workplane:
    """Full-outline cap on the wall tops, with a locating ring that also presses
    the cradle rails down onto the glass edge."""
    lid = rrect(-OUT_X, OUT_X, OUT_Y0, OUT_Y1, Z_LID_IN, Z_BACK, CORNER_R)
    lid = lid.faces(">Z").edges().chamfer(EDGE_CHAMFER)
    g = FIT
    ring = rrect(-CAV_XB + g, CAV_XB - g, CAV_Y0 + g, CAV_Y1 - g, Z_LID_IN - SPIGOT, Z_LID_IN + 0.01, INNER_R - g)
    ring = ring.cut(rrect(-RAIL_X0 + 0.6, RAIL_X0 - 0.6, CAV_Y0 + 2.2, CAV_Y1 - 2.2,
                          Z_LID_IN - SPIGOT - 1, Z_LID_IN + 1, 1.5))
    # clear of the cell and its lead: the ring bears on the bay's side walls there
    ring = ring.cut(box(-BAY_X - 0.1, BAY_X + 0.1, BAY_Y0 - 0.4, BATT_Y1 + BATT_SPARE + 0.4,
                        Z_LID_IN - SPIGOT - 1, Z_LID_IN + 1))
    for (bx, by) in BOSSES:
        ring = ring.cut(cyl(bx, by, BOSS_R + 0.3, Z_LID_IN - 3, Z_LID_IN + 1))
    lid = lid.union(ring)
    for (bx, by) in BOSSES:
        lid = lid.cut(cyl(bx, by, SCREW_D / 2, Z_LID_IN - 1, Z_BACK + 1))
        depth = (CSK_D - SCREW_D) / 2
        lid = lid.cut(cq.Workplane("XY").workplane(offset=Z_BACK - depth).center(bx, by)
                      .circle(SCREW_D / 2).workplane(offset=depth + 0.01).circle(CSK_D / 2 + 0.01).loft())
    return lid


def make_label() -> cq.Workplane:
    """The label text, flush with the cover's outer face (cover in its front position)."""
    font = next((f for f in LABEL_FONTS if os.path.exists(f)), None)
    kw = {"fontPath": font} if font else {"font": "Sans", "kind": "bold"}
    glyphs = cq.Workplane("XY").text(LABEL_TEXT, LABEL_SIZE, LABEL_DEPTH, halign="center", valign="center", **kw)
    # Rebuild each glyph from polygons: flat-sided walls slice predictably, and the
    # cover's recess (cut with this same solid) gets identical edges.
    from OCP.BRepAdaptor import BRepAdaptor_CompCurve
    from OCP.GCPnts import GCPnts_QuasiUniformDeflection

    def polygon(wire):
        c = BRepAdaptor_CompCurve(wire.wrapped)
        d = GCPnts_QuasiUniformDeflection(c, LABEL_DEFLECTION)
        pts = []
        for i in range(1, d.NbPoints() + 1):
            q = c.Value(d.Parameter(i))
            v = cq.Vector(q.X(), q.Y(), 0)
            if not pts or (v - pts[-1]).Length > 1e-4:
                pts.append(v)
        if (pts[0] - pts[-1]).Length <= 1e-4:
            pts.pop()
        return cq.Wire.makePolygon(pts, close=True)

    solids = []
    for f in glyphs.faces("<Z").vals():
        face = cq.Face.makeFromWires(polygon(f.outerWire()), [polygon(w) for w in f.innerWires()])
        solids.append(cq.Solid.extrudeLinear(face, cq.Vector(0, 0, LABEL_DEPTH)))
    t = cq.Workplane("XY").newObject([cq.Compound.makeCompound(solids)])
    # Text is built readable from +z. Seen from the front (-z) with KEY at the top
    # (USB at the right), "right" is -y and "up" is -x: a half turn about (1, -1, 0)
    # maps x->-y, y->-x, z->-z.
    t = t.rotate((0, 0, 0), (1, -1, 0), 180)
    if LABEL_USB_SIDE == "left":
        # Held the other way round: a half turn in the face plane, so right is +y and up is +x.
        t = t.rotate((0, 0, 0), (0, 0, 1), 180)
    else:
        assert LABEL_USB_SIDE == "right", LABEL_USB_SIDE
    bb = t.val().BoundingBox()
    z_out = Z_FACE - COVER_T
    yc = (OUT_Y0 + OUT_Y1) / 2 + 1.5          # a little toward the closed end, clear of the button reliefs
    return t.translate((-(bb.xmin + bb.xmax) / 2, yc - (bb.ymin + bb.ymax) / 2, z_out - bb.zmin))


def make_cover() -> cq.Workplane:
    """Built in its front (closed) position."""
    z_top = Z_FACE - COVER_T
    z_bot = ZC_FRONT + GROOVE_HALF + 0.4
    g = COVER_FIT
    # Square in plan at the open end: following the body's corner radius there
    # thinned the walls to a knife edge where the end is cut off.
    shell = outline(g + COVER_WALL, z_top, z_bot, open_usb_end=True)
    shell = shell.faces("<Z").edges().fillet(COVER_EDGE_R)       # outer face perimeter
    shell = shell.faces(">Z").edges().fillet(COVER_RIM_R)        # rim, outside edge
    shell = shell.cut(box(-50, 50, OUT_Y0 - 20, OUT_Y0, z_top - 1, z_bot + 1))     # open USB end
    shell = shell.cut(outline(g, Z_FACE, z_bot + 1, open_usb_end=True))
    # Open end: round the plate's outer edge and the wall ends, both sides of the
    # wall (the inside round is a lead-in onto the body). The plate's inner edge stays.
    shell = shell.edges(cq.selectors.BoxSelector((-50, OUT_Y0 - 0.01, z_top - 0.01),
                                                 (50, OUT_Y0 + 0.01, z_bot + 0.01))) \
        .edges(cq.selectors.InverseSelector(cq.selectors.BoxSelector(
            (-OUT_X - g + 0.01, OUT_Y0 - 1, Z_FACE - 0.01), (OUT_X + g - 0.01, OUT_Y0 + 1, z_bot + 1)))) \
        .fillet(COVER_RIM_R)
    # Lips that ride in the body grooves, straight part of the sides only
    # The lip starts 1.2 mm ahead of its notch: that short tooth is what snaps
    # over the bump, so the bump is ridden only in the last few mm of travel.
    ly0, ly1 = DETENT_Y - 3.2, OUT_Y1 - CORNER_R - 0.6
    for side in (-1, 1):
        x_in = OUT_X + g
        tip = OUT_X - GROOVE_DEPTH + 0.3
        hw_tip = GROOVE_HALF - GROOVE_DEPTH + (tip - (OUT_X - GROOVE_DEPTH)) - 0.28
        hw_in = hw_tip + (x_in - tip)
        pts = [(side * (x_in + 0.3), ZC_FRONT - hw_in - 0.3), (side * tip, ZC_FRONT - hw_tip),
               (side * tip, ZC_FRONT + hw_tip), (side * (x_in + 0.3), ZC_FRONT + hw_in + 0.3)]
        lip = cq.Workplane("XZ").polyline(pts).close().extrude(-(ly1 - ly0)).translate((0, ly0, 0))
        shell = shell.union(lip)
        # Notch that the snap bump drops into
        notch = (cq.Workplane("XY").workplane(offset=ZC_FRONT - 1)
                 .polyline([(side * (tip - 0.05), DETENT_Y - 2.0), (side * (tip + DETENT + 0.35), DETENT_Y),
                            (side * (tip - 0.05), DETENT_Y + 2.0)]).close().extrude(2))
        shell = shell.cut(notch)
    # Relief over the flexure buttons, so pressure on the closed cover never
    # reaches them.
    for sx in (-1, 1):
        xa, xb = sorted((sx * (BTN_X_IN - 0.6), sx * (BTN_X_HINGE + 0.4)))
        shell = shell.cut(box(xa, xb, BTN_Y[0] - 0.9, BTN_Y[1] + 0.9, Z_FACE - 0.5, Z_FACE + 0.1))
    if LABEL_TEXT:
        shell = shell.cut(make_label())
    return shell


# ---------------------------------------------------------------------------
# Print orientation and export
# ---------------------------------------------------------------------------
PRINT = {
    # name: (builder, flip so this face lands on the plate)
    "body": (make_body, False),        # bezel face down on textured PEI
    "cradle": (make_cradle, True),     # wall tops down
    "lid": (make_lid, True),           # outer face down
    "cover": (make_cover, False),      # outer face down
}


def oriented(shape: cq.Workplane, flip: bool, *also: cq.Workplane):
    """Print pose: flipped if asked, centred, on z = 0. Shapes in `also` (such as the
    cover label) get the same move, so they stay registered; then a list is returned."""
    def pose(s):
        return s.rotate(cq.Vector(0, 0, 0), cq.Vector(0, 1, 0), 180) if flip else s
    s = pose(shape.val())
    bb = s.BoundingBox()
    d = cq.Vector(-(bb.xmin + bb.xmax) / 2, -(bb.ymin + bb.ymax) / 2, -bb.zmin)
    if not also:
        return s.translate(d)
    return [s.translate(d)] + [pose(a.val()).translate(d) for a in also]


def mesh(shape: cq.Shape, tol=0.01, ang=0.15):
    """Indexed, welded triangle mesh. CadQuery tessellates face by face with its own
    copy of every vertex, so neighbouring faces don't share points. The 3MF spec wants
    a manifold mesh by vertex index, and a slicer chains its contours along shared
    edges: unwelded, the many small faces of a curved letter sliced into broken loops
    and printed empty. Vertices on the same point are merged here."""
    verts, tris = shape.tessellate(tol, ang)
    index, out_v, remap = {}, [], []
    for v in verts:
        key = (round(v.x, 5), round(v.y, 5), round(v.z, 5))
        if key not in index:
            index[key] = len(out_v)
            out_v.append((v.x, v.y, v.z))
        remap.append(index[key])
    out_t = []
    for a, b, c in tris:
        a, b, c = remap[a], remap[b], remap[c]
        if a != b and b != c and a != c:
            out_t.append((a, b, c))
    return out_v, out_t


def write_3mf(path: str, objects: list):
    """Plain 3MF (core spec). Bambu Studio opens it as geometry; settings come from the slicer.
    An object is (name, shape, (x, y)), or (name, [(part name, shape, filament), ...], (x, y))
    for one object made of several parts. A multi-part object is written as one mesh
    object per part plus a container object whose <components> list them. Bambu Studio
    makes each component a part, and takes each part's name and filament from
    Metadata/model_settings.config, keyed by the part's object id."""
    res, items, cfg = [], [], []
    oid = 0

    def mesh_object(name, shp):
        nonlocal oid
        oid += 1
        v, t = mesh(shp)
        vs = "".join(f'<vertex x="{x:.4f}" y="{y:.4f}" z="{z:.4f}"/>' for x, y, z in v)
        ts = "".join(f'<triangle v1="{a}" v2="{b}" v3="{c}"/>' for a, b, c in t)
        res.append(f'<object id="{oid}" name="{name}" type="model"><mesh><vertices>{vs}</vertices>'
                   f'<triangles>{ts}</triangles></mesh></object>')
        return oid

    for name, shp, (px, py) in objects:
        if isinstance(shp, list):
            part_ids = [(mesh_object(pn, ps), pn, fil) for pn, ps, fil in shp]
            oid += 1
            comps = "".join(f'<component objectid="{pid}"/>' for pid, _, _ in part_ids)
            res.append(f'<object id="{oid}" name="{name}" type="model"><components>{comps}</components></object>')
            parts = "".join(f'<part id="{pid}" subtype="normal_part">'
                            f'<metadata key="name" value="{pn}"/><metadata key="extruder" value="{fil}"/></part>'
                            for pid, pn, fil in part_ids)
            cfg.append(f'<object id="{oid}"><metadata key="name" value="{name}"/>'
                       f'<metadata key="extruder" value="{part_ids[0][2]}"/>{parts}</object>')
            top = oid
        else:
            top = mesh_object(name, shp)
        items.append(f'<item objectid="{top}" transform="1 0 0 0 1 0 0 0 1 {px:.3f} {py:.3f} 0"/>')
    model = ('<?xml version="1.0" encoding="UTF-8"?>\n'
             '<model unit="millimeter" xml:lang="en-US" '
             'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">'
             '<metadata name="Title">RSVP Reader case</metadata>'
             '<metadata name="Application">rsvp_case.py (CadQuery)</metadata>'
             f'<resources>{"".join(res)}</resources><build>{"".join(items)}</build></model>')
    ct = ('<?xml version="1.0" encoding="UTF-8"?>\n'
          '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
          '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
          '<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>'
          '<Default Extension="config" ContentType="text/xml"/>'
          '</Types>')
    rels = ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
            '<Relationship Target="/3D/3dmodel.model" Id="rel0" '
            'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>')
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", ct)
        z.writestr("_rels/.rels", rels)
        z.writestr("3D/3dmodel.model", model)
        if cfg:
            z.writestr("Metadata/model_settings.config",
                       '<?xml version="1.0" encoding="UTF-8"?>\n<config>' + "".join(cfg) + '</config>')


def body_with_stem_gap(g: float) -> cq.Workplane:
    """make_body() with STEM_GAP = g, then restored."""
    global STEM_GAP
    saved = STEM_GAP
    STEM_GAP = g
    try:
        return make_body()
    finally:
        STEM_GAP = saved


def make_coupon(body: cq.Workplane, marks: int = 0) -> cq.Workplane:
    """Front 5 mm of the body; `marks` dimples on the back rim say which ladder step it is."""
    z_cut = SW_TOP_Z + 0.3
    c = body.intersect(box(-40, 40, -10, 70, Z_FACE - 1, z_cut))
    for k in range(marks):
        c = c.cut(cyl(OUT_X - 0.9, 26.0 + 2.0 * k, 0.45, z_cut - 0.6, z_cut + 1))
    return c


def build_all():
    return {name: fn() for name, (fn, _) in PRINT.items()}


def main(out_dir: str):
    os.makedirs(out_dir, exist_ok=True)
    parts = build_all()
    plate = []
    # A1 mini plate is 180 x 180; place parts around its centre.
    layout = {"body": (60, 90), "cover": (106, 90), "lid": (150, 58), "cradle": (150, 125)}
    for name, wp in parts.items():
        if name == "cover" and LABEL_TEXT:
            # the label inlay is its own part, on filament 2 (black on a red cover)
            s, lab = oriented(wp, PRINT[name][1], make_label())
            obj = [("cover", s, 1), ("label", lab, 2)]
            cq.exporters.export(make_label(), os.path.join(out_dir, "rsvp_case_cover_label.step"))
        else:
            s = oriented(wp, PRINT[name][1])
            obj = s
        write_3mf(os.path.join(out_dir, f"rsvp_case_{name}.3mf"), [(name, obj, (90, 90))])
        cq.exporters.export(wp, os.path.join(out_dir, f"rsvp_case_{name}.step"))
        plate.append((name, obj, layout[name]))
        bb = s.BoundingBox()
        print(f"{name:7s} {bb.xlen:6.1f} x {bb.ylen:6.1f} x {bb.zlen:5.1f} mm  volume {s.Volume()/1000:5.2f} cm3")
    write_3mf(os.path.join(out_dir, "rsvp_case_all_parts.3mf"), plate)
    # Fit-check coupon: the front 5 mm of the body (bezel, glass pocket, buttons).
    coupon = make_coupon(parts["body"])
    write_3mf(os.path.join(out_dir, "rsvp_case_fitcheck.3mf"), [("fitcheck", oriented(coupon, False), (90, 90))])
    # Stem-gap ladder: the same coupon at each STEM_GAP_LADDER value, one plate.
    ladder = []
    for i, g in enumerate(STEM_GAP_LADDER, start=1):
        c = make_coupon(body_with_stem_gap(g), marks=i)
        ladder.append((f"fitcheck_{i}_stem_gap_{g:.2f}", oriented(c, False), (45 * i, 90)))
    write_3mf(os.path.join(out_dir, "rsvp_case_stem_ladder.3mf"), ladder)
    print(f"outside: {2*OUT_X:.1f} x {OUT_Y1-OUT_Y0:.1f} x {Z_BACK-Z_FACE:.1f} mm "
          f"(+{COVER_T:.1f} with the cover on)")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "print"))
