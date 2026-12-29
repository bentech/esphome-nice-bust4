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
