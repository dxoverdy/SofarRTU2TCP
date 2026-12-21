# SofarRTU2TCP

Modbus TCP, a front panel and a web panel for a **Sofar ME3000SP** battery inverter - an ESP32 on the
inverter's RS485 port.  Built from [AlphaRTU2TCP](https://github.com/dxoverdy/AlphaRTU2TCP) (the same
hardware design and much of the same code - see [SHARED.md](SHARED.md)), replacing the old
Sofar2mqtt (MQTT, ESP8266; kept in [legacy/](legacy/) for reference).

**Status: early - private until proven.**  It builds and runs as a read-only Modbus TCP gateway with
the panel, WiFi setup and web panel.  Nothing writes to the inverter yet: Modbus TCP writes are off,
and the status figures are provisional until the register survey (see CLAUDE.md).

![The panel](docs/panel/tour.gif)

## What works now
- **Modbus TCP on port 502** (read-only by default), translated to Modbus RTU at the inverter's baud
  rate (found automatically), with a short shared cache so several clients cost one RS485 read.
- **Front panel** (SH1106 OLED + 5-way key): status pages (provisional figures), Connections, WiFi
  (device name, scanned networks, password, Connect with fallback, Clear), the CT relay, screen timeout.
- **Web panel** at `http://<name>.local/` (user `admin`, the OTA password): the live screen and keys,
  WiFi setup, firmware upload, and a JSON API (`/api/status`, `/api/settings`, `/api/wifi...`,
  `/api/update`).
- **CT relay** (from the old sketch's MQTT `set/relay/...`): a setting, kept in flash.
- Over-the-air updates, a network log on port 23, safe mode after repeated crashes.

## Building
1. Copy `include/secrets.h.example` to `include/secrets.h`: the WiFi network to start on (always kept
   as a fallback) and an OTA password.
2. `pio run -e esp32 -t upload` over USB the first time; afterwards `pio run -e esp32-ota -t upload`,
   or the web panel's *Firmware update*.

Wiring: as AlphaRTU2TCP's ESP32 + RS485 module + OLED + keys (no W5500), plus the CT relay on GPIO4
(`include/pins.h`).  Power: USB or a 3.3V buck for now - the ME3000SP's own supply isn't known yet.

Licence: GPL-3.0.  The old Sofar2mqtt is by Colin McGerty, with the 2.0 rewrite by Adam Hill and
hybrid support by Rich Platts.
