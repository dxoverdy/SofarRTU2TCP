# Code shared with AlphaRTU2TCP

SofarRTU2TCP is built from [AlphaRTU2TCP](https://github.com/dxoverdy/AlphaRTU2TCP) (public).  Until the
shared code becomes a PlatformIO library used by both, the files below are **copies kept identical**:
a fix in either repo is carried across to the other.  `tools/shared-diff.sh` shows any that differ.

Copied from AlphaRTU2TCP at commit `1266f76` (2026-12-21), plus the `PRODUCT_NAME` change to NetLog
made in both.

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
| `src/EthBridge.cpp/.h` | W5500 bridge with DHCP and NAT (off here: `ENABLE_ETHERNET_BRIDGE = false`) |
| `scripts/ota_auth.py` | Passes the OTA password to the uploader |
| `LICENSE.txt` | GPL-3.0 |

## Adapted from AlphaRTU2TCP (started as copies, now Sofar's own)

| File | What changed |
|---|---|
| `src/Bus.cpp/.h` | Was `AlphaBus`: AlphaESS's "power set" refresh removed; health check is `HEALTH_CHECK_REGISTER` |
| `src/ModbusTcp.cpp/.h` | Gateway unchanged; its native-TCP probe reads `HEALTH_CHECK_REGISTER` |
| `src/WebPanel.cpp/.h` | AlphaESS settings removed; the CT relay and the provisional snapshot added |
| `src/Ui.cpp/.h` | The framework (screens, menus, editors, text editor, WiFi, connections) kept; every AlphaESS menu removed |
| `src/Settings.cpp/.h`, `src/main.cpp` | Sofar's settings (NVS namespace `s2t`), no AlphaESS clock sync |
| `include/config.h`, `include/pins.h` | Sofar defaults (slave 0x01, writes off); `PIN_CT_RELAY` |
| `tools/panel-sim/` | Stubs and tour for the Sofar menus |
| `docs/make_pinouts.py` | **Not adapted yet** - still draws AlphaRTU2TCP's DB9 power and W5500 wiring |

## New here

`src/Inverter.cpp/.h` (Sofar: read-only, provisional), `src/CtRelay.cpp/.h`, `legacy/` (the old
Sofar2mqtt sketches, credentials redacted).
