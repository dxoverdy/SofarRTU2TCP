# Battery control and the Economy 7 schedule

The box can run the ME3000SP's battery itself: two charge periods and two discharge periods, each on
or off, with no Home Assistant or Node-RED needed.  **Times are UTC (GMT all year)** by default, as
Economy 7 meters are: 00:30-07:30 means 01:30-08:30 on the clock in summer, with no twice-yearly
shift (the old Node-RED flow had to be moved by hand).  For a tariff that follows the clocks, set the
time zone to `Europe/London` (`POST /api/settings timeZone=Europe/London`).  The Battery page shows
the schedule's time with its zone ("00:30 UTC").  The inverter's own clock isn't used or touched.  Home Assistant
can still see and change everything through Modbus TCP.  Code: `src/Control.cpp`; registers and
commands: [REGISTERS.md](REGISTERS.md).

**Off by default.**  Nothing is sent to the inverter until *Battery > Control* is turned on.

## Before turning it on
1. On the inverter's own screen: **Settings > 12. Work Mode Set > 4. Set Passive Mode.**  In Passive
   mode the inverter does only what it's told.  (Back to normal: 12 > 1. Set Auto Mode.)
2. On the box: **Menu > Battery > Control > On**.  The *Battery* status page (RIGHT from Overview)
   then shows what it's asking for, why, and the inverter's reply - "OK +chg +dis", or **"Not Passive
   mode!"** if step 1 was missed.

