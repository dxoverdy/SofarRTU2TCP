# Sofar ME3000SP: registers, commands and what's safe

What the box reads, what it sends, and what it must never send, checked against every Sofar
document and project found (listed in [referencematerial/](../referencematerial/README.md)).
**Surveyed on a real ME3000SP 2026-12-30**: [ME3000SP-SURVEY.md](ME3000SP-SURVEY.md) has every
register it answers and what it settles (battery voltage 0.01 V, the 0x1200 block exists, Passive
mode set, the function 04 quirks).

Sources, shortened below:
- **2017**: Sofar's "ModBus-RTU Communication Protocol" 2017-11-27 (English, the ME3000SP's own readings).
- **Passive**: Sofar's "ME3000SP Passive mode protocol" (4 pages, with example frames).
- **Hybrid**: Sofar's "Hybrid inverter ModBus-RTU protocol" (the full storage/hybrid protocol, machine-translated).
- **v1.04**: Sofar's "SofarHYD ES ME3000SP Modbus Protocol" v1.04 (2019), preview text only.
- **Real**: configurations used on real ME3000SPs: an owner's old Node-RED flows, Stuart Pittaway's
  ESPHome package, the jingo.uk ESPHome notes.

## The link
RS485, Modbus RTU, **9600 baud**, 8 data bits, no parity, 1 stop bit (all sources).  Address 1-63,
default **1** (inverter menu: Settings > 5. Set Communication Addr.).  Address **0x88 is broadcast**:
every Sofar on the bus obeys and none replies - the box never uses it.

## Function codes

| Code | What | Box |
|---|---|---|
| 0x03 | Read the readings (0x0200-0x02FF), the work-mode block (0x1200-), maybe information | **Reads** (snapshot, Modbus TCP) |
| 0x04 | Read settings (0x1000-0x10FF) and information (0x2000-0x200F).  **ME3000SP: slow (to 1.1 s), only 16 registers from a 16-register boundary** (survey) | Passes reads through from Modbus TCP, made as aligned 16-register blocks |
| 0x10 | Write multiple: only for the 0x1200 work-mode block (Hybrid section 2.24) | Passes through only 0x1200-0x1215, only with *TCP writes* on (off by default) |
| 0x06 | Write single: not in any Sofar document | Sent as 0x10 (as AlphaRTU2TCP) |
| **0x42** | **Passive mode command** (below) | **Sends** (battery control) - never passed through from Modbus TCP |
| **0x49** | **Passive mode heartbeat** (below) | **Sends** every 10 s while control is on |
| 0x13 | Write settings 0x1000-0x10FF (grid, safety, battery) | **Never** |
| 0x21 | Write manufacturing information (serial...) | **Never** |
| 0x07, 0x08 | Calibration / maintenance ("hidden from the user") | **Never** |
| 0x01 | Remote on/off, power limit, power factor (broadcast 0x88, register 0x0142: 0x55 on / **0x66 off**) | **Never** |
| 0x02 | Set the clock (broadcast 0x88, register 0x5000, BCD) | Not used |
| **0x30** | **Factory reset** | **Never** |
| 0x31 / 0x33 | Clear today's / total energy | **Never** |
| 0x32 | Restore the country's grid-code defaults | **Never** |
| 0x34 | Clear the event log | **Never** |
| 0x35-0x38 | Alarm relay control word read/write | **Never** (writes) |
| 0x41 | EPS (emergency power) enable 0x55 / disable 0xAA | **Never** without asking |
| 0x45 / 0x46 | Factory test flags read / write | **Never** (writes) |
| 0x50 / 0x51 / 0x61 | EEPROM history read / **write**, SD card read | **Never** (writes) |
| 0x10 (as "read time") | The Hybrid document also lists 0x10 for reading the clock (0x8000) - a clash with write-multiple | Not used |

The Modbus TCP gateway passes only 03, 04, 06 and 16 to the inverter - every other function code is
refused before it reaches RS485 - and writes only to 0x1200-0x1215 (`config.h`).

