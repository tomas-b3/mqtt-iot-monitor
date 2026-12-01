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
