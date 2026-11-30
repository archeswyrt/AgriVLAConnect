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

  // The LCD task writes the latest state and the MQTT task reads a copy.
  const QueueHandle_t zoneQueue = xQueueCreate(1, sizeof(ZoneState));
  if (zoneQueue == nullptr)
  {
    Serial.println("Failed to create zone queue");
    return;
  }
  const ZoneState initialZones;
  xQueueOverwrite(zoneQueue, &initialZones);

  const auto ledStarted = xTaskCreate(led_blinky, "LED Blink", 2048, nullptr, 2, nullptr);
  const auto wifiStarted = xTaskCreate(wifi_task, "WiFi", 4096, nullptr, 2, nullptr);
  const auto mqttStarted = xTaskCreate(mqtt_task, "MQTT", 8192, zoneQueue, 2, nullptr);
  const auto lcdStarted = xTaskCreate(lcd_task, "LCD", 4096, zoneQueue, 2, nullptr);
  if (ledStarted != pdPASS || wifiStarted != pdPASS || mqttStarted != pdPASS || lcdStarted != pdPASS)
  {
    Serial.print("Failed to start one or more tasks\r\n");
  }
}

void loop()
{
}
