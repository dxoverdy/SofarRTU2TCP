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
- **Battery control** ([docs/CONTROL.md](docs/CONTROL.md)): five charge and five discharge periods,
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
- **CT relay** (the old sketch's `set/relay/high|low`), if fitted: high cuts the inverter's CT (e.g.
  while its load is fed from another supply) and puts the battery in standby so it doesn't fight
  that supply; low is normal.  From the panel, the web API (`/api/battery relay=1`) or Modbus TCP
  (register 0xA00A, so Home Assistant's Modbus integration can switch it).  Kept over a restart.
  *SofarRTU2TCP > Relay fitted* turns it on for a box; without it the pin stays low.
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
  (Schedule, Auto, Charge, Discharge, Standby, Battery save); *Charge times* / *Discharge times* - five each (Charge 1-5, Discharge 1-5): on/off,
  HH:MM-HH:MM, power, charge to / down to %; *Limits* - max charge (100%), min charge (20%, the inverter's own floor), and at
  the min: Standby or Auto; *Relay* - *Low: CT on* / *High: CT cut*, and whether high also puts the
  battery in standby (if fitted); *Status*.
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
- **SofarRTU2TCP**: *Name* (the device name, as *WiFi > Name*), *Relay fitted*, *TCP writes* (read-only / allowed - only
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
  dropouts, all five periods (90 checks).
- `tools/panel-sim/build.sh` - renders the panel pictures from the real `Ui.cpp`.

## Building
1. Copy `include/secrets.h.example` to `include/secrets.h`: the WiFi network to start on (always kept
   as a fallback) and an OTA password.
2. `pio run -e esp32 -t upload` over USB the first time; afterwards over WiFi (below), or the web
   panel's firmware upload.

### More than one box
One firmware for every box: flash it the same way, then on each box's panel give it its own name
(*SofarRTU2TCP > Name* - straight away, as every box starts as `SofarRTU2TCP` and two with one name
confuse `.local` addresses) and set *Relay fitted* on the one with the relay.  Both are kept in the
box's flash.  Update each over WiFi with
`pio run -e esp32-ota -t upload --upload-port <name>.local`.  In Home Assistant: one Modbus hub per box.

## Building the box

### Parts
| Part | Notes |
|---|---|
| ESP32 board: **30-pin DevKit V1** or **38-pin DevKitC-style** | ESP-WROOM-32.  Same firmware and GPIOs on both (`board = esp32doit-devkit-v1`) |
| **RS485 module, 3.3V** | MAX3485, or an auto-direction "TTL to RS485" board (TXD / RXD / VCC / GND, A+ / B-).  A 5V MAX485 board with DE/RE works too (DE+RE → GPIO33) but is less reliable at 3.3V - the old Sofar2mqtt's notes say the same |
| **1.3" OLED, SH1106, I2C**, 4-pin | VCC / GND / SCL / SDA, at 3.3V |
| **5-way navigation module, 8-pin** | UP / DWN / LFT / RHT / MID / SET / RST / COM: plain switches to COM, **no VCC pin, no resistors** |
| **Relay module** - only for a box that switches a CT | 1-channel, 5V coil, **high-level trigger** (or an H/L jumper set to H), COM / NO / NC contacts |
| 1000µF 10V electrolytic + 100nF ceramic | Across 3V3 and GND, close to the ESP32: rides out WiFi's current bursts |
| **5V supply, at least 1A** | A plug-in 5V PSU into VIN / 5V, or a USB charger into the USB socket (as the old box), or a buck set to 5V from a higher DC supply |
| Twisted pair | To the inverter's 485s terminal |

### Power
**One 5V source at a time** - never USB and the VIN / 5V pin together, and never feed the 3V3 pin.
The ESP32 board's own regulator makes 3.3V for itself, the RS485 module and the OLED; the relay
module runs on the 5V.  The box draws about 0.3-0.4W, plus about 0.4W while a relay is energised.
Whether the ME3000SP has a usable 5V or 12V supply isn't known yet - a plug-in supply for now.

![Power: a 5V supply into VIN / 5V, or USB](docs/power.svg)

### Wiring
Both boards use the same GPIOs (`include/pins.h`); only where the pins sit differs.  Each drawing
shows every module and every wire, seen from above with USB at the bottom.  Some clones order their
pins differently - check against the printing on your board.

**30-pin ESP32 DevKit V1**

![Complete wiring, 30-pin DevKit V1](docs/wiring-30pin.svg)

**38-pin DevKitC-style board**

![Complete wiring, 38-pin DevKitC-style board](docs/wiring-38pin.svg)

| Module | Module pin | ESP32 |
|---|---|---|
| RS485 | TXD / RXD (auto-direction boards; RO / DI on MAX485) | GPIO16 (RX2) / GPIO17 (TX2) |
| | DE + RE (MAX485 boards only) | GPIO33 |
| | VCC / GND | 3V3 / GND |
| | A+ / B- | The inverter's **485s** terminal, A / B |
| OLED | SCL / SDA | GPIO22 / GPIO21 |
| | VCC / GND | 3V3 / GND |
| Navigation | UP / DWN / LFT / RHT / MID | GPIO32 / 25 / 26 / 27 / 14 |
| | SET / RST (used as Back) | GPIO12 / GPIO15 |
| | COM | GND |
| Relay (if fitted) | IN | GPIO4 |
| | VCC / GND | VIN (30-pin) or 5V (38-pin) / GND |
| | COM / NO / NC | The CT and changeover wiring, as on the old box |
| 5V supply | + / - | VIN (30-pin) or 5V (38-pin) / GND - or USB instead |
| Capacitors | 1000µF (+) and 100nF | Across 3V3 and GND, close to the ESP32; stripe (-) to GND |

Left empty: EN, GPIO0 (BOOT), GPIO1 / 3 (USB serial), GPIO2 (the on-board LED, which the firmware
flashes with RS485 traffic), the flash pins on the 38-pin board (SD0-SD3, CMD, CLK), and the spare
GPIO5, 13, 18, 19, 23 (AlphaRTU2TCP's W5500 pins), 34, 35, 36, 39 (input only).

**Pin-by-pin references:** [30-pin pinout](docs/pinout-30pin.svg) · [38-pin pinout](docs/pinout-38pin.svg).

**Notes**
- **GPIO12 and GPIO15 are strapping pins** (read at power-on): SET and Back are plain switches to
  GND, so they're safe.  Never put anything with a pull-up resistor on GPIO12 - the board won't start.
- **Don't wire the navigation module's RST to the ESP32's EN pin** - it's used as Back (GPIO15).
- **The RS485 module runs at 3.3V**: a 5V module puts 5V on GPIO16.  An auto-direction module needs
  no DE/RE wire; GPIO33 is driven anyway and can be left unconnected.
- **The inverter end**: A and B to the ME3000SP's two-wire RS485 terminal marked **485s** (the old
  Sofar2mqtt's connection).  If the box can't find the inverter (*Search ...* on the Overview), swap
  A and B.  9600 baud, address 1 - the inverter's defaults (*Settings > 5. Set Communication Addr.*).
- **The relay** is driven high to energise (`PIN_CT_RELAY`, active high, as the old sketch), so the
  module must trigger on a high input.  The firmware sets GPIO4 straight after power-on, before
  WiFi, from the saved state.  Only on a box with *SofarRTU2TCP > Relay fitted*; otherwise leave
  GPIO4 empty (the firmware holds it low).
- **Capacitors**: the 1000µF is polarised - stripe (-) to GND.  Fit both right at the ESP32's 3V3
  and GND pins.
- **Wire the power directly**: short, solid connections from the supply to the board.  On
  AlphaRTU2TCP, breadboard rails and jumpers lost enough voltage for the ESP32 to reset as WiFi
  started (*brownout* in the log).

The drawings are generated by `docs/make_pinouts.py` (AlphaRTU2TCP's, adapted): edit its pin lists
and run `python3 docs/make_pinouts.py` if you change `include/pins.h`.  It warns about any wire that
ends on another without a joint dot.

Licence: GPL-3.0.  The old Sofar2mqtt is by Colin McGerty, with the 2.0 rewrite by Adam Hill and
hybrid support by Rich Platts.
