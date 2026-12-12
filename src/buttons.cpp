#include "buttons.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "dns_server.h"
#include "net.h"
#include "oled.h"

static const char* TAG = "botao";
static constexpr uint32_t DEBOUNCE_MS = 30, DOUBLE_MS = 400, SYSTEM_MS = 3000, COUNT_FROM_MS = 5000, RESET_MS = 10000;

static inline uint32_t ms() { return (uint32_t)(esp_timer_get_time() / 1000); }

static void single_click() {
    if (!oled_is_on()) { oled_wake(0); return; }   // apagado: só acende
    oled_next_screen();
}

static void double_click() {
    if (dns_pause_remaining()) { dns_pause(0); oled_toast("Bloqueio reativado"); ESP_LOGI(TAG, "bloqueio reativado"); }
    else { dns_pause(5 * 60); oled_toast("Pausado 5 min"); ESP_LOGI(TAG, "bloqueio pausado 5 min"); }
}

static void button_task(void*) {
    bool stable = false, last_raw = false;
    uint32_t raw_since = ms(), pressed_at = 0, last_release = 0;
    bool system_shown = false, pending_click = false;
    while (true) {
        uint32_t now = ms();
        bool raw = gpio_get_level(GPIO_NUM_0) == 0;      // pressionado = nível baixo
        if (raw != last_raw) { last_raw = raw; raw_since = now; }
        if (raw != stable && now - raw_since >= DEBOUNCE_MS) {
            stable = raw;
            if (stable) {                                 // apertou
                pressed_at = now;
                system_shown = false;
            } else {                                      // soltou
                uint32_t held = now - pressed_at;
                if (held >= COUNT_FROM_MS) { oled_countdown(-1); oled_toast("Cancelado"); }
                else if (held < SYSTEM_MS) {
                    if (pending_click && now - last_release <= DOUBLE_MS) { pending_click = false; double_click(); }
                    else { pending_click = true; last_release = now; }
                }
            }
        }
        if (stable) {
            uint32_t held = now - pressed_at;
            if (held >= SYSTEM_MS && !system_shown) { system_shown = true; pending_click = false; oled_show_system(); }
            if (held >= COUNT_FROM_MS) {
                int left = (int)((RESET_MS - held + 999) / 1000);
                if (held >= RESET_MS) { oled_countdown(0); ESP_LOGW(TAG, "apagando Wi-Fi"); vTaskDelay(pdMS_TO_TICKS(300)); net_enter_setup(); }
                else oled_countdown(left);
            }
        }
        if (pending_click && !stable && now - last_release > DOUBLE_MS) { pending_click = false; single_click(); }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

void buttons_start() {
    gpio_config_t c = {};
    c.pin_bit_mask = 1ULL << GPIO_NUM_0;
    c.mode = GPIO_MODE_INPUT;
    c.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&c);
    xTaskCreatePinnedToCore(button_task, "botao", 2560, nullptr, 4, nullptr, 0);
}
