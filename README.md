# SofarRTU2TCP

Modbus TCP, a front panel and a web panel for a **Sofar ME3000SP** battery inverter - an ESP32 on the
inverter's RS485 port.  Built from [AlphaRTU2TCP](https://github.com/dxoverdy/AlphaRTU2TCP) (the same
hardware design and much of the same code - see [SHARED.md](SHARED.md)), replacing the old
Sofar2mqtt (MQTT, ESP8266; kept in [legacy/](legacy/) for reference).

**Status: early - private until proven.**  It builds; not yet run on an inverter.  A Modbus TCP
gateway with the panel, WiFi setup and web panel, plus **battery control with a built-in Economy 7
schedule** - off until turned on.  The registers are checked against every Sofar document found
([docs/REGISTERS.md](docs/REGISTERS.md)) but not yet against his dad's inverter (the register
survey, CLAUDE.md).

![The panel](docs/panel/tour.gif)

## What it does
- **Battery control** ([docs/CONTROL.md](docs/CONTROL.md)): two charge and two discharge periods,
  each on or off, in GMT all year by default (as Economy 7 meters - no BST shifting), run by the box itself with Sofar's passive-mode commands -
  e.g. Economy 7: charge 00:30-07:30 at 2000 W to 100%, then hold the battery full (house on the
  grid) until 07:30.  The inverter's reply says whether each command was taken.  Needs the inverter
  in Passive mode; off by default.  A manual override, and Modbus TCP registers at 0xA000 for Home
  Assistant.
- **Modbus TCP on port 502**, translated to Modbus RTU at the inverter's baud rate (found
  automatically), with a short shared cache so several clients cost one RS485 read.  Reads with
  function 03 and 04; writes passed on only to Sofar's work-mode registers 0x1200-0x1215, and only
  when *TCP writes* is on (off by default) - never grid, safety or battery settings.
- **Front panel** (SH1106 OLED + 5-way key): Overview (battery + charging / - discharging, grid +
  exporting / - importing), Battery, Network and System pages; menus for Battery, WiFi (device name,
  scanned networks, password, Connect with fallback, Clear) and the box itself.
- **Web panel** at `http://<name>.local/`: the live screen and keys, WiFi setup, firmware upload,
  and a JSON API (below).
