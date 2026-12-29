# ESPHome for Nice Bus T4

[![Build and test](https://github.com/bentech/esphome-nice-bust4/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/bentech/esphome-nice-bust4/actions/workflows/build.yml)

Control a Nice gate or garage door locally from Home Assistant. The
[`bus_t4` external component](components/bus_t4/) runs on the ESP32 inside
the **Nice BiDi-WiFi** module, using its built-in Bus T4 interface.

**[Wiring and flashing](FLASHING.md)** · [Home Assistant controls](#home-assistant-controls)
· [ROBUS diagnostics](#optional-robusr10-diagnostics) · [Protocol notes](PROTOCOL.md)

| What you need | Where to start |
| --- | --- |
| Open, stop, close, pedestrian access and percentage positioning | [Base configuration](nice-wifi.yaml) |
| ROBUSR10 fault history, beam and STOP inputs, motor readings and service counters | [ROBUS configuration](nice-robus.yaml) |
| An existing ESPHome device with a suitable Bus T4 interface | [External component setup](#external-component-setup) |

### Hardware tested

The BiDi-WiFi example uses an ESP32-WROOM-32E with ESPHome's `esp32dev`
target and Arduino framework. A Nice RBA3R10 reporting `ROBUSR10` firmware
`FG01c` was used to verify a supervised open/close cycle, endpoint feedback,
wireless updates and idle diagnostics. Travel times and obstruction decoding
have been tested with simulated data. Other controllers may expose fewer fields.

Flashing the module replaces the Nice firmware and app pairing. Read the
[backup and wiring guide](FLASHING.md) before connecting a programmer.

## Build locally

Use Python 3.12 and the ESPHome release pinned in [requirements.txt](requirements.txt).
To get a copy in PowerShell, run

```powershell
git clone https://github.com/bentech/esphome-nice-bust4.git
cd esphome-nice-bust4
```

From the repository root, run the following once.

```powershell
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
if (!(Test-Path secrets.yaml)) { Copy-Item secrets.example.yaml secrets.yaml }
```

[secrets.example.yaml](secrets.example.yaml) contains public dummy credentials.
They are sufficient for a compile check. **Replace every value in the ignored
`secrets.yaml` and rebuild before flashing.** Generate a fresh API key with
`.\.venv\Scripts\python.exe -c "import base64, secrets; print(base64.b64encode(secrets.token_bytes(32)).decode())"`.

```powershell
$config = "nice-wifi.yaml"  # Use "nice-robus.yaml" for ROBUSR10 diagnostics.
.\.venv\Scripts\esphome.exe config $config
.\.venv\Scripts\esphome.exe compile $config
```

On Linux or macOS, use `python3`, `cp -n` and the executables in `.venv/bin/`.
The first build downloads the ESP32 tools. The factory and OTA images are
`.esphome/build/nice-gate/build/firmware.factory.bin` and
`.esphome/build/nice-gate/build/firmware.ota.bin`. Both examples use the same
build directory. Compile the intended configuration immediately before flashing.

### Moving from Nice_BusT4_Bidi

This is the maintained repository. From an existing checkout of
[`bentech/Nice_BusT4_Bidi`](https://github.com/bentech/Nice_BusT4_Bidi), run

```sh
git remote set-url origin https://github.com/bentech/esphome-nice-bust4.git
git fetch origin
git diff HEAD origin/main -- nice-wifi.yaml
```

Back up your own YAML and secrets before updating. Keep your current device
name, friendly name, web login, API key and entity names. The public examples
now use `nice-gate` and web user `nicegate`. Changing the Git remote alone
does not require reflashing the device.

### External component setup

To use the component from GitHub, replace the local `external_components`
block in the [base example](nice-wifi.yaml) with the following block.
Keep the UART and cover configuration that matches your hardware.

```yaml
external_components:
  - source: github://bentech/esphome-nice-bust4@main
    components: [bus_t4]
```

## Configuration

[nice-wifi.yaml](nice-wifi.yaml) loads `components/bus_t4` from this checkout.
Keep the YAML alongside the `components` directory when copying it to ESPHome.

| Setting | Default | Purpose |
| --- | --- | --- |
| Bus T4 UART | GPIO21 TX, GPIO18 RX | 19,200 baud, 8 data bits, no parity, 1 stop bit |
| Wi-Fi LED | GPIO25, active low | Lit when connected to the Wi-Fi network |
| Bus activity | GPIO26 RX, GPIO27 TX, active low | Short pulses for valid incoming frames from other devices and outgoing frames |
| `address` | Discovered | First controller to respond. Set an explicit 16-bit address when several controllers share a bus. |
| `use_address` | `0x0066` | This adapter's source address |
| `api_key` | Secret | Shared by the encrypted native API and [ESPHome OTA](https://esphome.io/components/ota/esphome/#encryption) |
| `ota_pass` | Secret | Fallback hotspot password, retained under its original name |
| `web_password` | Secret | Web interface password for user `nicegate` on port 80 |

Existing installations need the new `web_password` secret. The web server uses
digest authentication over HTTP and has web uploads disabled. Keep it on a trusted
network. If upgrading an older device, review the ESPHome OTA migration notes
before changing how it accepts firmware.

### Hardware and first checks

The BiDi-WiFi programming pads use UART0. The gate uses a separate UART.
For a separate ESP32 and external adapter, match `tx_pin` and `rx_pin` to your
wiring (previous example TX17/RX16), omit `rx_led` and `tx_led` if unused, and
remove the Wi-Fi LED output and its two Wi-Fi callbacks. Use an appropriate
level-shifting interface. Never connect the gate's supply directly to ESP32 pins.
The [older D1 mini diagram](img/diagram.jpg), [adapter schematic](img/Schematic_bust4_2023-10-18.png)
and [PCB files](gerber/) describe separate hardware.

1. Check for `Looking for Bus T4 devices` and `Found controller at` in the
   ESPHome logs. Serial logging is disabled. Use the native API for logs.
2. If only TX packets appear, check the adapter, TX/RX mapping and ground.
   Compare the break and packet timing with the [recorded trace](img/uart_stop_cmd.png).
   Discovery retries every 10 seconds. Ordinary cover commands are ignored until
   a controller is discovered or an address is configured.
3. Confirm reported state and travel limits before testing movement. Percentage
   positioning relies on encoder feedback and sends a stop when the target is
   crossed. Timing and stopping distance must be checked on the actual drive.
   Keep the gate clear and its physical safety devices in service.

### Home Assistant controls

- **Gate controller connected** tracks valid replies or reports from the selected
  controller. A quiet bus gets a read-only status query after 30 seconds. After
  90 seconds of silence the sensor turns off. A local echo, queued command or
  receiver packet cannot keep it online. The cover may still show its last state.
- **Gate controller product**, **Gate controller firmware** and **Wi-Fi signal**
  appear under diagnostics. Product and firmware show the last values the drive
  returned. They may be unknown if the drive does not supply them.
- **Step-by-step** sends the controller's SBS command. **Partial opening 1**
  uses its programmed pedestrian position.
- **Inputs Status** requests BlueBUS diagnostics (field `D0`) and, on ROBUSR10,
  controller inputs (`D1`). Watch the RX log or use the package below.
- **Auto-closing** writes both automatic closing and close-after-photocell settings,
  as in the original configuration. Its displayed state follows the automatic
  closing setting reported by the controller.
- **Advanced actions** include `raw_command`, `send_inf_command`,
  `gate_length_recognition`, `devices_recognition`, `opening_force` and
  `closing_force`. These can move the gate or change controller settings.
  Check the controller manual before using them.

See the [protocol notes](PROTOCOL.md) for action parameters and packet examples.

### Optional ROBUSR10 diagnostics

Use [nice-robus.yaml](nice-robus.yaml) for a complete example. For an existing
cover with ID `nice_cover`, include [robus-diagnostics.yaml](robus-diagnostics.yaml)
in the device YAML. If you already have a `packages` section, add just the second line.

```yaml
packages:
  robus_diagnostics: !include robus-diagnostics.yaml
```

The package samples BlueBUS and the controller inputs about every two
seconds. While idle it also rotates through 26 diagnostic and configuration
fields over about 52 seconds. During movement and a reported auto-close
countdown it requests motor data about once a second. The component skips
these requests when the command queue is busy or a position target is active.
**Inputs Status** refreshes the photocell,
STOP input and limits. **Refresh manoeuvre history** reads the eight slots
without clearing them.

| Reading | Interpretation |
| --- | --- |
| BlueBUS photocell PHOTO | On or Off is the controller's raw PHOTO signal. Standby, Fault, Bus unavailable and Not detected are separate states. Verify signal polarity before interpreting a beam interruption. |
| STOP input | Normal or Triggered or fault describes the whole input circuit. Multiple devices may share it. It cannot identify a wireless edge, battery level or a specific failure. |
| Limit switches | Open, Closed, Neither or Both. These observations never set the cover position. |
| Motor temperature and service voltage | Controller measurements in °C and V. |
| Maintenance count and threshold | The resettable service counter and configured threshold in manoeuvres. |
| Auto-close pause | Configured pause in seconds, independent of whether automatic closing is enabled. |
| Auto-close countdown | Seconds reported by the controller. A zero reading does not establish that auto-close is off. |
| Motor torque and speed | Percentages when the controller confirms a 0–100 scale. Torque cannot establish the force applied at the edge. |
| Last full opening and closing times | Measured seconds between observed departures and arrivals. Partial trips, stops and reversals are excluded. These start unknown after a reboot. |
| Maintenance remaining | Manoeuvres left before the configured threshold, with a minimum of zero. |
| Position, BlueBUS, STOP circuit and controller settings faults | Separate Home Assistant problem sensors from the controller's input diagnostics. |
| Manoeuvre history and obstruction | Eight slots in controller order. The problem sensor indicates an obstacle code anywhere in the history. An all-zero reply is unverified and leaves the sensor unknown. |
| Last OXI remote button | Last button seen on a compatible receiver. The event count distinguishes repeated presses. It does not identify a person. |
| BlueBUS load | Controller-reported percentage of the available scale. This is not a current reading in amps. |
| STOP input type | The electrical input type recognised by the controller, such as normally closed. |
| Motor energised, output 1 and 2 active | Sampled output commands. A lamp or motor may fail even if its output is energised. |
| Battery mode, standby active | Controller flags when supported. Battery mode needs verification against a real supply change. |
| Output assignments and timers | Configured functions, courtesy duration and remaining time, pre-flash, standby and close-after-photocell settings. |
| Travel settings | Encoder position, limits, pedestrian presets and slowdown distances in pulses. Speed and force settings are controller percentages. |

### Journey and maintenance monitoring

One full opening or closing counts as one journey. A pause or idle status
after a confirmed full opening preserves the start point for automatic
closing. Joining a pause after reboot cannot establish that start point.
The last journey stores
the peak and mean of sampled torque values and the lowest observed service
voltage. A trip with no samples leaves these readings unknown. A reversal
or intermediate stop ends the measurement. These events include intentional
commands and do not identify a physical obstruction.

Opening and closing have separate running averages. A journey needs at
least five torque samples and at least one per two seconds on average to
qualify. After five qualifying journeys in one direction, a reading at least
25% and five percentage points above that direction's baseline is excluded
from the average. Three consecutive qualifying high readings in that direction
flag **Elevated motor load**. A normal qualifying trip clears that direction's
flag. The baseline is a maintenance aid, not a force or safety measurement.

**Closing interrupted** tracks a stop or reversal during closing until the
next closed report. **Time away from closed** starts on observed departure
or the first open report. At five minutes it raises a separate warning.
These indicators never issue commands. **Photocell signal changes** counts
both edges of the raw signal. **STOP interruptions** counts transitions
from normal to interrupted. The event times are UTC and require clock
synchronisation from Home Assistant. An unknown time can mean no event
has occurred since startup or that the clock was unavailable.

The journey, event and disconnect counters and torque baselines reset
on ESP restart. To track full journeys across restarts in Home Assistant,
create daily, weekly and monthly Utility Meter helpers with **Completed
journeys** as their source and periodic source resets enabled.

Live diagnostic samples expire after 150 seconds or on controller loss.
Output and power flags expire after ten seconds, configuration readings
after ten minutes and non-zero speed, torque and countdown samples after
four seconds. Historical results and counters remain across bus outages.
These samples can miss short events. Keep safety functions in the gate
controller. Never use a sampled value as permission to move the gate.

### Optional controls

[robus-extra-controls.yaml](robus-extra-controls.yaml) is separate from
diagnostics. Its buttons are disabled by default. Include it alongside the
diagnostics package only after the gate and its safety devices have been
checked. Partial openings 2 and 3 require a closed gate and a preset inside
the learned travel range. Courtesy light commands require an output assigned
to that function. The component reads these settings and leaves them unchanged.

## Tests

The [build workflow](.github/workflows/build.yml) runs the standalone C++ tests and
compiles the ESP32 example with dummy credentials. To run the packet tests with GCC:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -Icomponents/bus_t4 tests/protocol_test.cpp components/bus_t4/protocol.cpp -o /tmp/bus-t4-test
/tmp/bus-t4-test
```

## Credits

This independently maintained project builds on
[pruwait/Nice_BusT4](https://github.com/pruwait/Nice_BusT4) and retains its
Git history. The original contributors are listed in the
[commit log](https://github.com/bentech/esphome-nice-bust4/commits/main/).
BiDi-WiFi pin assignments were checked against the [community schematic](https://github.com/gashtaan/nice-bidiwifi-firmware/blob/main/schematics/bidiwifi.pdf)
and [ESPHome hardware example](https://github.com/makstech/esphome-BusT4/blob/main/example.yaml).
The original project reported tests with Wingo5000/MCA5, Robus RB500HS,
SO2000, Road 400 and DPRO924. These models have not been retested with this revision.

For a [compatibility report](https://github.com/bentech/esphome-nice-bust4/issues),
include the controller model, firmware, ESPHome version and a short, redacted
Bus T4 log. Keep credentials, remote identifiers and firmware backups private.
