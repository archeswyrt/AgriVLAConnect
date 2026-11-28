#include <Arduino.h>
#include <WiFi.h>
#include <Arduino_MQTT_Client.h>
#include <ThingsBoard.h>
#include <LiquidCrystal_I2C.h>
#include <Wire.h>

// -------------------- Hardware configuration --------------------
#define SDA_PIN GPIO_NUM_11
#define SCL_PIN GPIO_NUM_12

constexpr uint8_t LCD_ADDR = 0x27;
LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);
const uint8_t COL[3] = {0, 6, 12};

// 0 = keep the current state until a new Serial command arrives.
// >0 = automatically set all zones to OFF after this many milliseconds.
const unsigned long AUTO_CLOSE_MS = 0;

// -------------------- Wi-Fi / Core IoT configuration --------------------
constexpr char WIFI_SSID[] = "giahuy";
constexpr char WIFI_PASSWORD[] = "12345678";
constexpr char TOKEN[] = "2u50wiz7tffulvvcbq9o";

constexpr char THINGSBOARD_SERVER[] = "app.coreiot.io";
constexpr uint16_t THINGSBOARD_PORT = 1883U;

constexpr uint32_t MAX_MESSAGE_SIZE = 1024U;
constexpr uint32_t SERIAL_DEBUG_BAUD = 115200U;
constexpr uint32_t TELEMETRY_SEND_INTERVAL = 10000U;
constexpr uint32_t WIFI_RETRY_INTERVAL = 10000U;

WiFiClient wifiClient;
Arduino_MQTT_Client mqttClient(wifiClient);
ThingsBoard tb(mqttClient, MAX_MESSAGE_SIZE);

// -------------------- LCD / zone control data --------------------
int level[3] = {0, 0, 0};
bool active[3] = {false, false, false};
unsigned long lastCmdAt = 0;
String serialLine;

// Send zone data immediately after a change and after reconnecting.
bool zoneTelemetryPending = true;
uint32_t previousDataSend = 0;
uint32_t previousWiFiAttempt = 0;

// -------------------- LCD functions --------------------
void render()
{
  char buf[17];
  snprintf(buf, sizeof(buf), "Z1:%d  Z2:%d  Z3:%d", level[0], level[1], level[2]);

  lcd.setCursor(0, 0);
  lcd.print(buf);

  for (int i = 0; i < 3; i++)
  {
    lcd.setCursor(COL[i], 1);
    lcd.print(active[i] ? "OPN" : "CLS");
  }
}

void allOff()
{
  for (int i = 0; i < 3; i++)
  {
    active[i] = false;
    level[i] = 0;
  }

  render();
  zoneTelemetryPending = true;
}

void handleLine(const String &s)
{
  if (s == "S")
  {
    allOff();
    Serial.println("OK STOP");
    return;
  }

  int v[3];
  if (sscanf(s.c_str(), "A,%d,%d,%d", &v[0], &v[1], &v[2]) == 3)
  {
    for (int i = 0; i < 3; i++)
    {
      level[i] = constrain(v[i], 0, 3);
      active[i] = level[i] > 0;
    }

    lastCmdAt = millis();
    render();
    zoneTelemetryPending = true;

    Serial.println("OK ACT");
  }
  else
  {
    Serial.println("ERR");
  }
}

void processSerialInput()
{
  while (Serial.available())
  {
    char c = static_cast<char>(Serial.read());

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

// -------------------- Core IoT telemetry --------------------
void sendZoneTelemetry()
{
  tb.sendTelemetryData("zone1_level", level[0]);
  tb.sendTelemetryData("zone2_level", level[1]);
  tb.sendTelemetryData("zone3_level", level[2]);

  tb.sendTelemetryData("zone1_active", active[0]);
  tb.sendTelemetryData("zone2_active", active[1]);
  tb.sendTelemetryData("zone3_active", active[2]);

  Serial.println("[Core IoT] Zone telemetry sent");
  zoneTelemetryPending = false;
}

// -------------------- Wi-Fi functions --------------------
void InitWiFi()
{
  Serial.println("Starting Wi-Fi connection ...");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  previousWiFiAttempt = millis();
}

bool reconnect()
{
  if (WiFi.status() == WL_CONNECTED)
  {
    return true;
  }

  // Retry without blocking Serial input and LCD updates.
  if (millis() - previousWiFiAttempt >= WIFI_RETRY_INTERVAL)
  {
    previousWiFiAttempt = millis();
    Serial.println("Wi-Fi disconnected; retrying ...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }

  return false;
}

// -------------------- Arduino setup --------------------
void setup()
{
  Serial.begin(SERIAL_DEBUG_BAUD);

  Wire.begin(SDA_PIN, SCL_PIN);
  lcd.init();
  lcd.backlight();
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("AgriVLA demo");
  lcd.setCursor(0, 1);
  lcd.print("Connecting...");

  InitWiFi();

  lcd.clear();
  render();

  previousDataSend = millis();
}

// -------------------- Main loop --------------------
void loop()
{
  // Always process commands from the Python/host application.
  processSerialInput();

  // Keep the original optional automatic OFF behavior.
  if (AUTO_CLOSE_MS > 0 && (level[0] || level[1] || level[2]) &&
      (long)(millis() - lastCmdAt) >= (long)AUTO_CLOSE_MS)
  {
    allOff();
  }

  if (!reconnect())
  {
    delay(10);
    return;
  }

  if (!tb.connected())
  {
    Serial.print("Connecting to Core IoT: ");
    Serial.println(THINGSBOARD_SERVER);

    if (!tb.connect(THINGSBOARD_SERVER, TOKEN, THINGSBOARD_PORT))
    {
      Serial.println("Failed to connect to Core IoT");
      delay(100);
      return;
    }

    // Send the current zone values again after MQTT reconnects.
    zoneTelemetryPending = true;
    tb.sendAttributeData("macAddress", WiFi.macAddress().c_str());
    Serial.println("Connected to Core IoT");
  }

  // Periodically refresh telemetry for the Dashboard time-series.
  if (millis() - previousDataSend >= TELEMETRY_SEND_INTERVAL)
  {
    previousDataSend = millis();
    zoneTelemetryPending = true;

    // Network diagnostics are device attributes, not external sensor readings.
    tb.sendAttributeData("rssi", WiFi.RSSI());
    tb.sendAttributeData("channel", WiFi.channel());
    tb.sendAttributeData("bssid", WiFi.BSSIDstr().c_str());
    tb.sendAttributeData("localIp", WiFi.localIP().toString().c_str());
    tb.sendAttributeData("ssid", WiFi.SSID().c_str());
  }

  // Publish immediately after a Serial command, or after the periodic refresh.
  if (tb.connected() && zoneTelemetryPending)
  {
    sendZoneTelemetry();
  }

  tb.loop();
  delay(10);
}
