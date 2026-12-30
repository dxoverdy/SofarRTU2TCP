# Code shared with AlphaRTU2TCP

SofarRTU2TCP is built from [AlphaRTU2TCP](https://github.com/dxoverdy/AlphaRTU2TCP) (public).  Until the
shared code becomes a PlatformIO library used by both, the files below are **copies kept identical**:
a fix in either repo is carried across to the other.  `tools/shared-diff.sh` shows any that differ.

Copied from AlphaRTU2TCP at commit `1266f76` (2026-12-21), plus changes made in both since:
- NetLog: `PRODUCT_NAME` from config.h.
- ModbusRtu (2026-12-21): replies to functions 0x01-0x04 are sized by their byte count (only 0x03
  before), plus any manufacturer codes a project lists in `RTU_BYTE_COUNTED_VENDOR_FUNCTIONS`
  (config.h) - Sofar's 0x42 and 0x49 here; none in AlphaRTU2TCP, which is unaffected.
- ModbusRtu (2026-12-21, from a contract review of the RS485 link): every request first waits for the
  line to be quiet for 3.5 characters (the Modbus frame gap), discarding stale bytes; the command gap
  can be set at run time (`setMinInterval`; AlphaRTU2TCP ties it to the inverter model, Sofar keeps
  `RS485_MIN_COMMAND_INTERVAL_MS`); `transact()`'s reply buffer must hold `MAX_PDU` bytes.
- ModbusRtu (2026-12-30): the reply timeout can be set at run time (`setReplyTimeout`, default
  `RS485_BYTE_TIMEOUT_MS`).  SofarRTU2TCP raises it for function 04 reads only (an ME3000SP takes up
  to 1.1 s); AlphaRTU2TCP doesn't call it, so it is unaffected.

## Identical in both (keep them that way)

| File | What |
|---|---|
| `src/Buttons.cpp/.h` | The seven keys, sampled by a 10ms timer, with auto-repeat |
| `src/Display.cpp/.h` | SH1106 OLED, sleep, the OTA progress screen |
| `src/Log.h`, `src/Timing.h` | Logging macro, intervals, 64-bit uptime |
| `src/ModbusRtu.cpp/.h` | Modbus RTU over RS485: CRC, timeouts, draining late bytes, pacing |
| `src/Net.cpp/.h` | WiFi chosen on the panel / web panel, trial join with fallback, the built-in network as a permanent fallback, live rename, OTA |
| `src/NetLog.cpp/.h` | The log on port 23 (history, then live) |
| `src/TimeZones.cpp/.h` | Zone names and POSIX rules |
| `scripts/ota_auth.py` | Passes the OTA password to the uploader |

## Adapted from AlphaRTU2TCP (started as copies, now Sofar's own)

| File | What changed |
|---|---|
| `src/Bus.cpp/.h` | Was `AlphaBus`: AlphaESS's "power set" refresh and the relay to an inverter's own Modbus TCP removed; health check is `HEALTH_CHECK_REGISTER`; function 04 reads; `command()` for Sofar's 0x42/0x49 |
| `src/ModbusTcp.cpp/.h` | Gateway only (no forwarding to an inverter's own server); function 04 passed through; writes only to 0x1200-0x1215; the box's control registers at 0xA000 |
| `src/WebPanel.cpp/.h` | AlphaESS settings removed; the CT relay, the readings and battery control in `/api/status` |
| `src/Ui.cpp/.h` | The framework (screens, menus, editors, text editor, WiFi) kept; every AlphaESS menu and Connections removed; the Battery menu and page added |
| `src/Settings.cpp/.h`, `src/main.cpp` | Sofar's settings (NVS namespace `s2t`), no AlphaESS clock sync; battery control and the four periods |
| `include/config.h`, `include/pins.h` | Sofar defaults (slave 0x01, writes off); no W5500; `PIN_CT_RELAY` on GPIO4 (the W5500's INT pin in AlphaRTU2TCP) |
| `tools/panel-sim/` | Stubs and tour for the Sofar menus |
| `docs/make_pinouts.py` | The same drawing pieces (board, module boxes, wire sheet with hops and joint dots); Sofar's pin lists, power (5V, no DB9) and wiring layout (RS485 to the 485s terminal, relay, no W5500) |

## Left out on purpose
The W5500 Ethernet bridge (`src/EthBridge.cpp/.h`) and forwarding to an inverter's own Modbus TCP
server: the ME3000SP has no LAN port (removed 2026-12-21).  Also AlphaRTU2TCP's DB9 power and
hold-up drawings (power.svg here is 5V; no holdup.svg or w5500.svg).

## New here

`src/Inverter.cpp/.h` (the readings snapshot), `src/Sofar.h` (registers and commands),
`src/Control.cpp/.h` (battery control and the schedule), `src/CtRelay.cpp/.h`, `tools/control-test/`,
`tools/sofar_dump.py`, `docs/REGISTERS.md`, `docs/CONTROL.md`, `referencematerial/`, `legacy/` (the
old Sofar2mqtt sketches, credentials redacted).

## Licences differ (2026-12-30)
SofarRTU2TCP is under the PolyForm Noncommercial 1.0.0 licence (`LICENSE.md`); AlphaRTU2TCP is
GPL-3.0.  The shared files are the same code under both, so whatever is published in AlphaRTU2TCP
can still be taken under the GPL from there.  `legacy/` here stays GPL-3.0 (built on Colin
McGerty's Sofar2mqtt).