- **The house relay** (the old house sketch's `set/relay/high|low`): high feeds the house from the
  garage system and cuts the house inverter's CT, and the box puts the house battery in standby so
  the two inverters don't fight; low puts the house back on its own system.  From the panel, the
  web API (`/api/battery relay=1`) or Modbus TCP (register 0xA00A, so Home Assistant's Modbus
  integration can switch it).  Kept over a restart.  Only on the box with *Relay fitted*.
- Over-the-air updates, a network log on port 23, safe mode after repeated crashes.

## The front panel

| | | |
|---|---|---|
| ![Overview](docs/panel/overview.png) | ![Battery page](docs/panel/battery-page.png) | ![Menu](docs/panel/menu.png) |
| Overview | Battery page | Menu |
| ![Battery menu](docs/panel/battery.png) | ![Charge 1](docs/panel/battery-period.png) | ![Now](docs/panel/battery-now.png) |
| Battery | A period (Economy 7) | Manual override |
| ![Limits](docs/panel/battery-limits.png) | ![CT relay](docs/panel/battery-relay.png) | ![Control on](docs/panel/battery-control-on.png) |
| Limits | CT relay | Turning control on |

**WiFi from the panel** - a new network or device name without reflashing:

| | | |
|---|---|---|
| ![WiFi menu](docs/panel/wifi-menu.png) | ![WiFi status](docs/panel/wifi-status.png) | ![Device name editor](docs/panel/wifi-name.png) |
| WiFi menu | Status | Device name |
| ![Networks in range](docs/panel/wifi-networks.png) | ![Password editor](docs/panel/wifi-password.png) | ![Connect confirmation](docs/panel/wifi-connect.png) |
| Networks in range | Password | Confirm, with the fallback |
| ![Joined](docs/panel/wifi-joined.png) | | |
| Joined - only now saved | | |

LEFT/RIGHT move between the status pages; SET opens the menu; BACK comes out.  The screen turns off
after 2 minutes without a key (configurable); **any key wakes it**, and that first press does
nothing else.

- **Battery** ([docs/CONTROL.md](docs/CONTROL.md)): *Control* on/off; *Now* - override the schedule
  (Schedule, Auto, Charge, Discharge, Standby, Battery save); *Charge 1/2*, *Discharge 1/2* - on/off,
  HH:MM-HH:MM, power, charge to / down to %; *Limits* - max charge (100%), min charge (10%), and at
  the min: Standby or Auto; *Relay* - *Low: house* / *High: garage*, and whether high also puts the
  battery in standby (house box only); *Status*.
- **WiFi** - change networks without reflashing:
  - *Status*: the network in use (*saved* or *built-in*), IP address, signal and device name.
  - *Name*: the device name - its hostname and `<name>.local` address.  Letters, digits and `-`.
  - *Network*: scans and lists the networks in range (strongest first), or *Type a name...* for a
    hidden one.  Choosing a secured network asks for its password straight away.  **2.4 GHz only.**
  - *Password*: shows only *unchanged* / *new* / *none*.
  - *Connect* tries the new details.  If they don't connect within 25 seconds it goes back to the
    network it was on; nothing is saved until a network has actually been joined.
  - *Clear* forgets the saved network and name: back to `DEVICE_NAME` on the network built in from
    `secrets.h`.
  - Text is entered with the keys: UP/DOWN change the character under the cursor (hold to go
    faster), LEFT/RIGHT move, MID deletes, SET keeps, BACK cancels.
  - **The built-in network is a permanent fallback**: if a saved network is unreachable for 2
    minutes, the box also tries the one it was built with, taking turns, so a mistake can't strand it.
  - **Everything else works without WiFi** - the panel, RS485 and the battery schedule carry on
    (once the clock has been set since boot).
- **SofarRTU2TCP**: *Relay fitted* (Yes on the house box), *TCP writes* (read-only / allowed - only
  ever to 0x1200-0x1215), screen timeout, restart the box.

## Web panel
The same front panel in a browser: **http://SofarRTU2TCP.local/** (or its IP address) on the home
network - the real screen, a couple of updates a second, and buttons that work like the keys.
Keyboard: arrow keys, Enter = MID, space = SET, Escape = BACK.

**Login:** user `admin`, password = `OTA_PASSWORD` from `include/secrets.h` (or `#define
WEB_PASSWORD "..."` there).  **Plain HTTP** - fine on a home network, but **never forward port 80
to the internet** (for remote access, see CLAUDE.md: Tailscale via his Home Assistant).

**API** - for scripts or Home Assistant `rest_command`s.  Every request needs the login
(`curl -u admin:PASSWORD ...`):

| Request | What it does |
|---|---|
| `GET /api/status` | JSON: firmware, uptime, starts by cause, memory, WiFi, RS485, Modbus TCP, the CT relay, the **inverter's readings** and **battery control** (what it's asking for, why, the last reply) |
| `GET /api/battery` | Battery control in short: control on, override, action, reason, held, guard, relay, last reply |
| `POST /api/battery` | `do=schedule\|auto\|charge\|discharge\|standby\|save` with optional `watts=` - the manual override (needs control on); `relay=1\|0` - the CT relay |
| `GET /api/settings` | The box's settings |
| `POST /api/settings` | Change any of: `control`, `ctRelay`, `relayStandby`, `modbusTcpWrites`, `relayFitted` (1/0); `maxSoc`, `minSoc` (%); `floorAction` (`standby`, `auto`); `timeZone` (`UTC`, or e.g. `Europe/London`); `screenTimeoutSeconds`.  Out-of-range values are clamped as on the panel |
| `GET /api/timezones` | The time zone names `timeZone` accepts |
| `POST /api/restart` | Restart the box (not the inverter) |
| `GET /api/wifi` | Device name, network in use (`builtIn` / `saved`), connection, IP, signal, last *Connect* result |
| `GET /api/wifi/scan` | Networks in range: `ssid`, `rssi`, `open` |
| `POST /api/wifi/connect` | `ssid`, `password` (leave out to keep the current one), `deviceName` (optional) - saved only if it connects |
| `POST /api/wifi/clear` | Forget the saved network and name |
| `POST /api/update` | Install firmware: multipart upload, field `firmware`, of `.pio/build/esp32/firmware.bin` |
| `POST /api/key?k=...` | Press a key: `up`, `down`, `left`, `right`, `mid`, `set`, `back` |
| `GET /api/screen` | The screen as 1024 bytes (128x64, one bit per pixel) |

