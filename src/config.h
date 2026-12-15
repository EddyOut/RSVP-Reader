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
// LilyGO's factory example swaps X/Y for landscape. If touches land in the
// wrong place on your board, use Settings > Touch test and adjust these.
#define TOUCH_SWAP_XY  1
#define TOUCH_INVERT_X 0
#define TOUCH_INVERT_Y 0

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

// ---------------------------------------------------------------------------
// Storage / Wi-Fi
// ---------------------------------------------------------------------------
#define MAX_BOOK_BYTES (3UL * 1024UL * 1024UL)  // clean text per book (loaded into PSRAM)
#define AP_SSID "RSVP-Reader"
#define MDNS_NAME "rsvp-reader"
#define WIFI_CONNECT_MS 12000
#define FW_VERSION "1.0.0"
