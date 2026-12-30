# SofarRTU2TCP

**A small ESP32 box that turns a Sofar battery inverter's RS485 port into Modbus TCP, with its own
front panel, web panel and a built-in battery schedule.**  Made for the **Sofar ME3000SP**, with
untested support for the HYD-ES and HYD EP/KTL hybrids.

**Status: released, 1.0.**  Running on an ME3000SP; every register it answers is documented
([docs/ME3000SP-SURVEY.md](docs/ME3000SP-SURVEY.md)).

![The front panel](docs/panel/tour.gif)

## What it does
- **Five charge and five discharge periods (time of use), run by the box itself.**  Each on or
  off, with a start and end time, a power and a target: e.g. Economy 7 - charge 00:30-07:30 at
  2000 W to 100%, then **hold** the battery full (the house runs on the cheap grid) until the
  window ends.  Times are **UTC (GMT) all year by default**, as Economy 7 meters are, so they never
  need moving for summer time; the time zone can be changed for tariffs and meters that do follow
  the clock.  The schedule runs on the box - it carries on with Home Assistant down or the WiFi off.
- **Limits and a guard**: a maximum and minimum charge the box keeps to, also in the inverter's
  own Auto mode (it holds the battery in standby at the floor rather than let it drain), and a
  *battery save* mode (charge from spare solar, never discharge).
- **Modbus TCP on port 502**: every inverter register, readable by Home Assistant or anything else
  that speaks Modbus, plus the box's own registers for battery control (charge, discharge,
  standby, auto, the periods, the limits) - so a standard Modbus client can control a Sofar,
  which otherwise needs Sofar's own non-standard "passive mode" command.
- **Front panel**: a 1.3" OLED and a 5-way key - live power flow, battery control, WiFi set-up,
  every setting.
