#pragma once
// Touch gesture recogniser. Plain C++ with no Arduino or hardware dependencies,
// so it can be unit-tested on a PC (see test/test_gesture).
#include <stdint.h>

// What the touch driver saw in one poll.
enum TouchKind : uint8_t {
  TOUCH_NONE = 0,  // no finger, or a report that failed validation
  TOUCH_POINT,     // one finger on the display area
  TOUCH_HOME,      // the capacitive key printed on the glass past the end of the display
};

// Decide what one raw report from the touch chip is. `fingers` is the chip's
// finger-count byte. Reports are only trusted when they describe exactly one
// finger on the panel; the home key reports a fixed point just past the long
// edge (85, 360 on this board). Anything else is dropped rather than clamped
// to the nearest edge, where it would land on a real control.
TouchKind touchClassify(uint8_t fingers, int16_t rawX, int16_t rawY);

enum GestureType : uint8_t {
  G_NONE = 0,
  G_DOWN,         // a contact lasted long enough to count; (x, y) is where it settled
  G_DRAG,         // the finger moved past the tap slop; (dx, dy) is movement since the last event
  G_TAP,          // lifted without moving; (x, y) is the same point G_DOWN reported
  G_HOLD,         // held still for the long-press time; only drags can follow, never a tap or swipe
  G_CANCEL,       // the contact ended without being a tap or a swipe
  G_SWIPE_UP,     // lifted after a drag; (x, y) is where it started, (dx, dy) the total travel
  G_SWIPE_DOWN,
  G_SWIPE_LEFT,
  G_SWIPE_RIGHT,
  G_HOME,         // a short deliberate tap on the home key
};

struct Gesture {
  GestureType type;
  int16_t x, y;
  int16_t dx, dy;
};

class GestureRecognizer {
 public:
  // Feed one poll result (screen coordinates for TOUCH_POINT). Writes at most
  // one gesture to `out` and returns true if it did.
  bool feed(uint32_t now, TouchKind kind, int16_t x, int16_t y, Gesture& out);

  // Ignore the contact in progress, and any that starts in the next `ms`.
  // Called after a screen change so one touch cannot act on two screens.
  void suppress(uint32_t now, uint32_t ms);

  bool touching() const { return state_ != IDLE; }

 private:
  enum State : uint8_t { IDLE, PENDING, DOWN, DRAG, HELD, HOME_PENDING, HOME_DOWN, SWALLOW };
  State state_ = IDLE;
  uint32_t t0_ = 0;         // first sample of this contact
  uint32_t seen_ = 0;       // last sample of this contact
  uint32_t lockUntil_ = 0;
  bool locked_ = false;
  bool held_ = false;       // this contact has already reported a hold
  int16_t x0_ = 0, y0_ = 0;  // where the press settled (origin for slop and swipes)
  int16_t lx_ = 0, ly_ = 0;  // last position reported
};
