#include "task_mqtt.h"
#include "global.h"

#include <Arduino_MQTT_Client.h>
#include <ThingsBoard.h>
#include <WiFi.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace
{
constexpr char TOKEN[] = "2u50wiz7tffulvvcbq9o";
constexpr char THINGSBOARD_SERVER[] = "app.coreiot.io";
constexpr uint16_t THINGSBOARD_PORT = 1883U;
constexpr uint32_t MAX_MESSAGE_SIZE = 1024U;
constexpr uint32_t TELEMETRY_SEND_INTERVAL = 10000U;

WiFiClient wifiClient;
Arduino_MQTT_Client mqttClient(wifiClient);
ThingsBoard tb(mqttClient, MAX_MESSAGE_SIZE);

void sendZoneTelemetry(const ZoneState &zones)
{
  tb.sendTelemetryData("zone1_level", zones.level[0]);
  tb.sendTelemetryData("zone2_level", zones.level[1]);
  tb.sendTelemetryData("zone3_level", zones.level[2]);
  tb.sendTelemetryData("zone1_active", zones.level[0] > 0);
  tb.sendTelemetryData("zone2_active", zones.level[1] > 0);
  tb.sendTelemetryData("zone3_active", zones.level[2] > 0);
  Serial.print("[Core IoT] Zone telemetry sent\r\n");
}

void sendNetworkAttributes()
{
  tb.sendAttributeData("rssi", WiFi.RSSI());
  tb.sendAttributeData("channel", WiFi.channel());
  tb.sendAttributeData("bssid", WiFi.BSSIDstr().c_str());
  tb.sendAttributeData("localIp", WiFi.localIP().toString().c_str());
  tb.sendAttributeData("ssid", WiFi.SSID().c_str());
}
}

void mqtt_task(void *pvParameters)
{
  const auto zoneQueue = static_cast<QueueHandle_t>(pvParameters);
  uint32_t previousDataSend = millis();
  uint32_t lastSentRevision = 0;
  bool zoneTelemetryPending = true;

  while (true)
  {
    if (WiFi.status() != WL_CONNECTED)
    {
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }

    if (!tb.connected())
    {
      Serial.printf("Connecting to Core IoT: %s\r\n", THINGSBOARD_SERVER);
      if (!tb.connect(THINGSBOARD_SERVER, TOKEN, THINGSBOARD_PORT))
      {
        Serial.print("Failed to connect to Core IoT\r\n");
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }

      zoneTelemetryPending = true;
      tb.sendAttributeData("macAddress", WiFi.macAddress().c_str());
      Serial.print("Connected to Core IoT\r\n");
    }

    if (millis() - previousDataSend >= TELEMETRY_SEND_INTERVAL)
    {
      previousDataSend = millis();
      zoneTelemetryPending = true;
      sendNetworkAttributes();
    }

    ZoneState zones;
    xQueuePeek(zoneQueue, &zones, 0);
    if (tb.connected() && (zoneTelemetryPending || zones.revision != lastSentRevision))
    {
      sendZoneTelemetry(zones);
      lastSentRevision = zones.revision;
      zoneTelemetryPending = false;
    }

    tb.loop();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