The periods themselves are set on the panel or through the Modbus TCP control registers
([docs/CONTROL.md](docs/CONTROL.md)), which is the natural route for Home Assistant: one Modbus
integration for readings, switches (control, CT relay) and numbers (limits, periods).

## Documents and tools
- [docs/REGISTERS.md](docs/REGISTERS.md) - every ME3000SP register, command and reply, scales and
  signs, where Sofar's documents disagree with real inverters, and the **never-touch list**.
- [docs/CONTROL.md](docs/CONTROL.md) - battery control, the schedule, the Modbus control registers.
- [referencematerial/](referencematerial/README.md) - Sofar's documents and other projects, with
  what each is worth.
- `tools/sofar_dump.py <box>` - read-only dump of the inverter's registers through the box (the
  survey).
- `tools/control-test/build.sh` - runs the real control code against a fake inverter through a
  simulated night, limits, the floor guard, battery save, the CT relay, overrides, refusals and
  dropouts (83 checks).
- `tools/panel-sim/build.sh` - renders the panel pictures from the real `Ui.cpp`.

## Building
1. Copy `include/secrets.h.example` to `include/secrets.h`: the WiFi network to start on (always kept
   as a fallback) and an OTA password.
2. `pio run -e esp32 -t upload` over USB the first time; afterwards over WiFi (below), or the web
   panel's firmware upload.

### Two boxes: house and garage
His dad has two ME3000SPs, so two boxes - **the same firmware on both**; what differs is set on each
box's panel once and kept in its flash:

| | House box | Garage box |
|---|---|---|
| *WiFi > Name* (then *Connect*) | `SofarHouse` | `SofarGarage` |
| *SofarRTU2TCP > Relay fitted* | Yes | No (the default) |
| Battery control, periods, limits | as wanted | as wanted |

Flash both over USB with `pio run -e esp32 -t upload`, name each one straight away (both start as
`SofarRTU2TCP`, and two boxes with one name confuse `.local` addresses), then update them over WiFi
with `pio run -e house -t upload` and `pio run -e garage -t upload`.  In Home Assistant: two Modbus
hubs, one per box.  (The old sketches differed only in their name, the relay, and which pin their
RS485 module's direction line was on.)

### Wiring
As AlphaRTU2TCP's ESP32 + RS485 module + OLED + keys, without the W5500.  `include/pins.h` is the
source of truth:

| ESP32 | To |
|---|---|
| GPIO16 (RX2) / GPIO17 (TX2) | RS485 module RO / DI (TXD / RXD on auto-direction modules) |
| GPIO33 | RS485 module DE + RE (leave unconnected on an auto-direction module) |
| GPIO21 / GPIO22 | OLED SDA / SCL (SH1106, 3.3V) |
| GPIO32, 25, 26, 27, 14 | Keys up, down, left, right, mid (switches to GND) |
| GPIO12 / GPIO15 | SET / Back (RST on the module) - switches to GND only, nothing with a pull-up |
| GPIO4 | House box only: the relay driver (high = energised = house fed from the garage, CT cut) |
| GPIO2 | On-board LED (flashes with RS485 traffic) |

RS485 A/B to the inverter's RS485 terminals (if nothing answers, swap A and B).  Power: USB or a 3.3V
buck for now - whether the ME3000SP has a usable supply isn't known yet.

Licence: GPL-3.0.  The old Sofar2mqtt is by Colin McGerty, with the 2.0 rewrite by Adam Hill and
hybrid support by Rich Platts.