- **Web panel**: the same screen and keys in a browser, WiFi set-up, firmware upload and a JSON API.
- **The nice extras**: over-the-air firmware updates (from PlatformIO or the browser), a live
  network log on port 23, the WiFi built in as a permanent fallback (a typo can't strand it), a
  safe mode after repeated crashes, a shared register cache (several clients cost one RS485 read),
  and gentle, self-healing RS485 handling.
- **A CT relay**\* output, for an unusual dual-inverter set-up ([the end of this page](#the-ct-relay)).

## How it fits together
```
 Sofar inverter                 SofarRTU2TCP (ESP32)                        Your network
 ─────────────                  ────────────────────                        ────────────
 485s terminal  ◄── RS485 ──►   Modbus RTU master    ◄── Modbus TCP :502 ──►  Home Assistant,
 (9600 baud,     twisted pair   + register cache                              any Modbus client
  address 1)                    + battery schedule   ◄── HTTP :80 ─────────►  web panel, JSON API
                                + front panel        ◄── TCP :23 ──────────►  live log
```
The box talks to the inverter on its RS485 port - the two-wire terminal marked **485s**.  It reads the inverter every 5 seconds for its own screen and
schedule, answers Modbus TCP clients from a 10-second cache or passes their reads on, and sends
the battery commands itself.

### Inverters
| Model | Readings | Battery control | Tested |
|---|---|---|---|
| **ME3000SP** | 0x0200 block | Sofar's 0x42 passive mode | **Yes** - every register surveyed ([docs/ME3000SP-SURVEY.md](docs/ME3000SP-SURVEY.md)) |
| HYD-ES (HYD 3000-6000 ES) | 0x0200 block; battery voltage 0.1 V, the hybrids' running states | 0x42 passive mode, up to 6000 W | Not yet - please try it and report back |
| HYD EP / KTL (Sofar's newer protocol) | 0x0404, 0x0484, 0x0604... | **None yet** (it needs register writes the box doesn't send); *Control* does nothing | Not yet - readings only |

The model is a setting on the box (*SofarRTU2TCP > Inverter*).  The hybrids' registers come from
the Sofar2mqtt projects (credits at the end) and Sofar's documents.

## Building the box

**The lightest build is two parts**: an ESP32 board and an RS485 module, on a USB charger.  A
screen and a 5-way key make it a front panel; everything they do is also on the web panel.  The
relay and capacitors in the drawings are optional extras (dashed).

### Ways to build it
![Four ways to build the box](docs/setups.svg)

1. **All in one box at the inverter**, the panel on its lid - the simplest.
2. **Box at the inverter, panel on a cable** - a small plate (say 10 x 5 cm, 3D printed) with the
   screen and keys as a nearby remote, on about 1.5 m of 11-core cable (3.3V, GND, SDA, SCL and the
   seven keys).  I2C is meant for short runs, so keep the cable away from mains wiring; if the
   screen glitches, shorten it or slow the OLED's clock (one line in `src/Display.cpp`).  The keys
   don't mind the length.
3. **All in one box away from the inverter**, on a long RS485 twisted pair - RS485 is made for
   distance, so this is two wires instead of eleven.
4. **No panel**: the two essential parts only, run from the web panel and Home Assistant.

### Parts
| Part | Needed? | Notes |
|---|---|---|
| ESP32 board: **30-pin DevKit V1** or **38-pin DevKitC-style** | **Yes** | ESP-WROOM-32.  Same firmware and GPIOs on both (`board = esp32doit-devkit-v1`) |
| **RS485 module, 3.3V** | **Yes** | MAX3485, or an auto-direction "TTL to RS485" board (TXD / RXD / VCC / GND, A+ / B-).  A 5V MAX485 board with DE/RE works too (DE+RE → GPIO33) but is less reliable at 3.3V |
| **Power: a USB charger, or a 5V supply** | **Yes** | At least 1A.  A USB charger in the USB socket, or 5V into VIN / 5V, or a buck set to 5V from a higher DC supply |
| Twisted pair | **Yes** | To the inverter's 485s terminal |
| **1.3" OLED, SH1106, I2C**, 4-pin | Panel | VCC / GND / SCL / SDA, at 3.3V |
| **5-way navigation module, 8-pin** | Panel | UP / DWN / LFT / RHT / MID / SET / RST / COM: plain switches to COM, **no VCC pin, no resistors** |
| Relay module | Optional\* | Only for the CT relay.  1-channel, 5V coil, **high-level trigger** (or an H/L jumper set to H) |
| 1000µF 10V electrolytic + 100nF ceramic | Optional | Only if the board resets as WiFi starts (*brownout* in the log).  The ESP32, RS485 module and OLED alone are usually fine without them |

### Power
**One 5V source at a time** - never USB and the VIN / 5V pin together, and never feed the 3V3 pin.
The ESP32 board's own regulator makes 3.3V for itself, the RS485 module and the OLED.  Only a relay
module, if fitted, takes 5V (from the VIN / 5V pin, which on USB power gives about 4.7V - enough).
**Without a relay nothing needs 5V wired to it**: a USB charger powers the lot.  The box draws about
0.3-0.4W.

![Power: a 5V supply into VIN / 5V, or USB](docs/power.svg)

### Wiring
Both boards use the same GPIOs (`include/pins.h`); only where the pins sit differs.  Each drawing
shows every module and wire, seen from above with USB at the bottom.  Some clones order their pins
differently - check against the printing on your board.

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
| Relay\* (optional) | IN / VCC / GND | GPIO4 (high = on) / VIN or 5V / GND |
| Capacitors (optional) | 1000µF (+) and 100nF | Across 3V3 and GND, close to the ESP32; stripe (-) to GND |

Left empty: EN, GPIO0 (BOOT), GPIO1 / 3 (USB serial), GPIO2 (the on-board LED, which flashes with
RS485 traffic), the flash pins on the 38-pin board, and the spare GPIO5, 13, 18, 19, 23, 34, 35, 36, 39.
Pin-by-pin references: [30-pin](docs/pinout-30pin.svg) · [38-pin](docs/pinout-38pin.svg).

**Notes**
- **GPIO12 and GPIO15 are strapping pins** (read at power-on): SET and Back are plain switches to
  GND, so they're safe.  Never put anything with a pull-up resistor on GPIO12 - the board won't start.
- **Don't wire the navigation module's RST to the ESP32's EN pin** - it's used as Back (GPIO15).
- **The RS485 module runs at 3.3V**: a 5V module puts 5V on GPIO16.
- **The inverter end**: A and B to the two-wire RS485 terminal marked **485s**.  If the box can't
  find the inverter (*Search ...* on the Overview), swap A and B.
- **Wire the power directly** - breadboard rails and jumpers can drop enough voltage for the ESP32
  to reset as WiFi starts.

The drawings come from `docs/make_pinouts.py`: edit its pin lists and run it if you change `pins.h`.

## Flashing
You need [PlatformIO](https://platformio.org/) (the VS Code extension, or `pip install platformio`).

1. Copy `include/secrets.h.example` to `include/secrets.h` and fill in the WiFi network to start on
   (kept as a permanent fallback) and an OTA password (also the web panel's password).
2. Plug the ESP32 in by USB and run `pio run -e esp32 -t upload`.
3. **From then on, over WiFi**: `pio run -e esp32-ota -t upload --upload-port <name>.local`, or the
   web panel's *Firmware update* (upload `.pio/build/esp32/firmware.bin`).  Changing the partition
   table is the one thing that needs USB again.

**More than one box**: one firmware for all.  Give each its own name straight away
(*SofarRTU2TCP > Name* - every box starts as `SofarRTU2TCP`, and two with one name confuse `.local`
addresses).  In Home Assistant, one Modbus hub per box.

## Setting up
1. **Wire it to the inverter** (485s, A to A, B to B) and power it.  The box finds the inverter's
   baud rate by itself; the Overview shows the battery within a few seconds.  The inverter's
   defaults (9600 baud, address 1) are what it expects (*Settings > 5. Set Communication Addr.* on
   the inverter).
2. **Name it, and pick the model and time zone** under *SofarRTU2TCP*.
3. **For battery control, put the inverter in Passive mode** on its own screen: **Settings > 12.
   Work Mode Set > 4. Set Passive Mode**.  Reading works in any mode; only the commands need it.
   Then *Battery > Control* on.  Set up the periods and limits (below).
4. **Join your WiFi** if it isn't the built-in one: *WiFi > Network*, pick it, type the password,
   *Connect*.  Nothing is saved until it has actually connected.

## The front panel
LEFT/RIGHT move between the status pages; SET opens the menu; UP/DOWN move through a menu and SET
(or RIGHT) opens an item; BACK (or LEFT) comes out.  **In a settings screen, UP/DOWN pick the field
and LEFT/RIGHT change it** (hold to go faster); SET saves, BACK cancels.  The screen turns off after
2 minutes without a key (configurable); any key wakes it, and that first press does nothing else.

| | | |
|---|---|---|
| ![Overview](docs/panel/overview.png) | ![Battery page](docs/panel/battery-page.png) | ![Menu](docs/panel/menu.png) |
| **Overview**: state, charge, battery (+ charging), grid (+ exporting), sun and load | **Battery page**: what the box is asking for and why, the inverter's reply, the clock | **Menu** |

### Battery
| | | |
|---|---|---|
| ![Battery menu](docs/panel/battery.png) | ![Charge 1](docs/panel/battery-period.png) | ![Override](docs/panel/battery-now.png) |
| Battery menu | A period: Economy 7 | Override |
| ![Limits](docs/panel/battery-limits.png) | ![Control on](docs/panel/battery-control-on.png) | ![Charge times](docs/panel/battery-charge-periods.png) |
| Limits | Turning control on | Five charge periods |

- *Control* - on or off.  **Off by default: until it's on, the box sends the inverter nothing.**
- *Override* - tell the battery what to do now, whatever the schedule says: *Off (schedule)* (the
  default - follow the periods), Auto, Charge or Discharge at a power, Standby, or Battery save.
  It stays until set back to *Off*, and is forgotten on a restart.
- *Charge times* / *Discharge times* - five of each: on/off, HH:MM-HH:MM, power, and *charge to* /
  *down to* %.
- *Limits* - max charge (100%), min charge (20%), and what happens at the min: Standby or Auto.
- *Status* - the Battery page.

### WiFi
| | | |
|---|---|---|
| ![WiFi menu](docs/panel/wifi-menu.png) | ![Networks in range](docs/panel/wifi-networks.png) | ![Password editor](docs/panel/wifi-password.png) |
| WiFi menu | Networks in range, strongest first | Typing the password |
| ![Connect confirmation](docs/panel/wifi-connect.png) | ![Joined](docs/panel/wifi-joined.png) | ![Device name editor](docs/panel/wifi-name.png) |
| Connect, with the fallback | Joined - only now saved | The device name |

*Status*, *Name* (its hostname and `<name>.local`), *Network* (scan, or type a hidden one - **2.4 GHz
only**), *Password*, *Connect* (tries for 25 seconds, else goes back), *Clear* (back to the built-in
network).  Text: UP/DOWN change the character, LEFT/RIGHT move, MID deletes, SET keeps.  **The
built-in network is a permanent fallback**, and everything but the web panel and Modbus TCP works
without WiFi - the schedule included, once the clock has been set since boot.

### SofarRTU2TCP (the box itself)
| | | |
|---|---|---|
| ![SofarRTU2TCP menu](docs/panel/device.png) | ![Inverter](docs/panel/device-inverter.png) | ![Time zone](docs/panel/device-timezone.png) |
| The box's settings | Inverter model | Time zone |

*Name*; *Inverter* (the model); *Time zone* for the schedule; *CT relay*\*; *TCP writes* (whether
Modbus TCP clients may write to the inverter's work-mode registers - off by default); *Screen off*
time; *Restart device*.

## The battery schedule
Full detail: [docs/CONTROL.md](docs/CONTROL.md).

- **Charge periods**: from the start, charge at the period's power until the battery reaches its
  target, then **hold in standby until the window ends** - the house runs on the (cheap) grid
  rather than draining the battery you've just filled.
- **Discharge periods**: discharge at the power down to the target, then hold (or go back to Auto -
  *Limits > At min*).
- **Outside every period**: the inverter's own Auto (self-use), with the guard: at the min charge
  it holds in standby while the battery would drain, and goes back to Auto when there's solar to
  store.
- **Time zone**: UTC (GMT) all year by default, as Economy 7 meters are - no twice-yearly change.
  Choose a local zone (e.g. Europe/London) for a tariff or meter that follows the clock; the periods
  then follow local time, and moving them when the clocks change is up to you.
- **Commands**: Sofar's passive-mode command (function 0x42) - charge, discharge, standby, auto -
  with its 0x49 heartbeat every 10 s.  The inverter's reply says whether it took each one (shown on
  the Battery page).  The box resends after a refusal (backing off), after a mismatch, and when the
  inverter comes back after a drop-out.
- **Limits**: nothing the box asks for charges above the max or discharges below the min.  The
  ME3000SP's own depth of discharge (80% by default) stops it at 20% regardless.

## The web panel
The same front panel in a browser: **http://SofarRTU2TCP.local/** (or its IP address) - the real
screen, a couple of updates a second, and buttons that work like the keys (keyboard: arrows, Enter =
MID, space = SET, Escape = BACK).  Below it: WiFi and device name, and **firmware update** - choose
`firmware.bin`, upload, and the box restarts into it.

| | |
|---|---|
| ![Web panel: the Battery menu](docs/web/web-battery.png) | ![Web panel: the box's settings](docs/web/web-device.png) |

**Login:** user `admin`, password = `OTA_PASSWORD` from `secrets.h` (or define `WEB_PASSWORD`
there).  **Plain HTTP - keep it on your home network, never forward it to the internet.**  For
remote access use a VPN (e.g. Tailscale via Home Assistant).

**JSON API** (every request needs the login: `curl -u admin:PASSWORD ...`):

| Request | What it does |
|---|---|
| `GET /api/status` | Firmware, uptime, starts by cause, memory, WiFi, RS485, Modbus TCP, the inverter's readings and battery control |
| `GET /api/battery` | Battery control in short: on, override, action, reason, held, guard, relay, last reply |
| `POST /api/battery` | `do=schedule\|auto\|charge\|discharge\|standby\|save` with optional `watts=` (needs control on); `relay=1\|0` |
| `GET /api/settings` | The box's settings |
| `POST /api/settings` | Any of: `control`, `ctRelay`, `relayStandby`, `modbusTcpWrites`, `relayFitted` (1/0); `model` (0 ME3000SP, 1 HYD-ES, 2 HYD EP/KTL); `maxSoc`, `minSoc`; `floorAction` (`standby`, `auto`); `timeZone`; `screenTimeoutSeconds` |
| `GET /api/timezones` | The time zone names `timeZone` accepts |
| `POST /api/restart` | Restart the box (not the inverter) |
| `GET /api/wifi`, `GET /api/wifi/scan`, `POST /api/wifi/connect`, `POST /api/wifi/clear` | WiFi set-up, as on the panel |
| `POST /api/update` | Install firmware: multipart upload, field `firmware` |
| `POST /api/key?k=...` | Press a key: `up`, `down`, `left`, `right`, `mid`, `set`, `back` |
| `GET /api/screen` | The screen: 1024 bytes, 128x64, one bit per pixel |

**The live log**: `nc <name>.local 23` (or any telnet client) shows the recent history, then
everything as it happens - every command and reply, RS485 trouble, WiFi changes.

## Home Assistant
Two files in [homeassistant/](homeassistant/):

1. **[sofarrtu2tcp.yaml](homeassistant/sofarrtu2tcp.yaml)** - a package: one Modbus hub (the box),
   the readings, the energy counters, the box's control registers, switches for battery control
   (and the CT relay), and the helpers and scripts behind the Battery tab.  Copy it into your
   packages folder (`homeassistant: packages: !include_dir_named packages` in configuration.yaml),
   **change `host:` to your box's address**, and restart.
2. **[sofar-dashboard.yaml](homeassistant/sofar-dashboard.yaml)** - a four-tab dashboard, built-in
   cards only: *Settings > Dashboards > Add dashboard > New dashboard from scratch*, open it,
   *⋮ > Edit > ⋮ > Raw configuration editor*, paste, save.

**The Energy dashboard** (*Settings > Dashboards > Energy*): grid consumption *Sofar import today*,
return to grid *Sofar export today*, solar *Sofar solar today*, battery *Sofar battery charged
today* / *discharged today*.  These are the inverter's own counters at 0.01 kWh; they reset at
midnight, which Home Assistant handles.

The dashboard has the same layout as its sister project
[AlphaRTU2TCP](https://github.com/dxoverdy/AlphaRTU2TCP)'s, so these screenshots are of that one
on an AlphaESS system - the Sofar version shows the same cards with Sofar's readings:

| | |
|---|---|
| ![Now](docs/homeassistant/1.png) | ![Today](docs/homeassistant/2.png) |
| **Now**: power flow, battery, live power, today | **Today**: power and battery over 24 hours and 7 days |
| ![Today, further down](docs/homeassistant/3.png) | ![Details](docs/homeassistant/4.png) |
| **Today**, further down: any day's power and battery, energy use, solar | **Details**: grid, solar, inverter, battery, lifetime totals |

The fourth tab, **Battery**, is Sofar's own: what the box is asking the inverter for and why, the
inverter's reply, control on/off, the override (charge, discharge, standby, auto, battery save at a
chosen power), the limits, and the ten periods with an editor.

How control works from Home Assistant: everything goes through the box's own registers (below), so
it's plain Modbus.  *Battery control* is a switch on 0xA000.  The **override** writes the power to
0xA002 and the action to 0xA001 (0 schedule, 1 auto, 2 charge, 3 discharge, 4 standby, 5 battery
save).  A **period** is five registers written at once.  Your own automations can do the same - e.g.
charge at 3000 W now:

```yaml
- action: modbus.write_register
  data: {hub: sofarrtu2tcp, slave: 1, address: 40962, value: 3000}   # 0xA002 power
- action: modbus.write_register
  data: {hub: sofarrtu2tcp, slave: 1, address: 40961, value: 2}      # 0xA001 charge
```

Moving a box between inverters?  Stop Home Assistant's Modbus polling first (`modbus.stop`,
`modbus.reload` after) - another inverter's totals look like meter resets and spoil the statistics.

## Register reference
Addresses in hex and decimal (Home Assistant wants decimal).  Function 03 unless stated; unit id 1.

### The box's own registers (0xA000-0xA051)
Answered by the box itself, even with the inverter offline: Sofar's control is a non-standard
command, so the box offers these plain registers and turns them into it.  Read with 03; write with
06 or 16.  A bad value changes nothing and gets exception 3.

| Hex | Dec | What | Values | R/W |
|---|---|---|---|---|
| 0xA000 | 40960 | Battery control | 1 on, 0 off | RW |
| 0xA001 | 40961 | Override | 0 schedule (none), 1 auto, 2 charge, 3 discharge, 4 standby, 5 battery save | RW |
| 0xA002 | 40962 | Override power | W, 0-3000 (6000 on a HYD-ES); write before 0xA001 | RW |
| 0xA003 | 40963 | Asking the inverter for | 0 nothing, 1 auto, 2 charge, 3 discharge, 4 standby | R |
| 0xA004 | 40964 | ...at | W | R |
| 0xA005 | 40965 | Why | 0 control off, 1 override, 2 a charge period, 3 a discharge period, 4 no period, 5 clock not set, 6 no readings, 7 CT relay on, 8 not for this model | R |
| 0xA006 | 40966 | The inverter's last reply | Low byte: 0 accepted, 1 not in Passive mode, 2 CRC, 3 busy, 4 invalid.  High byte bits: 0 can charge, 1 can discharge, 2 full, 3 flat.  65535 = nothing sent yet | R |
| 0xA007 | 40967 | Clock set | 1 yes | R |
| 0xA008 | 40968 | Holding at a period's target | 1 yes | R |
| 0xA009 | 40969 | The schedule's clock | HHMM, e.g. 730 = 07:30 | R |
| 0xA00A | 40970 | CT relay\* | 1 on, 0 off (exception 2 if not fitted) | RW |
| 0xA00B | 40971 | Relay on also means standby | 1 yes, 0 relay only | RW |
| 0xA00C | 40972 | Max charge | %, 20-100, at least min + 10 | RW |
| 0xA00D | 40973 | Min charge | %, 0-90, at most max - 10 | RW |
| 0xA00E | 40974 | At min | 0 standby, 1 auto | RW |
| 0xA00F | 40975 | Guard on Auto | 0 none, 1 at the floor, 2 at the ceiling, 3 battery save | R |
| 0xA010 | 40976 | Which period is running | 1-5 when 0xA005 is 2 or 3 | R |
| 0xA020-0xA024 | 40992-40996 | Charge 1 | enabled (0/1), start HHMM, end HHMM, W, charge to % | RW |
| 0xA025... 0xA038 | 40997-41016 | Charge 2-5 | five registers each: charge *n* starts at 40992 + 5(*n*-1) | RW |
| 0xA039-0xA03D | 41017-41021 | Discharge 1 | enabled, start, end, W, down to % | RW |
| 0xA03E... 0xA051 | 41022-41041 | Discharge 2-5 | discharge *n* starts at 41017 + 5(*n*-1) | RW |

Periods written here are saved in the box's flash.  Start = end means the period never runs.

### ME3000SP: the readings (0x0200-0x023F)
Signed = read as -32768..32767.  Scale = multiply by.  Example values from the survey.

| Hex | Dec | What | Type | Scale / unit | Notes |
|---|---|---|---|---|---|
| 0x0200 | 512 | Running state | U16 | | 0 waiting (also standby), 1 checking (charge), 2 charging, 3 checking (discharge), 4 discharging, 5 EPS, 6 fault, 7 permanent fault |
| 0x0201-0x0205 | 513-517 | Fault lists 1-5 | U16 | bits | 0 = no fault |
| 0x0206 | 518 | Grid voltage | U16 | 0.1 V | 2390 = 239.0 V |
| 0x0207 | 519 | Grid current | S16 | 0.01 A | |
| 0x020C | 524 | Grid frequency | U16 | 0.01 Hz | 4987 = 49.87 Hz |
| 0x020D | 525 | Battery power | S16 | x10 W | **+ charging, - discharging** |
| 0x020E | 526 | Battery voltage | U16 | **0.01 V** | 5310 = 53.10 V (Sofar's documents say 0.1 V - wrong for the ME3000SP) |
| 0x020F | 527 | Battery current | S16 | 0.01 A | + charging |
| 0x0210 | 528 | State of charge | U16 | % | |
| 0x0211 | 529 | Battery temperature | S16 | °C | |
| 0x0212 | 530 | Grid power | S16 | x10 W | **+ exporting, - importing** |
| 0x0213 | 531 | Load (house) power | U16 | x10 W | |
| 0x0214 | 532 | Inverter AC power | S16 | x10 W | + out of the inverter |
| 0x0215 | 533 | Solar power (the solar CT) | U16 | x10 W | AC-coupled PV |
| 0x0216 / 0x0217 | 534 / 535 | EPS voltage / power | U16 | 0.1 V / x10 W | |
| 0x0218-0x021B | 536-539 | Today: solar, exported, imported, load | U16 | 0.01 kWh | reset at midnight |
| 0x021C-0x0223 | 540-547 | Totals: solar, exported, imported, load | U32 (high word first) | kWh | whole kWh |
| 0x0224 / 0x0225 | 548 / 549 | Battery charged / discharged today | U16 | 0.01 kWh | |
| 0x0226-0x0229 | 550-553 | Battery charged / discharged totals | U32 | kWh | |
| 0x022A | 554 | Countdown | U16 | s | before it (re)starts working, e.g. after standby |
| 0x022B | 555 | Alarm bits | U16 | bits | bit 0 over-temperature derate, 1 over-frequency derate, 2 remote derate, 3 remote shutdown, 7 battery low |
| 0x022C | 556 | Battery cycles | U16 | | |
| 0x022D / 0x022E | 557 / 558 | Bus / LLC bus voltage | U16 | 0.1 V | |
| 0x022F | 559 | Buck current | S16 | 0.01 A | |
| 0x0230 / 0x0231 | 560 / 561 | Grid R voltage / current | U16 | 0.1 V / 0.01 A | |
| 0x0236 | 566 | "Generation current" | U16 | 0.01 A | |
| 0x0237 | 567 | Battery health (SOH) | U16 | % | |
| 0x0238 / 0x0239 | 568 / 569 | Inverter / heat-sink temperature | S16 | °C | |
| 0x023A | 570 | Grid code (country) | U16 | | 9 UK G59, 16 UK G83 |
| 0x023B / 0x023C | 571 / 572 | DC current / voltage component | S16 | mA / 0.1 V | |
| 0x023D-0x023F | 573-575 | Battery (BMS) fault lists | U16 | bits | |
| 0x0240+ | | | | | no answer - not on the ME3000SP |

**How to read them**: one block of 0x0200-0x0239 (58 registers) works; the box reads that every 5 s
and caches it, so clients can read any part cheaply.

### ME3000SP: the work-mode block (0x1200-0x120F)
Readable with 03 in reads up to 16 registers.  Writable with 16 only if *TCP writes* is on (and
untested - the box doesn't need it; it uses passive mode).

| Hex | Dec | What | Values |
|---|---|---|---|
| 0x1200 | 4608 | Work mode | 0 auto, 1 time of use, 2 timed charge/discharge, **3 passive** |
| 0x1201-0x1204 | 4609-4612 | Timed: charge start, end, discharge start, end | high byte hours, low byte minutes |
| 0x1205 / 0x1206 | 4613 / 4614 | Timed: charge / discharge power | W |
| 0x1207-0x120F | 4615-4623 | Time of use: rule number, forced-charge start, end, stop SOC %, power W, start date, end date (high byte month, low byte day), weekdays (bit 0 Monday), enabled | |
| 0x1210-0x1215 | | Passive heartbeat and commands | write-only (exception 2 on read) |

### ME3000SP: settings and information (function 04)
Grid code, protection and battery settings (0x1000-0x10BC) and the serial number and firmware
(0x2000-0x200F).  Read only - Sofar writes them with its own function 0x13, which the box never
sends.  **The ME3000SP answers 04 slowly (up to 1.1 s) and only properly from a 16-register boundary
for 16 registers**; the box takes care of that, so any 04 read through it works.  Key ones:

| Hex | Dec | What | Values |
|---|---|---|---|
| 0x1040-0x1042 | 4160-4162 | Remote on/off enable, active power %, remote switch | 0x55 on, 0x66 off |
| 0x10B0 | 4272 | Battery type | 0 Darfon, 1 Pylon, 2 Soltaro, 3 AlphaESS, 4 general |
| 0x10B1 | 4273 | Capacity | Ah |
| 0x10B3-0x10B8 | 4275-4280 | Max charge V, max charge A, over-voltage, min discharge V, max discharge A, under-voltage | 0.1 V / 0.01 A |
| 0x10B9 / 0x10BA | 4281 / 4282 | Depth of discharge / on grid | %: 80 = stops at 20% |
| 0x2001-0x2007 | 8193-8199 | Serial number | 14 ASCII characters, two per register |
| 0x2008-0x200F | 8200-8207 | Software, hardware, DSP versions | ASCII, e.g. "V2" "41" = V2.41 |

Every one, with values from a real unit: [docs/ME3000SP-SURVEY.md](docs/ME3000SP-SURVEY.md).
Sources and where they disagree: [docs/REGISTERS.md](docs/REGISTERS.md).

### HYD-ES
The ME3000SP's tables, except:

| Hex | Dec | What | Difference |
|---|---|---|---|
| 0x0200 | 512 | Running state | 0 waiting, 1 checking, 2 normal, 3 EPS, 4 fault, 5 permanent fault, 6 "normal" too (treat 2 and 6 by battery power) |
| 0x020E | 526 | Battery voltage | **0.1 V** |
| 0x0250-0x0255 | 592-597 | PV1 voltage, current, power; PV2 the same | 0.1 V, 0.01 A, x10 W |
| | | Power limit for commands | 6000 W |

### HYD EP / KTL (Sofar's newer protocol)
Readings only (function 03); scales as Sofar2mqtt has them, to be confirmed.

| Hex | Dec | What | Type | Scale |
|---|---|---|---|---|
| 0x0404 | 1028 | Running state | U16 | 0 waiting, 1 checking, 2 normal, 3 EPS, 4 fault, 5 permanent fault, 6 upgrading, 7 self-charging |
| 0x0418 / 0x041A | 1048 / 1050 | Inverter / heat-sink temperature | S16 | °C |
| 0x0484 | 1156 | Grid frequency | U16 | 0.01 Hz |
| 0x0485 | 1157 | Inverter AC power | S16 | x10 W |
| 0x0488 | 1160 | Grid power | S16 | x10 W, + exporting |
| 0x048D | 1165 | Grid voltage | U16 | 0.1 V |
| 0x04AF | 1199 | Load power | S16 | x10 W |
| 0x0584-0x0589 | 1412-1417 | PV1 V, A, W; PV2 V, A, W | U16 | 0.1 V, 0.01 A, x10 W |
| 0x05C4 | 1476 | Total PV power | U16 | x100 W (read on its own) |
| 0x0604-0x0608 | 1540-1544 | Battery 1: voltage, current, power, temperature, SOC | | 0.1 V, 0.01 A (S16), x10 W (S16, + charging), °C, % |
| 0x0609 / 0x060A | 1545 / 1546 | Battery 1 health, cycles | U16 | %, count |
| 0x060B-0x0611 | 1547-1553 | Battery 2, the same | | |
| 0x0667-0x0669 | 1639-1641 | All batteries: power, average SOC, average health | | x100 W, %, % |
| 0x0684-0x069B | 1668-1691 | Energy, U32 pairs: PV, load, import, export, charged, discharged - each today then total | U32 | today 0.01 kWh, total 0.1 kWh |
| 0x1110 | 4368 | Work mode | U16 | |

### Sofar's passive-mode commands (sent by the box only)
Not passed through from Modbus TCP - use the box's registers above.

| Frame | What |
|---|---|
| `01 42 01 00 55 55 87 56` | Standby |
| `01 42 01 02 07 D0 DA 55` | Charge 2000 W (`01 42 01 02 <W hi> <W lo> <CRC>`) |
| `01 42 01 01 0B B8 2E BB` | Discharge 3000 W |
| `01 42 01 03 55 55 77 56` | Auto |
| `01 49 22 01 22 02 1E DD` | Heartbeat (every 10 s while control is on) |

Reply: `01 42 02 <flags> <result> <CRC>` - result 0 accepted, 1 not in Passive mode, 3 busy, 4
invalid; flags as 0xA006 above.

## Documents and tools
- [docs/ME3000SP-SURVEY.md](docs/ME3000SP-SURVEY.md) - every register a real ME3000SP answers.
- [docs/REGISTERS.md](docs/REGISTERS.md) - registers and commands from every source, scales, signs,
  and the **never-touch list** (factory reset, grid settings and the like).
- [docs/CONTROL.md](docs/CONTROL.md) - battery control in full.
- `tools/sofar_dump.py <box>` - a read-only dump of the inverter's registers through the box.
- `tools/control-test/build.sh` - runs the real control code against a simulated inverter (94 checks).
- `tools/panel-sim/build.sh` - renders the panel pictures from the real `Ui.cpp`.
- [SHARED.md](SHARED.md) - code shared with [AlphaRTU2TCP](https://github.com/dxoverdy/AlphaRTU2TCP),
  the same box for AlphaESS inverters.

## The CT relay
\* **Only for an unusual set-up: two inverters, one house.**  It was built for a site with two
AC-coupled battery inverters, where the house can be switched to run from the other inverter's
system.  When that happens, two inverters both watching the same load would fight each other -
each trying to cover the other's output, round and round.  The relay cuts this inverter's CT (the
clamp that tells it what the house is using) and, optionally, puts its battery in standby, so only
one inverter is in charge.

- Wiring: a 5V relay module with a high-level trigger on GPIO4; its contacts switch the CT.
- **On** = GPIO4 high = relay clicked: CT cut (+ battery standby).  **Off** = low: normal.
- Set up under *SofarRTU2TCP > CT relay* (*Fitted*, then *Relay* and *On also: standby / nothing*);
  switch it from the panel, `POST /api/battery relay=1|0`, or Modbus register 0xA00A (a switch in
  Home Assistant).  Its state is kept over a restart.  Not fitted, the pin stays low and every way of
  switching it is refused.

## Licence and credits
**SofarRTU2TCP is free for any non-commercial use** - your own home, a friend's, a club, a school,
research - under the [PolyForm Noncommercial License 1.0.0](LICENSE.md): use it, change it, share it.
**Selling it, or devices built on it, is not allowed** without permission.  It's written for the
community, not for anyone's profit.  (Strictly, a licence with that limit is "source-available"
rather than "open source" in the formal sense.)  The old sketches in [legacy/](legacy/) stay under
the GPL v3, as they build on Colin's work.

**With thanks to** Colin McGerty, whose [Sofar2mqtt](https://github.com/cmcgerty/Sofar2mqtt) (with
the 2.0 rewrite by Adam Hill and hybrid support by Rich Platts) first opened up the ME3000SP's
RS485 port and inspired this.  SofarRTU2TCP is a complete rewrite and shares none of its code.
Also Stuart Pittaway's ESPHome configuration and the other projects listed in
[referencematerial/](referencematerial/README.md), and Sofar's own protocol documents.
