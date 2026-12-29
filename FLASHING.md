# Flashing a Nice BiDi-WiFi with ESPHome

For the ESP32-WROOM-32E BiDi-WiFi used with the Nice RBA3R10. These steps
replace the **plug-in module's** firmware. The gate controller keeps its own
firmware. Expect to lose the Nice app and pairing functions on the module.

**The two signals to remember are IO0 and EN.** Hold IO0 at ground while EN
goes high to start the serial loader. For normal operation, leave IO0 open
and power up again. The yellow buttons are firmware inputs, so do not rely
on either as the ESP32 reset.

If the module already runs this project and responds over Wi-Fi, skip to
[wireless updates](#wireless-updates).

## Prepare the firmware

Use PowerShell in the repository root. Follow [Build locally](README.md#build-locally)
to set up `.venv` and `secrets.yaml`. Replace all example values, including
the API key, web password and fallback hotspot password. Keep your API key
for Home Assistant and later OTA updates. The build used for tests contains
public dummy credentials.

```powershell
$python = ".\.venv\Scripts\python.exe"
$esphome = ".\.venv\Scripts\esphome.exe"
if (!(Test-Path secrets.yaml)) { throw "Create secrets.yaml first." }
$settings = Get-Content secrets.yaml -Raw
if ($settings -match 'example-(network|wifi|hotspot|web)|AQIDBAUGBwgJCgsM') {
    throw "Replace the public example values in secrets.yaml before flashing."
}
$config = "nice-wifi.yaml"  # Use "nice-robus.yaml" for ROBUSR10 diagnostics.
& $esphome compile $config
if ($LASTEXITCODE -ne 0) { throw "Build failed. Do not flash a previous image." }
$factory = (Resolve-Path ".\.esphome\build\nice-gate\build\firmware.factory.bin").Path
& $python -m serial.tools.list_ports -v
```

Identify the adapter's port by unplugging and reconnecting it before wiring
the board. Replace `COM5` with your port. Keep the same terminal open throughout.

```powershell
$port = "COM5"
$serial = @("--chip", "esp32", "--port", $port, "--baud", "115200",
            "--before", "no-reset", "--after", "no-reset")
```

## Wire the module on the bench

![BiDi-WiFi programming connections, jumper positions and boot sequence](img/bidi-flashing.svg)

The top half shows electrical connections. The inset shows the three serial
and enable pads with the connector on the left. Use the
[labelled board photo](https://github.com/makstech/esphome-BusT4/blob/main/img/bidiwifi-pinout.jpg)
to confirm IO0, +3V3 and GND on your board before connecting power.

1. Follow [Nice's isolation instructions](https://www.niceforyou.com/sites/default/files/upload/manuals/IDV0785A00EN.pdf#page=3).
   Isolate the gate supply, including battery backup, before removing the
   module. Keep it completely disconnected from the gate during bench work.
2. Use a **3.3 V logic** USB-to-TTL UART adapter and a regulated 3.3 V supply
   rated for [at least 500 mA](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32/schematic-checklist.html).
   Many USB serial adapters cannot supply that current. With a separate
   supply leave the adapter's VCC disconnected and share ground. Never put
   5 V or the gate's 24 V on a programming pad.
3. With all power off, match the board to the labelled photo.
   Orient the **two yellow buttons at the top** and the **gate connector at
   the bottom**. The three round pads down the left edge are TX, RX, EN
   from top to bottom. If the connector is pointing left, rotate the board
   a quarter turn anticlockwise. Check the pad locations against your revision.
   Identify wires by continuity with the board unpowered, regardless of colour.

| Module pad | Bench connection |
| --- | --- |
| GND | Supply negative and USB adapter GND |
| +3V3 | Regulated 3.3 V supply |
| TX (UART0, GPIO1) | USB adapter RX |
| RX (UART0, GPIO3) | USB adapter TX |
| EN (CHIP_PU) | Removable jumper to the same 3.3 V supply |
| IO0 (GPIO0, BOOT) | Temporary jumper to GND for download mode |

Leave RTS and DTR disconnected. GPIO21 and GPIO18 carry **gate** traffic.
They are separate from the UART0 programming pads. The
[community schematic](https://github.com/gashtaan/nice-bidiwifi-firmware/blob/main/schematics/bidiwifi.pdf)
shows the two interfaces and the EN circuit. The PCB layout and wire colours
on an individual installation have not been verified here.

## Enter the bootloader

| Stage | IO0 / BOOT | EN / enable |
| --- | --- | --- |
| Before applying power | Link to GND | Link to +3V3 with supply off |
| Power on for flashing | Keep grounded | Rises to 3.3 V |
| During the transfer | Release after startup | Keep at 3.3 V |
| Power on to run ESPHome | Leave open | Rises to 3.3 V |

1. With the bench supply off, link IO0 to GND and EN to +3V3.
2. Switch on the 3.3 V supply. Keep IO0 low as the ESP32 starts.
3. After a second, remove the IO0 jumper. Keep EN high for the session.
4. Check communication with the following read-only command.

```powershell
& $python -m esptool @serial flash-id
if ($LASTEXITCODE -ne 0) { throw "Check boot mode, power and UART wiring." }
```

Expect an ESP32 and a detected flash size. The example targets 4 MB.
If your board differs, check the target before writing. If it is already
powered and EN is jumpered to +3V3, hold IO0 low, briefly **remove** the EN
jumper and reconnect it, then release IO0. **Never short an EN pad strapped
to +3V3 to ground.** If in doubt, use the power-off sequence above.

The manual reset flags keep esptool from relying on automatic reset wiring.
If a later command stalls at `Connecting...`, re-enter the loader and retry
that step. See [Espressif boot mode selection](https://docs.espressif.com/projects/esptool/en/latest/esp32/advanced-topics/boot-mode-selection.html)
and [esptool reset options](https://docs.espressif.com/projects/esptool/en/latest/esp32/esptool/advanced-options.html).

## Back up before writing

Read the entire detected flash and compare it against the device. This saves
whatever is installed now. A previously overwritten Nice image cannot be
recovered by backing up ESPHome. Keep the backup private and outside the repo.
It can contain credentials and device-specific settings.

```powershell
$backup = Join-Path $HOME ("BiDi-WiFi-" + (Get-Date -Format "yyyyMMdd-HHmmss") + ".bin")
& $python -m esptool @serial read-flash 0x0 ALL $backup
if ($LASTEXITCODE -ne 0) { throw "Backup failed. Stop here." }
& $python -m esptool @serial verify-flash 0x0 $backup
if ($LASTEXITCODE -ne 0) { throw "Backup verification failed. Stop here." }
Get-Item $backup | Select-Object FullName, Length
Get-FileHash $backup -Algorithm SHA256
```

For 4 MB, expect **4,194,304 bytes**. Save a second copy and the hash.
A verified backup confirms the read, not that a restore will boot. If esptool
reports secure boot, flash encryption or restricted downloading, stop and
check the device's configuration. Do not force a write or change eFuses.

## First serial flash

Proceed only after verifying the backup and building with your own secrets.
Use the **merged factory image at offset 0x0**. The OTA image lacks the
bootloader and partition table. A full-chip erase is unnecessary.

```powershell
& $python -m esptool @serial write-flash 0x0 $factory
if ($LASTEXITCODE -ne 0) { throw "Write failed. Keep the board on the bench." }
& $python -m esptool @serial verify-flash 0x0 $factory
if ($LASTEXITCODE -ne 0) { throw "Firmware verification failed." }
```

1. Switch off bench power. Leave IO0 disconnected. Power up with EN high.
   Confirm the Wi-Fi LED lights and the module joins your network.
2. Check API logs. Substitute the assigned IP address if mDNS fails.

```powershell
& $esphome logs $config --device nice-gate.local
```

3. On the bench, a disconnected controller and repeated TX discovery pulses
   are expected. Press Ctrl+C to leave the logs.
4. Power off and disconnect the adapter, supply and **all temporary links**,
   including EN. Remove or individually insulate loose test wires. Refit
   the enclosure. With the gate isolated, reinstall the module in its Bus T4
   socket before restoring power. Never power it from both sources.
5. Look for `Found controller at` or `Controller … online`. Add **Nice Gate**
   through the Home Assistant ESPHome integration with the API key from
   `secrets.yaml`. Check **Gate controller connected**. Verify feedback against the
   actual gate before issuing movement commands. Keep the travel area clear
   and all physical safety devices operational.

## Wireless updates

For an installation already running this configuration, keep the same API
key, device name and configuration file. Replace the example hostname below
with your device's existing hostname. Run these commands from the repository root. The ESPHome client chooses
the OTA image. IO0 and EN need no changes.

```powershell
$config = "nice-wifi.yaml"  # Use your installed configuration.
.\.venv\Scripts\esphome.exe compile $config
if ($LASTEXITCODE -ne 0) { throw "Build failed" }
.\.venv\Scripts\esphome.exe upload $config --device nice-gate.local
```

## Troubleshooting

| Symptom | Check |
| --- | --- |
| No serial data | Check the COM port, close serial monitors, verify common ground, cross TX/RX and confirm EN is high. |
| Wrong boot mode | Repeat the power-up sequence with IO0 low. Leave GPIO2 undriven. |
| Flash fails or the ESP32 repeatedly resets | Check 3.3 V under load and shorten the leads. Keep the board disconnected from the gate. |
| Stays in the loader after writing | The manual flags leave it there. Remove IO0 from GND and power cycle. |
| No ESPHome serial logs | Serial logging is disabled. Read logs over Wi-Fi after boot. |
| Wi-Fi works but the controller is offline | Check seating with power off. Review RX/TX logs. A TX pulse alone does not confirm a reply. |

For recovery on the **same unprotected module**, re-enter the loader and
use the serial write and verification steps with the verified full backup
path in place of `$factory`. This replaces the current flash contents.

Further reading includes [BiDi-WiFi flashing notes](https://github.com/makstech/esphome-BusT4#flash-nice-bidi-wifi-module),
[esptool read and write](https://docs.espressif.com/projects/esptool/en/latest/esp32/esptool/basic-commands.html),
[verification](https://docs.espressif.com/projects/esptool/en/latest/esp32/esptool/advanced-commands.html)
and [ESPHome OTA](https://esphome.io/components/ota/esphome/).