## Readings (function 0x03)

The box reads 0x0200-0x0239 in one request every 5 s (or four short reads if the inverter won't
answer the long one).  Signs: **battery + = charging**, **grid + = exporting**.

| Reg | What | Type | Unit | Sources / notes |
|---|---|---|---|---|
| 0x0200 | Running state | U16 | list below | All agree.  The health-check register. |
| 0x0201-0x0205 | Fault lists 1-5 (10 bytes of fault bits, ID01-ID80) | U16 | bits | All agree.  0 = no fault.  Bit meanings in 2017 / Hybrid. |
| 0x0206 | Grid voltage | U16 | 0.1 V | All agree. |
| 0x0207 | Grid current | S16 | 0.01 A | All agree. |
| 0x0208-0x020B | Grid B/C phase V, A (2017) / reserved (Hybrid) | | | Single phase: unused. |
| 0x020C | Grid frequency | U16 | 0.01 Hz | All agree. |
| 0x020D | Battery power | S16 | **0.01 kW (x10 W)**, + charging | All agree, including an owner's Node-RED flow. |
| 0x020E | Battery voltage | U16 | **0.01 V** | **Documents say 0.1 V; every real ME3000SP config uses 0.01 V** (Node-RED /100 -> "49.4 V"; ESPHome x0.01; jingo x0.01).  The box uses 0.01 V. |
| 0x020F | Battery current | S16 | 0.01 A, + charging | All agree. |
| 0x0210 | State of charge | U16 | % | All agree.  **Stops at 99%** when full (an owner's flow: "SOFAR doesn't seem to report more than 99%"). |
| 0x0211 | Battery temperature | S16 | 1 °C | |
| 0x0212 | Grid power | S16 | 0.01 kW, + exporting | All agree (Node-RED: positive = exporting). |
| 0x0213 | Load (house) power | U16 | 0.01 kW | All agree. |
| 0x0214 | Inverter AC power | S16 | 0.01 kW, + out of the inverter | Not read by the old sketch. |
| 0x0215 | Solar power (the solar CT, AC-coupled PV) | U16 | 0.01 kW | All agree. |
| 0x0216 / 0x0217 | EPS voltage / power | U16 | 0.1 V / 0.01 kW | |
| 0x0218 | Solar today | U16 | 0.01 kWh | All agree. |
| 0x0219 / 0x021A | Exported / imported today | U16 | 0.01 kWh | All agree. |
| 0x021B | Load today | U16 | 0.01 kWh | All agree. |
| 0x021C-0x0223 | Totals: solar, export, import, load (hi, lo pairs) | U16 x2 | 1 kWh | 2017 calls the halves "High-Byte / Low-Byte"; they are high and low words. |
| 0x0224 / 0x0225 | Battery charged / discharged today | U16 | 0.01 kWh | Hybrid: "V1.20 and later"; 2017: reserved.  ESPHome and jingo read them. |
| 0x0226-0x0229 | Battery charged / discharged totals (hi, lo) | U16 x2 | 1 kWh | V1.20 and later. |
| 0x022A | Countdown | U16 | s | Time before the inverter (re)starts working, e.g. after standby. |
| 0x022B | Inverter alarm bits | U16 | bits | ID81 over-temperature derate, ID82 over-frequency derate, ID83 remote derate, **ID84 shut down by remote control**, ID85 battery low. |
| 0x022C | Battery cycles | U16 | | All agree. |
| 0x022D-0x022F | Bus voltage, LLC bus voltage, buck current | U16 | 0.1 V / 0.1 V / 0.01 A | 2017 gives the bus voltage "0.01 A" (a typo). |
| 0x0230-0x0235 | Grid R/S/T voltage, current | U16 | 0.1 V / 0.01 A | Hybrid: only R; rest reserved. |
| 0x0236 | "Generation current" (2017) / reserved (Hybrid) | U16 | 0.01 A | The old sketch's "solarPVAmps" (Node-RED /100). |
| 0x0237 | Battery health (SOH) | U16 | % | Hybrid; 2017 says "battery power, reserved". |
| 0x0238 / 0x0239 | Inverter / heat-sink temperature | S16 | 1 °C | All agree. |
| 0x023A | Country (grid code) | U16 | list | 09 UK G59, 16 UK G83... |
| 0x023B / 0x023C | DC current / voltage component | S16 | 1 mA / 0.1 V | |
| 0x023D-0x0241 | Battery (BMS) fault lists | U16 | bits | |
| 0x0242 | Comms board messages (RTC fault, EEPROM...) | U16 | bits | |
| 0x0243-0x0245 | Generation time today (min), total (h, hi/lo) | U16 | | |
| 0x0250-0x0255 | PV1/PV2 voltage, current, power | | | Hybrids only - the ME3000SP has no PV input. |

**Running state (0x0200) on the ME3000SP** (2017; the old Node-RED flows; ESPHome): 0 waiting
(also standby), 1 checking charge, 2 charging, 3 checking discharge, 4 discharging, 5 EPS, 6 fault,
7 permanent fault.  The Hybrid document's list (0 wait, 1 check, 2 normal, 3 EPS, 4 fault, 5
permanent) is the hybrids' - the old sketch had both.

