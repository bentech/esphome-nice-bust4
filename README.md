# Nice Bus T4 for ESPHome

Control a Nice gate or garage door from Home Assistant using the **Nice BiDi-WiFi**
module. [nice-wifi.yaml](nice-wifi.yaml) targets the onboard ESP32-WROOM-32E
using ESPHome's `esp32dev` target and Arduino framework. The module includes the
Bus T4 interface.

**[Flash the BiDi-WiFi](FLASHING.md)** · [Programming pads and boot sequence](FLASHING.md#enter-the-bootloader)
· [Wireless updates](FLASHING.md#wireless-updates)

The cover supports open, close, stop and percentage targets. The example also
provides step-by-step and pedestrian opening buttons, a diagnostic request,
an automatic closing switch and six Home Assistant actions.

## Build locally

Use Python 3.12 and the ESPHome release pinned in [requirements.txt](requirements.txt).
From the repository root in PowerShell, run the following once.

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
.\.venv\Scripts\esphome.exe config nice-wifi.yaml
.\.venv\Scripts\esphome.exe compile nice-wifi.yaml
```

On Linux or macOS, use `python3`, `cp -n` and the executables in `.venv/bin/`.
The first build downloads the ESP32 tools. The factory and OTA images are
`.esphome/build/bengate/build/firmware.factory.bin` and
`.esphome/build/bengate/build/firmware.ota.bin`. Compiling does not upload them.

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
| `web_password` | Secret | Web interface password for user `bengate` on port 80 |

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

For a cover with ID `nice_cover`, include [robus-diagnostics.yaml](robus-diagnostics.yaml)
in the device YAML. If you already have a `packages` section, add just the second line.

```yaml
packages:
  robus_diagnostics: !include robus-diagnostics.yaml
```

While idle the package reads one field every five seconds. A complete pass
takes about 55 seconds with an empty command queue. During movement and a
reported auto-close countdown it requests motor data about once a second.
Position targets take priority. **Inputs Status** refreshes the photocell,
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

Live diagnostic samples expire after 150 seconds or on controller loss.
Non-zero speed, torque and countdown samples expire after four seconds.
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

Based on [pruwait/Nice_BusT4](https://github.com/pruwait/Nice_BusT4).
BiDi-WiFi pin assignments were checked against the [community schematic](https://github.com/gashtaan/nice-bidiwifi-firmware/blob/main/schematics/bidiwifi.pdf)
and [ESPHome hardware example](https://github.com/makstech/esphome-BusT4/blob/main/example.yaml).
The original project reported tests with Wingo5000/MCA5, Robus RB500HS,
SO2000, Road 400 and DPRO924. This ESP32 revision still needs hardware testing.
