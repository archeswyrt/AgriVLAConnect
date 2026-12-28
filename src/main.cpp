#include <Arduino.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "global.h"
#include "led_blinky.h"
#include "task_lcd.h"
#include "task_mqtt.h"
#include "task_wifi.h"

void setup()
{
  Serial.begin(115200);

  static TaskQueues queues;
  queues.zoneState = xQueueCreate(1, sizeof(ZoneState));
  if (queues.zoneState == nullptr)
  {
    Serial.println("Failed to create zone queue");
    return;
  }
  queues.actions = xQueueCreate(4, sizeof(ActionVector));
  if (queues.actions == nullptr)
  {
    vQueueDelete(queues.zoneState);
    Serial.println("Failed to create action queue");
    return;
  }

  const ZoneState initialZones;
  xQueueOverwrite(queues.zoneState, &initialZones);

  const auto ledStarted = xTaskCreate(led_blinky, "LED Blink", 2048, nullptr, 2, nullptr);
  const auto wifiStarted = xTaskCreate(wifi_task, "WiFi", 4096, nullptr, 2, nullptr);
  const auto lcdStarted = xTaskCreate(lcd_task, "LCD", 4096, &queues, 2, nullptr);
  const auto mqttStarted = lcdStarted == pdPASS
      ? xTaskCreate(mqtt_task, "MQTT", 8192, &queues, 2, nullptr)
      : pdFAIL;
  if (ledStarted != pdPASS || wifiStarted != pdPASS || mqttStarted != pdPASS || lcdStarted != pdPASS)
  {
    Serial.print("Failed to start one or more tasks\r\n");
  }
}

void loop()
{
}
