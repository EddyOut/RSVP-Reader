#pragma once
// ---------------------------------------------------------------------------
// LilyGO T-Display-S3 pin map. Verified against LilyGO's official repo
// github.com/Xinyuan-LilyGO/T-Display-S3  examples/factory/pin_config.h
// ---------------------------------------------------------------------------
#define PIN_POWER_ON   15   // must be HIGH or the LCD stays dark on battery
#define PIN_LCD_BL     38
#define PIN_LCD_D0     39
#define PIN_LCD_D1     40
#define PIN_LCD_D2     41
#define PIN_LCD_D3     42
#define PIN_LCD_D4     45
#define PIN_LCD_D5     46
#define PIN_LCD_D6     47
#define PIN_LCD_D7     48
#define PIN_LCD_RES    5
#define PIN_LCD_CS     6
#define PIN_LCD_DC     7
#define PIN_LCD_WR     8
#define PIN_LCD_RD     9
#define PIN_BUTTON_1   0    // BOOT button
#define PIN_BUTTON_2   14   // KEY button (also the deep-sleep wake button)
#define PIN_BAT_VOLT   4    // battery through a 1/2 divider
#define PIN_IIC_SCL    17
#define PIN_IIC_SDA    18
#define PIN_TOUCH_INT  16
#define PIN_TOUCH_RES  21

// ---------------------------------------------------------------------------
// Screen
// ---------------------------------------------------------------------------
#define SCREEN_W 320
#define SCREEN_H 170
#define ROTATION_DEFAULT 3   // same landscape rotation LilyGO's examples use
#define ROTATION_FLIPPED 1   // "Flip screen" setting

// Touch mapping (raw CST816 coordinates are portrait 170x320).
// LilyGO's factory firmware swaps X/Y for this landscape rotation and stops
// there, which leaves left and right mirrored on the real board, so X is
// inverted as well. If touches land in the wrong place on your board, build
// with TOUCH_TRACE 1, watch the serial log and adjust these.
#define TOUCH_RAW_W    170
#define TOUCH_RAW_H    320
#define TOUCH_SWAP_XY  1
#define TOUCH_INVERT_X 1
#define TOUCH_INVERT_Y 0
#define TOUCH_TRACE    0      // 1 = print every raw touch sample and gesture to Serial

// Touch gestures. The panel is about 7.5 px per mm, so 12 px is 1.6 mm.
#define TOUCH_POLL_MS     12
#define TOUCH_RELEASE_MS  60   // no report for this long = finger lifted
#define TAP_MIN_MS        30   // shorter contacts are grazes and are dropped
#define TAP_SLOP_PX       12   // a press that moves further than this is a drag, never a tap
#define SWIPE_V_PX        30   // travel needed for a vertical swipe
#define SWIPE_H_PX        40   // travel needed for a horizontal swipe
#define HOME_MAX_MS       600  // a longer contact on the home key is a resting thumb
#define INPUT_LOCK_MS     250  // touch is ignored for this long after a screen change
// While a book is playing, touch does nothing except swipe up/down for speed.
// Set to 0 to make the screen completely inert during playback.
#define TOUCH_SPEED_WHILE_PLAYING 1

// ---------------------------------------------------------------------------
// Reader behaviour
// ---------------------------------------------------------------------------
#define WPM_MIN   100
#define WPM_MAX   1000
#define WPM_STEP  25
#define WPM_DEFAULT 300
#define RAMP_WORDS 6          // words to ramp up to full speed after a pause
#define ORP_X 112             // fixed x of the red focus letter (~35% of width)
#define LONG_PRESS_MS 650
#define MAX_BOOKMARKS 50
#define SAVE_EVERY_MS 30000   // save reading position this often while reading
#define PAGE_INFO_MS 4000     // Page mode: how long a tap shows the chapter and page number
#define UNDO_MIN_WORDS 50     // jumps further than this remember where you were

// ---------------------------------------------------------------------------
// Power
// ---------------------------------------------------------------------------
// CPU clock in MHz. The reading screen needs far less than the chip's full
// speed, so it runs slowed down to save battery; menus, loading a book and
// Wi-Fi run at full speed. Use 80, 160 or 240 only: below 80 the clocks that
// the display and Wi-Fi depend on stop. About shows the speed in use and how
// long one word takes to draw, so a change here can be checked on the device.
#define CPU_MHZ_READING 80
#define CPU_MHZ_FAST    240
#define SLEEP_IDX_DEFAULT 2   // index into the auto-sleep table: 5 minutes
#define BAT_CUTOFF_MV  3200   // sleep below this to protect the cell...
#define BAT_READ_MS    3000   // how often the battery is read; also how soon a USB cable is noticed
#define BAT_CUTOFF_READS 10   // ...after this many consecutive readings (30 s)
#define BAT_USB_MV     4400   // readings above this are the USB rail, not a cell: on USB power
#define BAT_USB_HYST_MV 100   // ...and it has to fall this far below to count as unplugged
#define BAT_PRESENT_MV 2500   // readings below this mean "no battery", not "empty"
#define KEY_RELEASE_WAIT_MS 3000  // sleep: KEY still down after this long counts as stuck (see enterSleep)

// ---------------------------------------------------------------------------
// Storage / Wi-Fi
// ---------------------------------------------------------------------------
#define MAX_BOOK_BYTES (3UL * 1024UL * 1024UL)  // clean text per book (loaded into PSRAM)
#define MAX_META_BYTES (256UL * 1024UL)         // title, author and chapter list
#define AP_SSID "RSVP-Reader"
// Hotspot password. Left empty, each reader makes its own the first time
// Wi-Fi upload starts: eight easy-to-type lowercase letters (see appass.h).
// To choose the password yourself, put 8 to 63 characters here.
#define AP_PASSWORD ""
#define MDNS_NAME "rsvp-reader"
#define WIFI_CONNECT_MS 12000
#define WIFI_IDLE_MS (10UL * 60UL * 1000UL)     // Wi-Fi upload closes itself after this long with no requests

// Release version. Bump this by hand for a release (see README, "Versions").
// The build number and commit shown in About come from git at build time.
#define FW_VERSION "1.2.3"
