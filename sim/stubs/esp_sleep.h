#pragma once
typedef int gpio_num_t;
void esp_sleep_enable_ext0_wakeup(gpio_num_t pin, int level);
[[noreturn]] void esp_deep_sleep_start();
