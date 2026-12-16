// Unit tests for the touch logic that needs no hardware: report validation
// and the gesture recogniser. Run on a PC with:  pio test -e native
#include <unity.h>
#include <vector>
#include "../../src/config.h"
#include "../../src/gesture.cpp"

static GestureRecognizer* g;
static uint32_t now;
static std::vector<Gesture> seen;

void setUp() {
  g = new GestureRecognizer();
  now = 1000;
  seen.clear();
}
void tearDown() { delete g; }

// Feed the same sample every poll for `ms`.
static void hold(TouchKind k, int x, int y, int ms) {
  for (int t = 0; t < ms; t += TOUCH_POLL_MS) {
    Gesture out;
    if (g->feed(now, k, (int16_t)x, (int16_t)y, out)) seen.push_back(out);
    now += TOUCH_POLL_MS;
  }
}
static void lift() { hold(TOUCH_NONE, 0, 0, TOUCH_RELEASE_MS + 3 * TOUCH_POLL_MS); }
static void dragTo(int x0, int y0, int x1, int y1, int steps = 20) {
  for (int i = 0; i <= steps; i++) hold(TOUCH_POINT, x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps, TOUCH_POLL_MS);
}
static int count(GestureType t) {
  int n = 0;
  for (auto& s : seen) if (s.type == t) n++;
  return n;
}
static GestureType last() { return seen.empty() ? G_NONE : seen.back().type; }

// --- report validation -------------------------------------------------------
void test_valid_point() { TEST_ASSERT_EQUAL(TOUCH_POINT, touchClassify(1, 60, 150)); }
void test_no_finger() { TEST_ASSERT_EQUAL(TOUCH_NONE, touchClassify(0, 60, 150)); }
void test_all_ff_frame_is_not_a_touch() { TEST_ASSERT_EQUAL(TOUCH_NONE, touchClassify(0xFF, 0x0FFF, 0x0FFF)); }
void test_two_fingers_rejected() { TEST_ASSERT_EQUAL(TOUCH_NONE, touchClassify(2, 60, 150)); }
void test_home_key() { TEST_ASSERT_EQUAL(TOUCH_HOME, touchClassify(1, 85, 360)); }
void test_out_of_range_is_dropped_not_clamped() {
  TEST_ASSERT_EQUAL(TOUCH_NONE, touchClassify(1, 200, 100));   // x past the short edge
  TEST_ASSERT_EQUAL(TOUCH_NONE, touchClassify(1, 85, 2000));   // far past the long edge
  TEST_ASSERT_EQUAL(TOUCH_NONE, touchClassify(1, 4095, 4095));
}
void test_panel_edges() {
  TEST_ASSERT_EQUAL(TOUCH_POINT, touchClassify(1, 0, 0));
  TEST_ASSERT_EQUAL(TOUCH_POINT, touchClassify(1, TOUCH_RAW_W - 1, TOUCH_RAW_H - 1));
  TEST_ASSERT_EQUAL(TOUCH_NONE, touchClassify(1, TOUCH_RAW_W, 10));
}

