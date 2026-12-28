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
constexpr char TOKEN[] = "8KwMkLI7CC9Re7k8vdA7";
constexpr char THINGSBOARD_SERVER[] = "app.coreiot.io";
constexpr uint16_t THINGSBOARD_PORT = 1883U;
constexpr uint32_t MAX_MESSAGE_SIZE = 1024U;
constexpr uint32_t TELEMETRY_SEND_INTERVAL = 10000U;
constexpr char ACTION_VECTOR_KEY[] = "action_vector";

WiFiClient wifiClient;
Arduino_MQTT_Client mqttClient(wifiClient);
ThingsBoard tb(mqttClient, MAX_MESSAGE_SIZE);

bool parseActionVector(JsonVariantConst vector, ActionVector &action)
{
  const auto values = vector.as<JsonArrayConst>();
  if (values.size() != 3)
  {
    return false;
  }

  for (int i = 0; i < 3; i++)
  {
    const auto value = values[i];
    if (!value.is<int>())
    {
      return false;
    }
    const int level = value.as<int>();
    if (level < 0 || level > 3)
    {
      return false;
    }
    action.level[i] = level;
  }
  return true;
}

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
  const auto &queues = *static_cast<const TaskQueues *>(pvParameters);
  StaticJsonDocument<JSON_OBJECT_SIZE(1)> rpcResponse;
  const RPC_Callback actionCallback("setActionVector", [actionQueue = queues.actions, &rpcResponse](RPC_Data &params) {
    ActionVector action;
    const char *status = "invalid_vector";
    if (parseActionVector(params[ACTION_VECTOR_KEY], action))
    {
      status = xQueueSend(actionQueue, &action, 0) == pdPASS ? "queued" : "busy";
    }
    rpcResponse["status"] = status;
    return RPC_Response(rpcResponse.as<JsonVariant>());
  });

  ActionVector pendingSharedAction{};
  bool sharedActionPending = false;
  bool sharedUpdateReceived = false;
  const auto acceptSharedAction = [&](const JsonObjectConst &attributes) {
    if (!attributes.containsKey(ACTION_VECTOR_KEY))
    {
      return false;
    }

    ActionVector action;
    if (!parseActionVector(attributes[ACTION_VECTOR_KEY], action))
    {
      Serial.print("[Core IoT] Invalid shared action_vector\r\n");
      return false;
    }
    pendingSharedAction = action;
    sharedActionPending = true;
    return true;
  };
  const Shared_Attribute_Callback sharedUpdate([&](const JsonObjectConst &attributes) {
    if (acceptSharedAction(attributes))
    {
      sharedUpdateReceived = true;
    }
  }, 1U, ACTION_VECTOR_KEY);
  const Attribute_Request_Callback sharedSnapshot([&](const JsonObjectConst &attributes) {
    // A live update can arrive before the reconnect request is answered.
    if (!sharedUpdateReceived)
    {
      acceptSharedAction(attributes);
    }
  }, 1U, ACTION_VECTOR_KEY);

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
      tb.Cleanup_Subscriptions();
      sharedUpdateReceived = false;
      Serial.printf("Connecting to Core IoT: %s\r\n", THINGSBOARD_SERVER);
      if (!tb.connect(THINGSBOARD_SERVER, TOKEN, THINGSBOARD_PORT))
      {
        Serial.print("Failed to connect to Core IoT\r\n");
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }
      if (!tb.RPC_Subscribe(actionCallback))
      {
        Serial.print("Failed to subscribe to setActionVector\r\n");
        tb.disconnect();
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }
      if (!tb.Shared_Attributes_Subscribe(sharedUpdate))
      {
        Serial.print("Failed to subscribe to shared action_vector\r\n");
        tb.disconnect();
        vTaskDelay(pdMS_TO_TICKS(100));
        continue;
      }
      if (!tb.Shared_Attributes_Request(sharedSnapshot))
      {
        Serial.print("[Core IoT] Failed to request shared action_vector\r\n");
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
    xQueuePeek(queues.zoneState, &zones, 0);
    if (tb.connected() && (zoneTelemetryPending || zones.revision != lastSentRevision))
    {
      sendZoneTelemetry(zones);
      lastSentRevision = zones.revision;
      zoneTelemetryPending = false;
    }

    tb.loop();
    if (sharedActionPending && xQueueSend(queues.actions, &pendingSharedAction, 0) == pdPASS)
    {
      sharedActionPending = false;
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
