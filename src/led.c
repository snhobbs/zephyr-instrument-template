#include "led.h"
#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/util.h>

#define LOG_LEVEL 4
#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(led);

#if CONFIG_APP_BLINKY_STRIP

#include <string.h>
#include <zephyr/drivers/led_strip.h>

#define STRIP_NODE DT_ALIAS(led_strip)

#if DT_NODE_HAS_PROP(STRIP_NODE, chain_length)
#define STRIP_NUM_PIXELS DT_PROP(STRIP_NODE, chain_length)
#else
#error "led_strip alias missing chain_length — check board overlay"
#endif

static const struct device *const strip = DEVICE_DT_GET(STRIP_NODE);
static struct led_rgb pixels[STRIP_NUM_PIXELS];

static const struct led_rgb colors[] = {
    {.r = CONFIG_SAMPLE_LED_BRIGHTNESS, .g = 0,                            .b = 0},
    {.r = 0,                            .g = CONFIG_SAMPLE_LED_BRIGHTNESS, .b = 0},
    {.r = 0,                            .g = 0,                            .b = CONFIG_SAMPLE_LED_BRIGHTNESS},
};
static const struct led_rgb off = {0};
static size_t color;
static bool lit;

void setup_leds(void) {
  if (device_is_ready(strip)) {
    LOG_INF("Found LED strip device %s", strip->name);
  } else {
    LOG_ERR("LED strip device %s is not ready", strip->name);
  }
}

void led_work_handler(struct k_work *work) {
  ARG_UNUSED(work);
  const struct led_rgb *px = lit ? &colors[color] : &off;
  for (size_t i = 0; i < STRIP_NUM_PIXELS; i++) {
    pixels[i] = *px;
  }
  const int rc = led_strip_update_rgb(strip, pixels, STRIP_NUM_PIXELS);
  if (rc) {
    LOG_ERR("couldn't update strip: %d", rc);
  }
  if (!lit) {
    color = (color + 1) % ARRAY_SIZE(colors);
  }
  lit = !lit;
}

#elif CONFIG_APP_BLINKY_GPIO

#include <zephyr/drivers/gpio.h>

static const struct gpio_dt_spec led =
    GPIO_DT_SPEC_GET(DT_CHOSEN(blinky_led), gpios);

void setup_leds(void) {
  if (!gpio_is_ready_dt(&led)) {
    LOG_ERR("LED GPIO not ready");
    return;
  }
  gpio_pin_configure_dt(&led, GPIO_OUTPUT_INACTIVE);
  LOG_INF("LED GPIO ready");
}

void led_work_handler(struct k_work *work) {
  ARG_UNUSED(work);
  gpio_pin_toggle_dt(&led);
}

#endif