// --- gestures ----------------------------------------------------------------
void test_tap() {
  hold(TOUCH_POINT, 150, 60, 100);
  TEST_ASSERT_EQUAL(1, count(G_DOWN));
  lift();
  TEST_ASSERT_EQUAL(G_TAP, last());
  TEST_ASSERT_EQUAL(1, count(G_TAP));
  TEST_ASSERT_EQUAL(150, seen.back().x);
  TEST_ASSERT_EQUAL(60, seen.back().y);
}
void test_graze_is_ignored() {  // one 12 ms sample: 1.0.0 treated this as a tap
  hold(TOUCH_POINT, 150, 60, TOUCH_POLL_MS);
  lift();
  TEST_ASSERT_EQUAL(0, (int)seen.size());
}
void test_no_tap_until_lifted() {
  hold(TOUCH_POINT, 150, 60, 300);
  TEST_ASSERT_EQUAL(0, count(G_TAP));
}
void test_short_drag_is_not_a_tap() {  // 25 px: under the swipe threshold, over the slop
  hold(TOUCH_POINT, 150, 60, 60);
  dragTo(150, 60, 150, 85);
  lift();
  TEST_ASSERT_EQUAL(0, count(G_TAP));
  TEST_ASSERT_TRUE(count(G_DRAG) > 0);
  TEST_ASSERT_EQUAL(G_CANCEL, last());
}
void test_wobble_inside_slop_is_still_a_tap() {
  hold(TOUCH_POINT, 150, 60, 40);
  hold(TOUCH_POINT, 150 + TAP_SLOP_PX, 60 - TAP_SLOP_PX, 40);
  lift();
  TEST_ASSERT_EQUAL(G_TAP, last());
  TEST_ASSERT_EQUAL(0, count(G_DRAG));
}
void test_drag_deltas_add_up() {
  hold(TOUCH_POINT, 100, 150, 60);
  dragTo(100, 150, 100, 60);
  int dy = 0;
  for (auto& s : seen) if (s.type == G_DRAG) dy += s.dy;
  TEST_ASSERT_EQUAL(-90, dy);
}
void test_swipes() {
  hold(TOUCH_POINT, 100, 150, 40); dragTo(100, 150, 100, 60); lift();
  TEST_ASSERT_EQUAL(G_SWIPE_UP, last());
  hold(TOUCH_POINT, 100, 40, 40); dragTo(100, 40, 100, 140); lift();
  TEST_ASSERT_EQUAL(G_SWIPE_DOWN, last());
  hold(TOUCH_POINT, 60, 90, 40); dragTo(60, 90, 200, 95); lift();
  TEST_ASSERT_EQUAL(G_SWIPE_RIGHT, last());
  hold(TOUCH_POINT, 200, 90, 40); dragTo(200, 90, 60, 95); lift();
  TEST_ASSERT_EQUAL(G_SWIPE_LEFT, last());
}
void test_hold() {
  hold(TOUCH_POINT, 150, 60, LONG_PRESS_MS + 100);
  TEST_ASSERT_EQUAL(G_HOLD, last());
  TEST_ASSERT_EQUAL(1, count(G_HOLD));
  lift();
  TEST_ASSERT_EQUAL(0, count(G_TAP));  // a hold does not also tap
}
void test_rest_then_drag_scrolls_without_swiping() {  // a finger that paused on a list before scrolling
  hold(TOUCH_POINT, 100, 140, LONG_PRESS_MS + 100);
  TEST_ASSERT_EQUAL(G_HOLD, last());
  dragTo(100, 140, 100, 60);
  TEST_ASSERT_TRUE(count(G_DRAG) > 0);
  lift();
  TEST_ASSERT_EQUAL(G_CANCEL, last());  // the hold was the action: no swipe, no tap
  TEST_ASSERT_EQUAL(0, count(G_SWIPE_UP));
  TEST_ASSERT_EQUAL(0, count(G_TAP));
}
void test_missed_report_does_not_split_a_touch() {
  hold(TOUCH_POINT, 150, 60, 60);
  hold(TOUCH_NONE, 0, 0, 2 * TOUCH_POLL_MS);  // shorter than the release time
  hold(TOUCH_POINT, 150, 60, 60);
  lift();
  TEST_ASSERT_EQUAL(1, count(G_DOWN));
  TEST_ASSERT_EQUAL(1, count(G_TAP));
}
void test_home_tap() {
  hold(TOUCH_HOME, 0, 0, 120);
  TEST_ASSERT_EQUAL(0, (int)seen.size());  // fires on lift
  lift();
  TEST_ASSERT_EQUAL(G_HOME, last());
}
void test_home_brush_and_resting_thumb_ignored() {
  hold(TOUCH_HOME, 0, 0, TOUCH_POLL_MS);
  lift();
  hold(TOUCH_HOME, 0, 0, HOME_MAX_MS + 300);
  lift();
  TEST_ASSERT_EQUAL(0, (int)seen.size());
}
void test_sliding_onto_home_key_cancels_press() {
  hold(TOUCH_POINT, 310, 85, 80);
  hold(TOUCH_HOME, 0, 0, 80);
  lift();
  TEST_ASSERT_EQUAL(G_CANCEL, last());
  TEST_ASSERT_EQUAL(0, count(G_TAP));
  TEST_ASSERT_EQUAL(0, count(G_HOME));
}
void test_suppress_swallows_current_and_next_touch() {
  hold(TOUCH_POINT, 150, 60, 60);
  g->suppress(now, INPUT_LOCK_MS);
  hold(TOUCH_POINT, 150, 60, 60);
  lift();                                 // the touch that was down: nothing
  hold(TOUCH_POINT, 150, 60, 80);         // a new one inside the lock window: nothing
  lift();
  TEST_ASSERT_EQUAL(1, (int)seen.size()); // only the G_DOWN from before the lock
  now += INPUT_LOCK_MS;
  hold(TOUCH_POINT, 150, 60, 80);
  lift();
  TEST_ASSERT_EQUAL(G_TAP, last());       // works again afterwards
}
void test_clock_wraparound() {
  now = 0xFFFFFFFFu - 40;
  hold(TOUCH_POINT, 150, 60, 100);
  lift();
  TEST_ASSERT_EQUAL(G_TAP, last());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_valid_point);
  RUN_TEST(test_no_finger);
  RUN_TEST(test_all_ff_frame_is_not_a_touch);
  RUN_TEST(test_two_fingers_rejected);
  RUN_TEST(test_home_key);
  RUN_TEST(test_out_of_range_is_dropped_not_clamped);
  RUN_TEST(test_panel_edges);
  RUN_TEST(test_tap);
  RUN_TEST(test_graze_is_ignored);
  RUN_TEST(test_no_tap_until_lifted);
  RUN_TEST(test_short_drag_is_not_a_tap);
  RUN_TEST(test_wobble_inside_slop_is_still_a_tap);
  RUN_TEST(test_drag_deltas_add_up);
  RUN_TEST(test_swipes);
  RUN_TEST(test_hold);
  RUN_TEST(test_rest_then_drag_scrolls_without_swiping);
  RUN_TEST(test_missed_report_does_not_split_a_touch);
  RUN_TEST(test_home_tap);
  RUN_TEST(test_home_brush_and_resting_thumb_ignored);
  RUN_TEST(test_sliding_onto_home_key_cancels_press);
  RUN_TEST(test_suppress_swallows_current_and_next_touch);
  RUN_TEST(test_clock_wraparound);
  return UNITY_END();
}
