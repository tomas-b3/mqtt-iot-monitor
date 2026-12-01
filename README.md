
# MQTT IoT Device Monitor

A command-line C program that receives telemetry from simulated IoT devices over MQTT, checks the values, shows the status of each device, and publishes alerts when a limit is exceeded.

## Required dependencies

- Linux (tested on Ubuntu)
- `gcc` and `make`
- Mosquitto broker and clients
- `libmosquitto` development library
- `cJSON` development library
- Python 3 with `venv` (for the simulator)

## Install dependencies

Update the package list:

```bash
sudo apt update
```

Install the C build tools:

```bash
sudo apt install build-essential
```

Install Mosquitto (broker and command-line clients):

```bash
sudo apt install mosquitto mosquitto-clients
```

Install the libraries used by the C program:

```bash
sudo apt install libmosquitto-dev libcjson-dev
```

Install Python with virtual environment support:

```bash
sudo apt install python3-full python3-venv
```

Start Mosquitto:

```bash
sudo systemctl enable --now mosquitto
```

## Build instructions

Clone the repository:

```bash
git clone https://github.com/YOUR_USERNAME/mqtt-iot-monitor.git
```

Build the program:

```bash
make
```

This creates the `iot_monitor` program. It is compiled with `-Wall -Wextra -Werror`, so any warning stops the build.

To remove the built program:

```bash
make clean
```

## Usage examples

```bash
./iot_monitor -h                                        # show help
./iot_monitor                                           # localhost:1883, no log file
./iot_monitor -H localhost -P 1883                      # explicit host and port
./iot_monitor -H 192.168.1.100 -P 1883 -o monitor.log   # save output to a file
```

| Option | Meaning | Default |
|---|---|---|
| `-H host` | Broker address | `localhost` |
| `-P port` | Broker port | `1883` |
| `-o file` | Save output to a file (overwritten on each run) | none |
| `-h` | Show help | |

Press `Ctrl+C` to stop. The program prints a device summary and exits.

## MQTT topic structure and message format

Telemetry (received by the program):

```
Topic:   iot/devices/<device_id>/telemetry
Payload: {"device_id":"sensor_01","temperature":24.5,"humidity":56.2,"battery":85,"timestamp":1794301200}
```

Alert (published by the program):

```
Topic:   iot/devices/<device_id>/alert
Payload: {"device_id":"sensor_01","alert":"LOW_BATTERY","value":15,"timestamp":1794301200}
```

Alert types:

- `HIGH_TEMPERATURE`: temperature above 30 °C
- `HIGH_HUMIDITY`: humidity above 80 %
- `LOW_BATTERY`: battery below 20 %

`device_id` may contain only letters, digits, `_` and `-`.

## Instructions for starting the broker and simulator

Open four terminals in the project folder.

**Terminal 1: check the broker**

```bash
sudo systemctl status mosquitto
```

**Terminal 2: alert listener** (start it first, so no alert is missed)

```bash
mosquitto_sub -h localhost -t 'iot/devices/+/alert' -v
```

**Terminal 3: the monitor**

```bash
./iot_monitor -H localhost -P 1883 -o monitor.log
```

**Terminal 4: the simulator**

Create the virtual environment once:

```bash
python3 -m venv venv
```

Activate it and install the MQTT library inside it. Do not use `pip` outside the virtual environment:

```bash
source venv/bin/activate
pip install "paho-mqtt>=2.0"
```

Start the simulator:

```bash
python mqtt_simulator.py
```

Stop the simulator with `Ctrl+C`, then leave the environment with `deactivate`.

Stop the monitor with `Ctrl+C` as well.

## Testing instructions

Each test has a command to run and the result you should see.

| # | Test | How to run | Expected result |
|---|---|---|---|
| 1 | Connect to broker | Start the monitor | `Connected to broker`, `Subscription active` |
| 2 | Multiple devices | Run the simulator | `Device:` lines for `sensor_01`, `sensor_02`, `sensor_03` |
| 3 | Parse JSON | Look at the `Device:` lines | Values match the simulator output |
| 4 | High temperature | Wait for the simulator | `WARNING: ... high temperature` and `Alert sent` |
| 5 | High humidity | Wait for the simulator | `WARNING: ... high humidity` and `Alert sent` |
| 6 | Low battery | Wait for the simulator | `WARNING: ... low battery` and `Alert sent` |
| 7 | Alert topics | Watch Terminal 2 | Alerts appear on `iot/devices/<id>/alert` |
| 8 | Malformed JSON | Command below | `Invalid message from ...: invalid JSON` |
| 9 | Broker restart | Commands below | `Connection lost`, then `Connected to broker` |
| 10 | Ctrl+C | Press `Ctrl+C` in the monitor | `Shutting down...` and `Device summary` |

Test 8 command (in a new terminal):

```bash
mosquitto_pub -h localhost -t iot/devices/test/telemetry -m 'not json'
```

Test 9 commands:

```bash
sudo systemctl stop mosquitto
# wait about 5 seconds
sudo systemctl start mosquitto
```

### Results


Monitor output
<img width="1261" height="453" alt="01_monitor_output" src="https://github.com/user-attachments/assets/22f85d45-33d9-4343-b220-11f48adf3735" />



Alerts
<img width="997" height="158" alt="image" src="https://github.com/user-attachments/assets/08b253cb-d58e-4f95-981d-7e3afdd7c532" />



<!-- Screenshot 3: malformed JSON (test 8) -->
Malformed JSON
<img width="1015" height="38" alt="image" src="https://github.com/user-attachments/assets/8cf683aa-b30f-452e-8be2-b12e5958b89e" />

<img width="1015" height="59" alt="image" src="https://github.com/user-attachments/assets/2c6614e7-31fb-4de0-b1a8-31ae1a8f03d2" />


<!-- Screenshot 4: broker restart (test 9) -->
Reconnect
<img width="726" height="59" alt="image" src="https://github.com/user-attachments/assets/0ad3eeb5-73fa-4a07-9ea4-e63d19590a47" />

<img width="744" height="147" alt="image" src="https://github.com/user-attachments/assets/72718ee3-febc-40e4-8c1a-20b9b26aa8bf" />



<!-- Screenshot 5: Ctrl+C summary (test 10) -->
Summary
<img width="1014" height="290" alt="image" src="https://github.com/user-attachments/assets/04d650b6-df7a-4556-9b44-a2f141f13faa" />


## Known limitations

- Maximum 32 devices.
- Thresholds are fixed in the code.
- Alerts are not retained, so a subscriber that connects later does not see earlier alerts.
- Device data is shared between threads without a mutex, so a race condition is possible.
- Device IDs with spaces or `/` are rejected.
- Inactive devices are only reported in the log; no alert is published for them.
- No TLS and no username/password.
- No unit tests and no systemd service.

## Project files

- `main.c`: program source code
- `Makefile`: build rules
- `mqtt_simulator.py`: provided simulator
- `README.md`: this file
- `.gitignore`: files that are not committed
=======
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

