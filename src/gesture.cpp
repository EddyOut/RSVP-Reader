#include "gesture.h"
#include <stdlib.h>
#include "config.h"

static Gesture make(GestureType t, int16_t x, int16_t y, int16_t dx = 0, int16_t dy = 0) {
  Gesture g;
  g.type = t;
  g.x = x;
  g.y = y;
  g.dx = dx;
  g.dy = dy;
  return g;
}

TouchKind touchClassify(uint8_t fingers, int16_t x, int16_t y) {
  // Some CST816T chips answer all 0xFF once auto-sleep is off, and the chip
  // is single-touch, so any count other than exactly one is not a touch.
  if (fingers == 0xFF || (fingers & 0x0F) != 1) return TOUCH_NONE;
  if (x < 0 || y < 0 || x >= TOUCH_RAW_W) return TOUCH_NONE;
  if (y < TOUCH_RAW_H) return TOUCH_POINT;
  if (y <= TOUCH_RAW_H + 80) return TOUCH_HOME;
  return TOUCH_NONE;
}

void GestureRecognizer::suppress(uint32_t now, uint32_t ms) {
  lockUntil_ = now + ms;
  locked_ = true;
  if (state_ != IDLE) state_ = SWALLOW;
}

bool GestureRecognizer::feed(uint32_t now, TouchKind kind, int16_t x, int16_t y, Gesture& out) {
  if (locked_ && (int32_t)(now - lockUntil_) >= 0) locked_ = false;

  if (kind == TOUCH_NONE) {
    if (state_ == IDLE) return false;
    if (now - seen_ <= TOUCH_RELEASE_MS) return false;  // ride out a missed report
    State was = state_;
    state_ = IDLE;
    switch (was) {
      case DOWN:
        out = make(G_TAP, x0_, y0_);
        return true;
      case DRAG: {
        int dx = lx_ - x0_, dy = ly_ - y0_;
        GestureType t = G_CANCEL;
        if (held_) {}  // the hold was this contact's action; the drag after it only scrolls
        else if (abs(dy) >= SWIPE_V_PX && abs(dy) > abs(dx)) t = dy < 0 ? G_SWIPE_UP : G_SWIPE_DOWN;
        else if (abs(dx) >= SWIPE_H_PX && abs(dx) >= abs(dy)) t = dx < 0 ? G_SWIPE_LEFT : G_SWIPE_RIGHT;
        out = make(t, x0_, y0_, (int16_t)dx, (int16_t)dy);
        return true;
      }
      case HOME_DOWN:
        if (seen_ - t0_ > HOME_MAX_MS) return false;  // a thumb resting on the key
        out = make(G_HOME, 0, 0);
        return true;
      default:  // PENDING and HOME_PENDING were too short to count; HELD and SWALLOW already ended
        return false;
    }
  }

  seen_ = now;
  switch (state_) {
    case IDLE:
      t0_ = now;
      held_ = false;
      if (locked_) state_ = SWALLOW;
      else if (kind == TOUCH_HOME) state_ = HOME_PENDING;
      else { state_ = PENDING; lx_ = x; ly_ = y; }
      return false;

    case PENDING:
      if (kind != TOUCH_POINT) { state_ = SWALLOW; return false; }
      lx_ = x;
      ly_ = y;
      if (now - t0_ < TAP_MIN_MS) return false;
      // The first samples of a landing finger wander, so the press point is
      // taken here, once the contact has lasted long enough to be real.
      state_ = DOWN;
      x0_ = x;
      y0_ = y;
      out = make(G_DOWN, x, y);
      return true;

    case DOWN:
      if (kind != TOUCH_POINT) {  // slid off onto the home key
        state_ = SWALLOW;
        out = make(G_CANCEL, x0_, y0_);
        return true;
      }
      if (abs(x - x0_) > TAP_SLOP_PX || abs(y - y0_) > TAP_SLOP_PX) {
        state_ = DRAG;
        out = make(G_DRAG, x, y, (int16_t)(x - x0_), (int16_t)(y - y0_));
        lx_ = x;
        ly_ = y;
        return true;
      }
      if (now - t0_ >= LONG_PRESS_MS) {
        state_ = HELD;
        held_ = true;
        out = make(G_HOLD, x0_, y0_);
        return true;
      }
      return false;

    case HELD:  // a finger that rested and then moves can still scroll
      if (kind != TOUCH_POINT) { state_ = SWALLOW; return false; }
      if (abs(x - x0_) > TAP_SLOP_PX || abs(y - y0_) > TAP_SLOP_PX) {
        state_ = DRAG;
        out = make(G_DRAG, x, y, (int16_t)(x - x0_), (int16_t)(y - y0_));
        lx_ = x;
        ly_ = y;
        return true;
      }
      return false;

    case DRAG:
      if (kind != TOUCH_POINT) return false;  // keep the last position; the lift decides
      if (x == lx_ && y == ly_) return false;
      out = make(G_DRAG, x, y, (int16_t)(x - lx_), (int16_t)(y - ly_));
      lx_ = x;
      ly_ = y;
      return true;

    case HOME_PENDING:
      if (kind != TOUCH_HOME) { state_ = SWALLOW; return false; }
      if (now - t0_ >= TAP_MIN_MS) state_ = HOME_DOWN;
      return false;

    case HOME_DOWN:
      if (kind != TOUCH_HOME) state_ = SWALLOW;
      return false;

    case SWALLOW:
      return false;
  }
  return false;
}
