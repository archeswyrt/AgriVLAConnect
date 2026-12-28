# AgriVLAConnect

AgriVLAConnect connects a **Yolo Uno (ESP32-S3)** directly to Core IoT over MQTT. The Arduino firmware displays three simulated irrigation zones on a 16×2 LCD and reports their state back to Core IoT.

The firmware does not drive physical valves yet.

## How it works

FreeRTOS runs four tasks for Wi-Fi, MQTT, the LCD, and a blinking LED.

1. **Connect.** Wi-Fi retries every 10 seconds while offline. The ThingsBoard SDK uses PubSubClient and a device token to connect to `app.coreiot.io:1883`.
2. **Receive.** The board listens for `setActionVector` remote procedure calls (RPCs) and `action_vector` shared attribute updates. It requests the saved attribute on every connection.
3. **Apply.** The MQTT task uses ArduinoJson to validate exactly three integers from `0` to `3`, one per zone. It queues valid commands for the LCD task. Level `0` means closed (`CLS`) and levels `1–3` mean open (`OPN`).
4. **Report.** The LCD task puts the latest state in a second queue. MQTT publishes each zone’s level and active flag (e.g. `zone1_level`, `zone1_active`) on connection, after updates, and every 10 seconds.

## Quick start

1. Wire the I²C LCD (`0x27`) with SDA on GPIO 11 and SCL on GPIO 12. Connect the board over USB.
2. Set `WIFI_SSID` and `WIFI_PASSWORD` in [task_wifi.cpp](src/task_wifi.cpp). Set `TOKEN` in [task_mqtt.cpp](src/task_mqtt.cpp) to your Core IoT device’s access token. Keep credentials out of commits.
3. Install PlatformIO and run these commands from the project root in its terminal.

   ```sh
   pio run -e yolo_uno -t upload
   pio device monitor -b 115200
   ```

4. Wait for `Connected to Core IoT` in the serial monitor.

## Test a command

In Core IoT, send this server-side RPC to the device.

```json
{
  "method": "setActionVector",
  "params": { "action_vector": [2, 0, 3] }
}
```

Expect `queued` if accepted, `busy` if the queue is full, or `invalid_vector` for invalid input. Check the LCD to confirm the command took effect.

```text
Z1:2  Z2:0  Z3:3
OPN   CLS   OPN
```

- **Restore on reconnect** by setting the shared attribute `action_vector` to the JSON array `[2, 0, 3]`. An RPC alone does not save it.
- **Test offline** over USB serial at 115200 baud. Send `A,2,0,3` to apply the same levels or `S` to close all zones. End each command with a newline.