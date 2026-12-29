# Nice Bus T4 for ESPHome

Control a Nice gate or garage door from Home Assistant using an ESP32 and a
Bus T4 adapter. The example builds the local [external component](components/bus_t4)
for an `esp32dev` board with the Arduino framework.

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
`python -c "import base64, secrets; print(base64.b64encode(secrets.token_bytes(32)).decode())"`.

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
| UART | GPIO17 TX, GPIO16 RX | Dedicated 19,200 baud, 8 data bits, no parity, 1 stop bit |
| Status LED | GPIO2, inverted | Optional. [GPIO2 is a boot strapping pin](https://esphome.io/guides/faq/#why-am-i-getting-a-warning-about-strapping-pins). Remove the LED block if unsuitable for your board. |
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

**Use a suitable Bus T4 interface.** The original project describes 5 V signalling
and a 24–28 V supply on the connector. Do not wire these directly to ESP32 GPIO.
Confirm the pinout and supply against your controller's manual before connecting.
The [connector photo](img/connector.jpg), [older D1 mini diagram](img/diagram.jpg),
[adapter schematic](img/Schematic_bust4_2023-10-18.png) and [PCB files](gerber/)
are historical references. They have not been verified for your board.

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

- **Step-by-step** sends the controller's SBS command. **Partial opening 1**
  uses its programmed pedestrian position.
- **Inputs Status** requests BlueBus diagnostics (field `D0`). Watch the RX log.
- **Auto-closing** writes both automatic closing and close-after-photocell settings,
  as in the original configuration. Its displayed state follows the automatic
  closing setting reported by the controller.
- **Advanced actions** include `raw_command`, `send_inf_command`,
  `gate_length_recognition`, `devices_recognition`, `opening_force` and
  `closing_force`. These can move the gate or change controller settings.
  Check the controller manual before using them.

See the [protocol notes](PROTOCOL.md) for action parameters and packet examples.

## Tests

The [build workflow](.github/workflows/build.yml) runs the standalone C++ tests and
compiles the ESP32 example with dummy credentials. To run the packet tests with GCC:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -Icomponents/bus_t4 tests/protocol_test.cpp components/bus_t4/protocol.cpp -o /tmp/bus-t4-test
/tmp/bus-t4-test
```

## Credits

Based on [pruwait/Nice_BusT4](https://github.com/pruwait/Nice_BusT4).
The original project reported tests with Wingo5000/MCA5, Robus RB500HS,
SO2000, Road 400 and DPRO924. This ESP32 revision still needs hardware testing.
