# mqtt-accessories

Firmware for the FET board: a WEMOS LOLIN32 Lite (ESP32) driving 5 IRLZ44N MOSFET channels for the
Inglenook's solenoid turnouts and decoupler tracks, controlled over MQTT. Arduino sketch.

## Channels

| GPIO | What |
|------|------|
| 23 | Turnout 101 straight (payload `0`) |
| 18 | Turnout 101 turn (payload `1`) |
| 17 | Turnout 102 straight |
| 16 | Turnout 102 turn |
| 13 | Decouplers 101, 102 and 103, wired in parallel |

Every pulse is 100 ms (hard cap 500 ms), one coil at a time, and an `esp_timer` switches it off even if
WiFi or MQTT stalls. The pin map is at the top of `mqtt-accessories.ino`.

## MQTT (topic root `layout/inglenook`)

- `cmd/turnout/<id>` payload `0`/`1`, answered by retained `status/turnout/<id>`.
- `cmd/decoupler/<id>` payload `1`, answered by `status/decoupler/<id>`. Ganged decouplers fire together, so
  one command reports all three.
- `status/online/fet` retained `1`/`0` (last will), `status/devices/fet` retained list of turnouts and decouplers.

## Flash over USB (Linux, arduino-cli)

One-time setup:

```sh
curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BINDIR=~/.local/bin sh
arduino-cli config init
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32
arduino-cli lib install PubSubClient
sudo usermod -aG dialout $USER   # then log out and in, for /dev/ttyUSB0
```

Each flash:

```sh
cp secrets.example.h secrets.h   # first time only; fill in WiFi, MQTT_HOST, OTA password
arduino-cli board list           # the LOLIN32 Lite shows up as /dev/ttyUSB0 (CH340)
arduino-cli compile --fqbn esp32:esp32:lolin32-lite -u -p /dev/ttyUSB0 .
arduino-cli monitor -p /dev/ttyUSB0 -c baudrate=115200
```

Keep the coil supply off while flashing: the FET gates float until the firmware sets the pins LOW.
