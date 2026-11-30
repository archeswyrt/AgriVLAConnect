#include "led_blinky.h"

#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace
{
constexpr uint8_t LED_GPIO = 48;
}

void led_blinky(void *)
{
  pinMode(LED_GPIO, OUTPUT);

  while (true)
  {
    digitalWrite(LED_GPIO, HIGH);
    vTaskDelay(pdMS_TO_TICKS(1000));
    digitalWrite(LED_GPIO, LOW);
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}
