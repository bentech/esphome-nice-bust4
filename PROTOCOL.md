# Bus T4 packet reference

These notes describe the frames handled by this component. They are based on
the original implementation and captures in this repository.

## Serial framing

The UART runs at 19,200 baud, 8N1. Each transmission starts with a break.
The component requests 521 µs low (ten bit periods), then 52 µs high before
sending the first byte. The receiver accepts a frame whether the UART reports
the break as zero bytes or omits it. Neither the break nor the stop bit is
part of a hex command.

| Zero-based offset | Meaning |
| --- | --- |
| 0 | Start marker `55` |
| 1 | Frame length minus three |
| 2–3 | Destination address, high byte first |
| 4–5 | Source address, high byte first |
| 6 | Message type, `01` for CMD or `08` for INF |
| 7 | Body length plus one |
| 8 | XOR of bytes 2–7 |
| 9 onwards | Message body |
| Penultimate | XOR of the body bytes |
| Last | Repeat of byte 1 |

A control request has body `01 82 <command> 64`. An information request has
body `<device> <field> <operation> <offset> <data length> [data...]`.
Information replies put the error byte at offset 13, followed by the data.
Motion reports use bytes 12–13 for the position and byte 14 for the error.
The [constant table](components/bus_t4/consts.h) lists known fields and commands.

### Captured STOP command

![UART break followed by a STOP command](img/uart_stop_cmd.png)

```text
55 0C 00 03 00 81 01 05 86 01 82 02 64 E5 0C
```

This capture uses source `0081` and destination `0003`. The example gateway
defaults to `0066`, so its header checksum will differ. In the
[original Robus log](img/log2.png), the motion report below contains encoder
count `052B` (1,323), about 77.2% of the [recorded travel](img/log.png) of 1,714.

```text
55 0E FF 01 00 03 01 07 FB 04 40 02 05 2B 00 68 0E
```

## Advanced actions

`raw_command` takes a complete frame in `raw_cmd`. Hex pairs may be contiguous
or separated by whitespace, periods or colons. Both sizes and checksums must
match. The frame supplies its own addresses and bypasses controller discovery.

`send_inf_command` builds an information frame with the configured gateway as
source. For example, this requests diagnostics from controller `0003`.

```yaml
to_addr: "0003"
whose: "04"
command: "D0"
type_command: "99"
next_data: "00"
data_on: false
data_command: ""
```

`to_addr` is two bytes. `whose`, `command`, `type_command` and `next_data` are
one byte each. Operations include GET (`99`) and SET (`A9`). With `data_on`
enabled, supply 1–242 hex bytes in `data_command`. Force actions use the
`force` argument as hex data. Recognition actions take no arguments.

## ROBUSR10 read-only diagnostics

The [captured frames](tests/protocol_test.cpp) are from firmware FG01c.
Offsets below count from the start of the reply data at frame byte 14.
Value requests use device `04`, operation `99` and no payload.

| Field | Reply size | Meaning |
| --- | --- | --- |
| D0 | 27 | BlueBUS PHOTO is bit 0 of byte 2 for presence. Check line, standby and fault flags before reading bit 0 in both bytes 11 and 19. |
| D1 | 14 | Byte 0 bit 0 indicates STOP input continuity status. Byte 2 bits 0 and 1 are the open and closed limits. Byte 10 masks `01`, `02`, `04` and `18` indicate position, BlueBUS, STOP and settings faults respectively. |
| D2 | 28 | Big-endian words at offsets 2, 8, 10, 14 and 20 give the countdown, service voltage, torque, sign-magnitude motor temperature and speed. |
| DA | 8 | Manoeuvre outcome codes. Preserve wire order because the newest slot is unconfirmed. |
| B2, B1 | 4 each | Big-endian maintenance count and threshold respectively. |
| 81 | 1 | Configured pause in seconds. |
| 22, 23 | 2 each | Second and third pedestrian presets in encoder units. |
| 51, 52 | 1 each | Assignments of outputs 1 and 2. The optional courtesy light buttons check for mode 6. |
| 11, 18, 19, 21, 24, 25 | 2 each | Current encoder count, open and closed limits, first preset and two slowdown distances. |
| 42, 43, 45, 46, 4A, 4B | 1 each | Normal speeds, reduced speeds and force settings in opening/closing pairs. |
| 5B, 84, 85, 8C, 94 | 1 each | Courtesy duration, close after PHOTO, PHOTO delay, standby enable and pre-flash enable. |

D1 INFO on FG01c has a five-byte header and fourteen availability bytes.
Apply byte 4 masks `01`, `04` and `08` to the corresponding data byte for
motor 1 and the two output commands. Byte 5 value `03` identifies a normally
closed STOP input. Byte 9 masks `04` and `08` indicate standby and battery
operation. Do not infer output activity from byte 12. The observed value
was `01` with both outputs off.

D2 INFO (operation `89`, reply `09`) gives 14 descriptors after a five-byte
header. Bit 15 marks support. The lower 15 bits of descriptors 5 and 10
(zero-based) both read 100 on this controller. The component suppresses
percentages without a usable scale or when a reading exceeds its scale.
D2 descriptor 3 gives the BlueBUS load scale. On FG01c this is 100. The
load and courtesy countdown are words at offsets 6 and 4 respectively.

DA returned eight zeros on FG01c. This does not verify that history is
populated. Codes 3 and 10 flag an obstruction in the stored history.
An unrecognised code leaves the obstruction result unknown unless another
slot positively identifies one. See the [community manoeuvre decoder](https://github.com/Jordi-14/homeassistant_nice/blob/main/custom_components/nice_bidiwifi/protocol/t4/maneuvers.py).

The closed gate returned `02` in D1 byte 2 and `05` in the status reply
(`04/01`). D1 is a bit field. Treating it as a motion code caused a false
open event. Keep these diagnostics separate from cover updates.

References include the [Nice ROBUS diagnostics tables](https://www.niceforyou.com/sites/default/files/upload/manuals/robus_600-1000-en.pdf#page=18)
and community interpretations of [D0](https://github.com/Jordi-14/homeassistant_nice/blob/main/custom_components/nice_bidiwifi/protocol/t4/bluebus.py)
and [D1/D2](https://github.com/Jordi-14/homeassistant_nice/blob/main/custom_components/nice_bidiwifi/protocol/t4/io.py).