## Settings (function 0x04 to read; Sofar writes them with 0x13 - the box never does)

| Regs | What |
|---|---|
| 0x1000-0x1007 | Grid connection waits, ramp rates, pre-connection voltage/frequency limits |
| 0x1010-0x1035 | Grid voltage, frequency and DC-injection protection: enables, trip levels and times |
| **0x1040-0x1042** | **Remote power on/off enable, active power %, remote switch (0x55 on, 0x66 off)** |
| 0x1050-0x108C | Frequency derating, reactive power, low-voltage ride-through |
| 0x10A0-0x10A4 | Islanding, RCD (GFCI), insulation-resistance protection enables |
| 0x10B0-0x10BC | Battery: type (0 Darfon, 1 Pylon, 2 Soltaro, 3 AlphaESS, 4 general), capacity Ah, max charge V/A, over-voltage, min discharge V, max discharge A, under-voltage, **depth of discharge**, grid DOD |
| 0x3000-0x302F (fn 07) | Calibration coefficients |
| **0x3100 (fn 07)** | **Factory mode** (bit 6 clears calibration) |

Reading these is harmless and is part of the survey.  **Writing any of them is on the never-touch
list** (below).

## Information
0x2000 product code, 0x2001-0x2007 serial number (14 ASCII characters, "S" + type + region ...),
0x2008-0x2009 software version ("V100" = 1.00), 0x200A-0x200B hardware version, then DSP versions.
2017 lists them under function 04; jingo.uk reads the serial with 04; mimikm with 03.  The survey
tries both.  (The box doesn't read the serial yet.)

## The work-mode block 0x1200-0x1215 (function 03 to read, 16 to write) - **unconfirmed on an ME3000SP**

Only the Hybrid document has it.  rjpearce's tool uses 0x1200 for "HYD-ES and ME3000-SP" but was
only tested on an HYD-EP; mimikm says the ME3000SP has none of it.  If an ME3000SP answers a
read of 0x1200, these become possible - all **without** 0x42:

| Reg | What |
|---|---|
| 0x1200 | Work mode: 0 auto (self-use), 1 time of use, 2 timed charge/discharge, 3 passive |
| 0x1201-0x1206 | Timed mode: charge start, end, discharge start, end (hi byte hours, lo byte minutes), charge W, discharge W |
| 0x1207-0x120F | Time of use rules: rule number, forced-charge start/end, **stop-charging SOC**, power, date range, weekdays, enable |
| 0x1211 | Passive heartbeat (write 0x5555; standby after 60 s without it) |
| 0x1212-0x1215 | Passive standby (0x5555), discharge W, charge W, **auto with a grid target** (-10000..10000 W) |

Worth knowing even if it exists: the inverter's own timed/TOU mode would run the Economy 7 charge
with the box switched off.  It probably writes EEPROM, so it isn't something to rewrite every few
seconds.

## Passive mode (function 0x42) and the heartbeat (0x49)

**Before any of it works**, the inverter must be in Passive mode on its own screen:
**Settings > 12. Work Mode Set > 4. Set Passive Mode** (and back: 12 > 1. Set Auto Mode).  Reading
works in any mode; only commands need it.

Request: `id, 0x42, command (2 bytes), value (2 bytes), CRC`:

| Command | Value | Effect |
|---|---|---|
| 0x0100 | 0x5555 | **Standby**: the battery neither charges nor discharges |
| 0x0101 | 0-3000 W | **Discharge** at that power |
| 0x0102 | 0-3000 W | **Charge** at that power |
| 0x0103 | 0x5555 (= 0 W) | **Auto**: self-use, balancing the grid to 0 W.  From firmware V1.40 the value is a signed grid target (+ discharge to export, - charge from the grid); 0x5555 still means 0 W, so the box always sends 0x5555.  (Sofar2mqtt sent 0.) |

**Reply** (Passive, Hybrid; greentangerine and the old sketch read it the same way):
`id, 0x42, 0x02 (byte count), status high byte, status low byte, CRC`.

| Low byte | Meaning |
|---|---|
| 0 | Accepted |
| 1 | **Invalid mode: the inverter isn't in Passive mode** |
| 2 | CRC failed |
| 3 | Busy - the command is taken, but the battery can't do it now (see the flags) |
| 4 | Invalid value |

| High byte bit | Meaning |
|---|---|
| 0 | Charging allowed |
| 1 | Discharging allowed |
| 2 | **Battery full** - charging prohibited |
| 3 | **Battery flat** - discharging prohibited |

So **yes, the inverter says whether it took a command** - unlike the old Node-RED flow's "send and
watch", the box knows at once, and checks the running state afterwards too.

**Heartbeat**: `01 49 22 01 22 02 1E DD` (register 0x2201, value 0x2202), answered like 0x42.
Sofar: *"the slave loses the heartbeat signal for 1 minute and then goes into standby mode.  It is
recommended to send a heartbeat signal every 1 to 10 seconds."*  Stuart Pittaway's ESPHome stopped
sending it and says ordinary reads are enough; the box sends it every 10 s anyway (cheap, and what
Sofar asks for).  Either way: **in Passive mode, if the box stops, the inverter should end up in
standby** - the battery idles, the house runs from the grid.  Safe, but no self-use until the box is
back.  See [CONTROL.md](CONTROL.md).

Also from Sofar: going from standby to working, the power ramps up slowly (grid rules), and the
countdown (0x022A) restarts each time it goes back to standby - so don't flip it in and out of
standby needlessly.

Example frames from the Passive document, all verified against the Modbus CRC the box uses:

| Frame | What |
|---|---|
| `01 42 01 00 55 55 87 56` | Standby |
| `01 42 01 02 07 D0 DA 55` | Charge 2000 W |
| `01 42 01 02 0B B8 DE BB` | Charge 3000 W |
| `01 42 01 01 0B B8 2E BB` | Discharge 3000 W |
| `01 42 01 03 55 55 77 56` | Auto (computed) |
| `01 49 22 01 22 02 1E DD` | Heartbeat |
| `88 49 22 01 22 02 01 84` | Broadcast heartbeat - not used |

Through a Modbus TCP gateway: a gateway in "Modbus TCP conversion" mode drops 0x42 (mimikm) - the
reason the box makes the commands itself and offers plain registers (CONTROL.md) instead.

## Never touch (ask the owner first, every time)
- **Function codes** 0x30 (factory reset), 0x31-0x34 (clear energy / grid code / event log), 0x01
  (remote on/off, power limit), 0x13 (settings), 0x21 (manufacturing), 0x07/0x08 (calibration,
  maintenance), 0x36/0x38/0x46/0x51 (relay, test flags, EEPROM writes), 0x41 (EPS), anything to the
  **broadcast address 0x88**.
- **Registers**: 0x1000-0x10A4 (grid code and protection), 0x1040-0x1042 (remote on/off), 0x10B0-0x10BC
  (battery type, voltages, currents, depth of discharge), 0x2000-0x21FF, 0x3000-0x3101 (calibration,
  factory mode), the Modbus address and baud rate (set on the inverter's screen).
- Nothing in Sofar's documents restarts the inverter on its own; the remote-off (function 0x01 /
  0x1042 = 0x66) is the closest, and it's on this list.

The box enforces most of this by construction: it sends only 03, 04, 0x42 and 0x49 itself, and the
Modbus TCP gateway passes only 03/04 reads and 06/16 writes to 0x1200-0x1215 (off by default).

## The survey: what it set out to confirm (done: ME3000SP-SURVEY.md)
Run `python3 tools/sofar_dump.py <box>` (functions 03 and 04 only) with the box on his inverter, and
note the battery's charge, power and the time.  Then check:

1. **Scales and signs** against his own screen: battery voltage (0.01 V?), battery power and grid
   power signs while charging/discharging/exporting, solar and load.
2. **The long read**: the log says whether one 58-register read of 0x0200 works or it fell back to
   short reads.
3. **0x1200**: answered (the work-mode block exists) or exception 2 (it doesn't).
4. **The serial number**: 0x2001 with 03, or with 04.
5. **Firmware version** (0x2008, or his inverter's screen): V1.40 or later means Auto can take a
   grid target.
6. **The 0x42 reply**, with his OK (it's a write): put the inverter in Passive mode, turn Battery
   control on, check the panel's Battery page says "OK" and the inverter does what was asked; then a
   short manual Charge and Standby.  The log (port 23) records every command and reply.
7. **The heartbeat**: does the inverter go to standby a minute after the box stops?  (Unplug the
   box's RS485 for 2 minutes in daytime and watch the inverter's screen.)
8. Leave it running a week: RS485 errors in the log (the 7-day hang Stuart saw)?

## Other Sofar models (untested here)
From Igor Ybema's Sofar2mqtt fork (`.Sofar2mqttYgor/`, git-ignored reference), chosen on the panel
under *SofarRTU2TCP > Inverter* (`src/Sofar.h`):

- **HYD-ES**: the same 0x0200 block and the same 0x42 / 0x49 passive commands, but battery voltage
  (0x020E) is **0.1 V** and 0x0200 is the hybrids' list: 0 waiting, 1 checking, 2 normal, 3 EPS,
  4 fault, 5 permanent fault.  "Normal" says nothing about the battery, so the box reads its power:
  over +50 W charging, under -50 W discharging, else idle (standby).  PV1/PV2 at 0x0250-0x0255.
- **HYD EP / KTL** (Sofar's newer protocol): readings at 0x0404 (state, as above plus 6 upgrading,
  7 self-charging; temperatures 0x0418/0x041A), 0x0484-0x04AF (grid: Hz, inverter W, grid W at
  0x0488, V at 0x048D, load W at 0x04AF, all x10 W), 0x05C4 (PV total, x100 W, read on its own),
  0x0604- (battery 1: V 0.1, A 0.01, W x10, temperature, SOC; battery 2 at 0x060B-), 0x068C- (energy,
  32-bit, 0.01 kWh today).  **No 0x42**: work mode is 0x1110 and passive power is written as three
  32-bit values at 0x1187 (desired, min, max) - unfinished in Igor's code ("need to be finished and
  checked"), so the box sends none of it and battery control reports 8 (not for this model).
- Signs as the ME3000SP in Igor's code (battery + charging, grid + exporting); to be confirmed by
  whoever tries one.