### If the box stops
In Passive mode the box is the inverter's brain all day, not just overnight: outside the periods it
asks for **Auto** (the inverter's normal self-use), and it sends a heartbeat every 10 s.  Sofar says
an inverter that hears no heartbeat for a minute goes to **standby**: the battery stops and the house
runs from the grid (and the sun) until the box is back.

**That's how his current Sofar2mqtt fails too** - it sends the same heartbeat, every 9 s, so if the
ESP8266 dies the inverter should drop to standby the same way.  (Not yet seen on his inverter; one
ESPHome project says its inverter carried on without heartbeats - the survey will show which.)  The
box is better in one way: the old schedule lived in Node-RED, so if Home Assistant was down at
07:25 the inverter stayed in standby or charging all day; the box runs the schedule itself.
Decision (Dan, 2026-12-21): **no fallback to the inverter's own Time of use mode.**

## What it does

Every 10 seconds it works out what to ask for:

| Situation | Asks for |
|---|---|
| Control off | nothing (no commands, no heartbeat) |
| A manual override (*Battery > Now*, Modbus 0xA001 or `/api/battery`) | that, within the limits |
| The clock hasn't been set since boot (no NTP yet) | Auto |
| In a **charge** period, below its target (and below *Max charge*) | **Charge** at the period's power |
| In a charge period, target reached (or the inverter says the battery is full) | **Standby until the period ends** - the house runs from the cheap grid, the battery stays full.  Charging resumes only if the charge falls 3% below the target. |
| In a **discharge** period, above its floor (and above *Min charge*) | **Discharge** at the period's power |
| In a discharge period, down to its floor (or the inverter says flat) | *At min*: **Standby** until the period ends (default), or **Auto** with the floor guard |
| The **CT relay** high (*High also: standby*) | **Standby** - as the old house sketch.  Periods still win, as the old Node-RED flow did. |
| Otherwise | **Auto**, with the floor guard |

### Limits: max and min charge
The ME3000SP keeps no charge ceiling the box can use (its own depth of discharge is set on its
screen; the survey reads it at 0x10B9), so the box keeps two of its own, in flash, set under
*Battery > Limits* (or Modbus 0xA00C / 0xA00D, or `/api/settings`):

- **Max charge, default 100%**: no charge the box asks for goes above it (a period's own target is
  capped by it).
- **Min charge, default 10%**: nothing the box asks for discharges below it - and that includes
  Auto (the guard, below).
- *At min*: what a discharge period does when it reaches the floor - **Standby** (hold there until
  the period ends; the default) or **Auto** (normal running, with the guard).  Discharge periods
  aren't used today; they're there if wanted.

They're kept at least 10% apart.

### The guard on Auto (and "battery save")
The inverter's own Auto knows nothing of the box's limits.  So when the charge is down at **Min
charge**, the box steps in: if the battery would discharge to cover the house it asks for **Standby**
(the house runs from the grid); when there's solar surplus to export it goes back to **Auto**, so
the battery can still charge from the sun.  Above min + 3% the guard lets go.  If *Max charge* is
below 100%, the same happens the other way round at the top.  At most one switch a minute (going
in and out of standby restarts the inverter's countdown and slow ramp-up).

**Battery save** (*Now > Batt. save*, Modbus 0xA001 = 5, `/api/battery do=save`) is the old
sketch's mode - and his Home Assistant's "Set Battery Save" button: charge from surplus, never
discharge, whatever the charge.  The old version switched on grid power alone, so with the battery
covering the house (grid near 0) it stayed in Auto and kept discharging; this one watches the
battery's own power.

### The CT relay
The old house sketch's relay, if this box has one (*SofarRTU2TCP > Relay fitted*): pin **high**
(energised) cuts the inverter's CT - e.g. while the house is fed from another inverter's
system - and the box puts the battery in **Standby**, so the two inverters don't fight each other.
Pin **low**: CT connected, battery back to the schedule.  The panel shows *Relay: Low: CT on / High:
CT cut* (`CT_RELAY_LOW_TEXT` / `CT_RELAY_HIGH_TEXT` in config.h).  *High also: nothing* switches the
relay without touching the battery (the old `set/relay/...` with `false`).  Without *Relay fitted*
the pin stays low and every way of switching it is refused.  Switch it from the panel; `POST
/api/battery relay=1` (or `/api/settings ctRelay=1`); or **Modbus register 0xA00A** - the natural one
for Home Assistant, which already talks Modbus to the box (a `switch` in the Modbus integration).
Its state is kept over a restart (the old sketch always started low) - Dan, 2026-12-21: keep it.

## The panel
*Menu > Battery*:

| Item | |
|---|---|
| Control | On / Off (asks for confirmation, with the Passive mode reminder) |
| Now | Override the schedule: Schedule (no override), Auto, Charge, Discharge, Standby, and the power.  Not kept over a restart - after one, the schedule runs. |
| Charge 1, Charge 2 | Use, time HH:MM-HH:MM, power, charge to % |
| Discharge 1, Discharge 2 | Use, time, power, down to % |
| Status | The Battery page |

The periods are kept in the box's flash.  The web panel shows the same screen and keys, and
`/api/status` has a `control` section.

## Modbus TCP registers (for Home Assistant)

The box answers these itself at address **0xA000** (any unit id), even with the inverter offline.
Read with function 03; write with 06 or 16.  Writes are checked (a bad value changes nothing and
gets exception 3) and allowed unless `MODBUS_TCP_ALLOW_CONTROL` is false in config.h - separate
from *TCP writes*, which is about passing writes on to the inverter.

| Reg | What | |
|---|---|---|
| 0xA000 | Control on (1) / off (0) | RW |
| 0xA001 | Manual override: 0 schedule, 1 auto, 2 charge, 3 discharge, 4 standby, 5 battery save | RW |
| 0xA002 | Override power, W (0-3000) | RW |
| 0xA003 | Asking the inverter for: 0 nothing, 1 auto, 2 charge, 3 discharge, 4 standby | R |
| 0xA004 | ...at W | R |
| 0xA005 | Why: 0 off, 1 manual, 2 charge 1, 3 charge 2, 4 discharge 1, 5 discharge 2, 6 no period, 7 clock not set, 8 no readings, 9 CT relay on | R |
| 0xA006 | Last 0x42 reply status word (low byte result, high byte flags - REGISTERS.md); 0xFFFF = none | R |
| 0xA007 | Clock set (1) | R |
| 0xA008 | Holding at a period's target (1) | R |
| 0xA009 | The schedule's time (UTC by default), HHMM (e.g. 730 = 07:30) | R |
| 0xA00A | CT relay: 1 high (CT cut), 0 low (CT on) - exception 2 if not fitted | RW |
| 0xA00B | Relay high also puts the battery in standby (1) / relay only (0) | RW |
| 0xA00C | Max charge % (20-100; at least min + 10) | RW |
| 0xA00D | Min charge % (0-90; at most max - 10) | RW |
| 0xA00E | At min: 0 standby, 1 auto | RW |
| 0xA00F | Guard on Auto: 0 none, 1 at the floor, 2 at the ceiling, 3 battery save | R |
| 0xA010-0xA014 | Charge 1: enabled, start HHMM, end HHMM, watts, charge to % | RW |
| 0xA015-0xA019 | Charge 2 | RW |
| 0xA01A-0xA01E | Discharge 1: enabled, start, end, watts, down to % | RW |
| 0xA01F-0xA023 | Discharge 2 | RW |

A Home Assistant "charge now" button is a write of 2 to 0xA001 (and the power to 0xA002); "back to
normal" is 0 to 0xA001.  Periods written over Modbus are saved to flash only when they change.

## Decided (Dan, 2026-12-21)
- No fallback to the inverter's own Time of use if the box stops (it fails as the old one does).
- Max charge 100% and min charge 10% by default, kept by the box and set on it; discharge periods
  hold in standby at the floor by default, with *At min: Auto* as the option.  Discharge isn't used
  today.
- The CT relay keeps the old behaviour (on = standby), switchable from the panel, the web API and
  Modbus.

Turning control off sends Auto once and then nothing; in Passive mode the inverter will then (per
Sofar) go to standby after a minute - control off is for when the inverter isn't in Passive mode.
