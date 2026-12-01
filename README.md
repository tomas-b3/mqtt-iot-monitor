# MQTT IoT Device Monitor

A command-line C program that receives telemetry from simulated IoT devices over MQTT, checks the data, shows device status, and publishes alerts when limits are exceeded.

## Required dependencies

- Linux (tested on Ubuntu)
- `gcc` and `make`
- Mosquitto broker and clients
- `libmosquitto` and `cJSON` development libraries
- Python 3 with `venv` (for the simulator)

Install them:

```bash
sudo apt update
sudo apt install build-essential mosquitto mosquitto-clients libmosquitto-dev libcjson-dev python3-full python3-venv
```

## Build instructions

Clone the repository and build:

```bash
git clone https://github.com/YOUR_USERNAME/mqtt-iot-monitor.git
cd mqtt-iot-monitor
make
```

To remove the built program:

```bash
make clean
```

## Usage examples

```bash
./iot_monitor -h                                  # show help
./iot_monitor                                     # localhost:1883, no log file
./iot_monitor -H localhost -P 1883                # explicit host and port
./iot_monitor -H 192.168.1.100 -P 1883 -o monitor.log   # log to a file
```

| Option | Meaning | Default |
|---|---|---|
| `-H host` | Broker address | `localhost` |
| `-P port` | Broker port | `1883` |
| `-o file` | Save output to a file (overwritten each run) | none |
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

Alert types: `HIGH_TEMPERATURE` (temperature > 30 °C), `HIGH_HUMIDITY` (humidity > 80 %), `LOW_BATTERY` (battery < 20 %).

Valid `device_id` values use only letters, digits, `_` and `-`.

## Instructions for starting the broker and simulator

1. Start Mosquitto and check it:

   ```bash
   sudo systemctl enable --now mosquitto
   sudo systemctl status mosquitto
   ```

2. Start the simulator (in its own terminal):

   ```bash
   python3 -m venv venv
   source venv/bin/activate
   pip install "paho-mqtt>=2.0"
   python mqtt_simulator.py
   ```

3. Start the monitor (in another terminal):

   ```bash
   ./iot_monitor -H localhost -P 1883 -o monitor.log
   ```

4. Watch alerts (in a third terminal):

   ```bash
   mosquitto_sub -h localhost -t 'iot/devices/+/alert' -v
   ```

Start `mosquitto_sub` before the simulator, otherwise early alerts are missed (alerts are not retained).

## Testing instructions and results

| # | Test | How to run | Expected result |
|---|---|---|---|
| 1 | Connect to broker | Start monitor | `Connected to broker`, `Subscription active` |
| 2 | Multiple devices | Run simulator | `Device:` lines for `sensor_01`, `sensor_02`, `sensor_03` |
| 3 | Parse JSON | Check `Device:` lines | Values match the simulator output |
| 4 | High temperature | Wait for simulator | `WARNING: ... high temperature` and `Alert sent` |
| 5 | High humidity | Wait for simulator | `WARNING: ... high humidity` and `Alert sent` |
| 6 | Low battery | Wait for simulator | `WARNING: ... low battery` and `Alert sent` |
| 7 | Alert topics | `mosquitto_sub -t 'iot/devices/+/alert' -v` | Alerts appear on `iot/devices/<id>/alert` |
| 8 | Malformed JSON | `mosquitto_pub -t iot/devices/test/telemetry -m 'not json'` | `Invalid message from ...: invalid JSON` |
| 9 | Broker restart | `sudo systemctl stop mosquitto`, wait, `sudo systemctl start mosquitto` | `Connection lost`, then `Connected to broker` and `Subscription active` |
| 10 | Ctrl+C | Press `Ctrl+C` in the monitor | `Shutting down...` and `Device summary` |

### Results

Paste your output here, for example:

```
[14:20:37] Device: sensor_01 | Temperature: 36.7 C | Humidity: 53.6 % | Battery: 83 % | Since last message: 2 s
[14:20:37] WARNING: sensor_01 - high temperature (36.7 C)
[14:20:37] Alert sent: iot/devices/sensor_01/alert -> {"device_id":"sensor_01","alert":"HIGH_TEMPERATURE","value":36.72,"timestamp":1796041237}
```

## Known limitations

- Maximum 32 devices.
- Thresholds are fixed in the code.
- Alerts are not retained, so a subscriber that connects later does not see earlier alerts.
- Device data is shared between threads without a mutex, so a race condition is possible.
- Device IDs with spaces or `/` are rejected.
- Inactive devices are only reported in the log, no alert is published.
- No TLS and no username/password.
- No unit tests and no systemd service.

## Project files

- `main.c` – program source code
- `Makefile` – build rules
- `mqtt_simulator.py` – provided simulator
- `README.md` – this file
- `.gitignore` – files that are not committed
