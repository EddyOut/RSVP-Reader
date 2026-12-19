#pragma once
typedef int gpio_num_t;
#define RTC_DATA_ATTR  // RTC slow memory survives deep sleep; the simulator's statics do too
typedef enum { ESP_SLEEP_WAKEUP_UNDEFINED = 0, ESP_SLEEP_WAKEUP_EXT0 = 2, ESP_SLEEP_WAKEUP_TIMER = 4 } esp_sleep_wakeup_cause_t;
void esp_sleep_enable_ext0_wakeup(gpio_num_t pin, int level);
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause();
[[noreturn]] void esp_deep_sleep_start();
