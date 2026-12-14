#include "app_sw.h"
#include "driver/gpio.h"
#include "esp_log.h"

#define TAG "switch_hw"

static bool led_state = false;

static void init_output_pin(int pin)
{
    gpio_reset_pin(pin);
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, 0);
}

void init_hw(void)
{
    init_output_pin(SWITCH_LED_PIN);
    init_output_pin(STATUS_LED_PIN);

    led_state = false;

    ESP_LOGI(TAG, "Relay and status LED initialized");
}

void switch_set(bool on)
{
    led_state = on;
    gpio_set_level(SWITCH_LED_PIN, on ? 1 : 0);
    gpio_set_level(STATUS_LED_PIN, on ? 1 : 0);

    ESP_LOGI(TAG, "Relay and status LED are %s", on ? "ON" : "OFF");
}

bool switch_get(void)
{
    return led_state;
}