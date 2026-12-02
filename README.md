# MQTT IoT Device Monitor

Command-line C application that subscribes to simulated IoT device telemetry over MQTT, validates JSON messages, displays device status, and publishes alerts when thresholds are exceeded.

## Features

- Connects to a Mosquitto broker using libmosquitto (asynchronous)
- Subscribes to `iot/devices/+/telemetry`
- Parses and validates JSON with cJSON
- Tracks multiple devices by `device_id`
- Alerts: `HIGH_TEMPERATURE` (> 30 °C), `HIGH_HUMIDITY` (> 80 %), `LOW_BATTERY` (< 20 %)
- Publishes alerts to `iot/devices/<device_id>/alert`
- Automatic reconnect and resubscribe
- Shows time since last message per device; prints a device summary on Ctrl+C
- Graceful shutdown with Ctrl+C

## Requirements

- Linux (Ubuntu tested)
- gcc, make
- Mosquitto broker and clients
- libmosquitto and cJSON development libraries
- Python 3 with venv (for the simulator)

## Install dependencies

```bash
sudo apt update
sudo apt install build-essential mosquitto mosquitto-clients libmosquitto-dev libcjson-dev
sudo systemctl enable --now mosquitto
```

## Build

```bash
make
```

Clean build files:

```bash
make clean
```

## Run

Start the monitor:

```bash
./iot_monitor -H localhost -P 1883 -o monitor.log
```

Start the simulator in another terminal:

```bash
python3 -m venv venv
source venv/bin/activate
pip install "paho-mqtt>=2.0"
python mqtt_simulator.py
```

Watch alerts in a third terminal:

```bash
mosquitto_sub -h localhost -t 'iot/devices/+/alert' -v
```

Press `Ctrl+C` in the monitor to stop it and print the device summary.

## Command-line options

| Option | Description | Default |
|---|---|---|
| `-H host` | MQTT broker address | `localhost` |
| `-P port` | MQTT broker port | `1883` |
| `-o file` | Log received messages and alerts to a file (overwritten each run) | none |
| `-h` | Show help | |

## MQTT topics and message format

Telemetry (input):

```
iot/devices/<device_id>/telemetry
{"device_id":"sensor_01","temperature":24.5,"humidity":56.2,"battery":85,"timestamp":1794301200}
```

Alert (output):

```
iot/devices/<device_id>/alert
{"device_id":"sensor_01","alert":"LOW_BATTERY","value":15,"timestamp":1794301200}
```

## Testing

| # | Scenario | How to check |
|---|---|---|
| 1 | Connect to broker | Output shows `Connected to broker` |
| 2 | Multiple devices | `Device: sensor_01 ...`, `sensor_02`, `sensor_03` lines |
| 3 | Parse JSON | `Device:` lines show correct values |
| 4 | High temperature | `WARNING: ... high temperature` and alert on `/alert` topic |
| 5 | High humidity | `WARNING: ... high humidity` and alert |
| 6 | Low battery | `WARNING: ... low battery` and alert |
| 7 | Alert topics | `mosquitto_sub -t 'iot/devices/+/alert' -v` shows alerts |
| 8 | Malformed JSON | `mosquitto_pub -t iot/devices/sensor_99/telemetry -m 'not json'` gives `Invalid message ... invalid JSON` |
| 9 | Reconnect | `sudo systemctl stop mosquitto`, wait, `sudo systemctl start mosquitto`; monitor reconnects and resubscribes |
| 10 | Ctrl+C | Press Ctrl+C; program prints summary and exits |

Add your own results (screenshots or copied output) here.

## Known limitations

- Maximum 32 devices (`MAX_DEVICES`).
- Alerts use QoS 0 for subscriptions and QoS 1 for alert publishing.
- Thresholds are fixed in the code (not configurable).
- Alerts are sent only when a value crosses the limit, not on every message.
- No unit tests yet.
- No systemd service.
- Log file is overwritten on each run.

## Project files

- `main.c` – application source
- `Makefile` – build rules
- `mqtt_simulator.py` – provided Python simulator

