#include "task_wifi.h"

#include <WiFi.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace
{
constexpr char WIFI_SSID[] = "DucHanh";
constexpr char WIFI_PASSWORD[] = "19052022";
constexpr uint32_t WIFI_RETRY_INTERVAL = 10000U;
}

void wifi_task(void *)
{
  Serial.print("Starting Wi-Fi connection ...\r\n");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  uint32_t previousWiFiAttempt = millis();

  while (true)
  {
    if (WiFi.status() != WL_CONNECTED && millis() - previousWiFiAttempt >= WIFI_RETRY_INTERVAL)
    {
      previousWiFiAttempt = millis();
      Serial.print("Wi-Fi disconnected; retrying ...\r\n");
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
