#include "task_lcd.h"
#include "global.h"

#include <Arduino.h>
#include <LiquidCrystal_I2C.h>
#include <Wire.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace
{
constexpr int SDA_PIN = GPIO_NUM_11;
constexpr int SCL_PIN = GPIO_NUM_12;
constexpr uint8_t LCD_ADDR = 0x27;
constexpr uint8_t COL[3] = {0, 6, 12};
constexpr uint32_t AUTO_CLOSE_MS = 0;  // A zero value disables automatic closing.

LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);
ZoneState zones;
uint32_t lastCmdAt = 0;
String serialLine;

void render()
{
  char buf[17];
  snprintf(buf, sizeof(buf), "Z1:%d  Z2:%d  Z3:%d", zones.level[0], zones.level[1], zones.level[2]);
  lcd.setCursor(0, 0);
  lcd.print(buf);

  for (int i = 0; i < 3; i++)
  {
    lcd.setCursor(COL[i], 1);
    lcd.print(zones.level[i] > 0 ? "OPN" : "CLS");
  }
}

void updateZones()
{
  render();
  ++zones.revision;
}

void allOff()
{
  for (int &level : zones.level)
  {
    level = 0;
  }
  updateZones();
}

void applyLevels(const int (&levels)[3])
{
  for (int i = 0; i < 3; i++)
  {
    zones.level[i] = levels[i];
  }
  lastCmdAt = millis();
  updateZones();
}

void handleLine(const String &line)
{
  if (line == "S")
  {
    allOff();
    Serial.print("OK STOP\r\n");
    return;
  }

  int levels[3];
  if (sscanf(line.c_str(), "A,%d,%d,%d", &levels[0], &levels[1], &levels[2]) == 3)
  {
    for (int &level : levels)
    {
      level = constrain(level, 0, 3);
    }
    applyLevels(levels);
    Serial.print("OK ACT\r\n");
  }
  else
  {
    Serial.print("ERR\r\n");
  }
}

void processSerialInput()
{
  while (Serial.available())
  {
    const char c = static_cast<char>(Serial.read());
    if (c == '\n')
    {
      serialLine.trim();
      if (serialLine.length() > 0)
      {
        handleLine(serialLine);
      }
      serialLine = "";
    }
    else if (c != '\r')
    {
      serialLine += c;
    }
  }
}
}

void lcd_task(void *pvParameters)
{
  const auto &queues = *static_cast<const TaskQueues *>(pvParameters);
  Wire.begin(SDA_PIN, SCL_PIN);
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("AgriVLA demo");
  lcd.setCursor(0, 1);
  lcd.print("Connecting...");
  lcd.clear();
  render();

  while (true)
  {
    const uint32_t previousRevision = zones.revision;
    ActionVector action;
    if (xQueueReceive(queues.actions, &action, 0) == pdPASS)
    {
      applyLevels(action.level);
      Serial.printf("[Core IoT] Applied action_vector: [%d,%d,%d]\r\n",
                    action.level[0], action.level[1], action.level[2]);
    }
    processSerialInput();
    if (AUTO_CLOSE_MS > 0 && (zones.level[0] || zones.level[1] || zones.level[2]) &&
        millis() - lastCmdAt >= AUTO_CLOSE_MS)
    {
      allOff();
    }
    if (zones.revision != previousRevision)
    {
      xQueueOverwrite(queues.zoneState, &zones);
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
