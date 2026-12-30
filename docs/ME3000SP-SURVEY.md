# Register survey: a Sofar ME3000SP (2026-12-30)

Every register the inverter answers, read through the box (SofarRTU2TCP at 192.168.1.88) with
**functions 03 and 04 only**: nothing was written.  This is what one real ME3000SP says, compared
with Sofar's documents ([REGISTERS.md](REGISTERS.md) has the documents' view; sources are in
[referencematerial/](../referencematerial/README.md)).

- When: 2026-12-30, about 15:05-15:25 UTC, a dull winter afternoon.  The battery was at 80%,
  discharging slowly into the house (self-use), with a little solar.
- How: `tools/sofar_dump.py`, then smaller read-only probes (the 04 quirks below made the first
  dump's settings unreliable), then a diagnostic build with an RS485 trace and a long timeout.  Raw results are in [survey/](../survey/): the dump (`.txt`, `.csv`),
  the 8-register scan (`-scan8.json`), the final pass (`-final.json`) and the box's log during it.
  The serial number is shown in full: it's an old unit, long out of warranty.
- "Indicative" below means: the raw value, Sofar's meaning for it, and the scaled value it gives.
  Where the reading is a live one, it is one moment's value, not a constant.

## What it settles

| Question (REGISTERS.md survey list) | Answer |
|---|---|
| Battery voltage scale | **0.01 V**: raw 5310 = 53.10 V (a 48 V lithium battery).  Sofar's documents' 0.1 V would give 531 V.  The box is right. |
| Battery and grid signs | Battery **negative while discharging** (-80 W, -1.76 A); 1.76 A x 53.1 V = 93 W, so power and current agree.  Grid negative = importing (-30 W while import today kept rising).  Inverter AC power + = out of the inverter.  Load = solar + inverter + import, near enough: 130 = 40 + 80 + 0 (10 W rounding). |
| The long read | One 58-register read of 0x0200-0x0239 works (repeated, stable).  The box needs no short reads. |
| Readings beyond 0x023F | **Don't exist**: 0x0240 onwards (BMS fault 4-5, comms message, generation time, PV1/PV2) gets **no answer at all**, not an exception. |
| **The 0x1200 work-mode block** | **Exists, 0x1200-0x120F, read with 03** in reads of up to 16 registers.  A read that reaches 0x1210 or beyond is refused (exception 2): 0x1210-0x1215 (passive heartbeat and commands) can't be read; Sofar marks 0x1211-0x1215 as write-only. |
| **Work mode** | **0x1200 = 3: Passive mode** is already set (left from Sofar2mqtt days). |
| Serial number | With **04** at 0x2001-0x2007 (03 refuses 0x2000: exception 2): SE1ES330J98231. |
| Firmware | Software **V2.41**, hardware V1.00, (DSP?) V2.40 / V2.40.  Later than V1.40, so Auto can take a grid target (REGISTERS.md) - the box still sends 0x5555 (0 W). |
| Battery depth of discharge | **80%**, so the inverter itself stops discharging at **20%** - above the box's 10% floor (see "What it means"). |

## Quirks of this inverter (worth knowing for anything that reads it)

1. **Function 04 is slow and picky** (confirmed with the RS485 trace and a 2.5 s timeout):
   - **Slow**: replies take **0.2-1.1 s** (03 takes a few tens of ms).  With the box's normal
     400 ms timeout most 04 reads "failed" and the reply turned up late - the box's log: "discarded
     37 late bytes after a failed request", once "reply is for function 4, not 3 - discarded".
   - **Only the first 16 registers are real.**  Ask for more and the rest is leftover data from an
     earlier reply - e.g. 04 0x1080 x64 gave the live SOC and energy totals where 0x1090 should be.
     It can look plausible (zeros, or real-looking numbers), so it can't be spotted afterwards.
   - **Only from a 16-register boundary.**  A read from 0x1008 gets no reply at all; a read from
     0x2008 gets a well-formed reply holding **0x2000's** registers - silently wrong.
   - Blocks with nothing in them (0x1070, 0x1090, 0x10C0-0x10F0, 0x2010-) never reply.
   - **The box handles all of this since 2026-12-30** (`Bus.cpp`, `config.h`): every 04 read
     waits up to 1.6 s and is made as whole 16-register blocks from their boundaries, with the part
     asked for cut out.  Checked through the box: 0x1008 x8, 0x2008 x8, 0x2004 x6, 0x1018 x2 and
     0x1000 x64 all give the right registers.  A read touching a block that never replies fails
     (exception 11), so ask for the blocks that exist.  Each block costs up to ~1 s of the RS485
     link - don't poll 04 regularly; these are settings.
2. **Function 03 outside the readings**: 0x0000-0x01FF, 0x0240 onwards and 0x0300 give no answer;
   0x1000 gives no answer; 0x1010, 0x1100, 0x1210, 0x1300, 0x2000 give exception 2 (illegal
   address).
3. **Function 04 outside the settings and information**: 0x0200, 0x1100, 0x1200, 0x2010 onwards
   give no answer.

## The readings (function 03, 0x0200-0x023F)

Values from the final pass at 15:23 UTC unless marked *(dump)* (15:05).  Scale = what the raw
number is multiplied by.  Signed = read as -32768..32767.

| Reg | Sofar's name | Raw | Signed | Scale | Indicative | Notes |
|---|---|---|---|---|---|---|
| 0x0200 | Running state | 4 | | | **4 = discharging** | 0 wait/standby, 1 check charge, 2 charging, 3 check discharge, 4 discharging, 5 EPS, 6 fault, 7 permanent fault |
| 0x0201 | Fault list 1 (ID01-16) | 0 | | bits | no fault | |
| 0x0202 | Fault list 2 (ID17-32) | 0 | | bits | no fault | |
| 0x0203 | Fault list 3 (ID33-48) | 0 | | bits | no fault | |
| 0x0204 | Fault list 4 (ID49-64) | 0 | | bits | no fault | |
| 0x0205 | Fault list 5 (ID65-80) | 0 | | bits | no fault | |
| 0x0206 | Grid voltage | 2390 | | 0.1 V | 239.0 V | |
| 0x0207 | Grid current | 38 | yes | 0.01 A | 0.38 A | |
| 0x0208 | Grid B voltage (3-phase) | 0 | | | - | single phase: unused |
| 0x0209 | Grid B current | 0 | | | - | unused |
| 0x020A | Grid C voltage | 0 | | | - | unused |
| 0x020B | Grid C current | 0 | | | - | unused |
| 0x020C | Grid frequency | 4987 | | 0.01 Hz | 49.87 Hz | |
| 0x020D | Battery power | 65528 | -8 | 10 W | **-80 W (discharging)** | + = charging |
| 0x020E | Battery voltage | 5310 | | **0.01 V** | **53.10 V** | documents say 0.1 V; wrong for this unit |
| 0x020F | Battery current | 65360 | -176 | 0.01 A | -1.76 A | + = charging |
| 0x0210 | State of charge | 80 | | 1 % | 80 % | |
| 0x0211 | Battery temperature | 18 | yes | 1 °C | 18 °C | |
| 0x0212 | Grid power | 0 | yes | 10 W | 0 W | + = exporting; *(dump)* -3 = 30 W importing |
| 0x0213 | Load (house) power | 13 | | 10 W | 130 W | |
| 0x0214 | Inverter AC power | 8 | yes | 10 W | 80 W out | + = out of the inverter |
| 0x0215 | Solar power (solar CT) | 4 | | 10 W | 40 W | AC-coupled PV, through the CT |
| 0x0216 | EPS voltage | 2383 | | 0.1 V | 238.3 V | |
| 0x0217 | EPS power | 0 | | 10 W | 0 W | |
| 0x0218 | Solar today | 150 | | 0.01 kWh | 1.50 kWh | |
| 0x0219 | Exported today | 18 | | 0.01 kWh | 0.18 kWh | |
| 0x021A | Imported today | 2080 | | 0.01 kWh | 20.80 kWh | the night's Economy 7 charge is in here |
| 0x021B | Load today | 1449 | | 0.01 kWh | 14.49 kWh | |
| 0x021C-0x021D | Solar total (hi, lo) | 0, 13863 | | 1 kWh | 13 863 kWh | high word, low word |
| 0x021E-0x021F | Export total | 0, 8525 | | 1 kWh | 8 525 kWh | |
| 0x0220-0x0221 | Import total | 0, 14223 | | 1 kWh | 14 223 kWh | |
| 0x0222-0x0223 | Load total | 0, 18658 | | 1 kWh | 18 658 kWh | |
| 0x0224 | Battery charged today | 1110 | | 0.01 kWh | 11.10 kWh | "V1.20 and later" - present |
| 0x0225 | Battery discharged today | 437 | | 0.01 kWh | 4.37 kWh | present |
| 0x0226-0x0227 | Battery charged total | 0, 7785 | | 1 kWh | 7 785 kWh | |
| 0x0228-0x0229 | Battery discharged total | 0, 6723 | | 1 kWh | 6 723 kWh | |
| 0x022A | Countdown | 2 | | 1 s | 2 s | time before it (re)starts working |
| 0x022B | Inverter alarm bits | 32 | | bits | bit 5 set | bit 5 is "reserved" in Sofar's list (ID81-85 are bits 0-3 and 7); nothing on his screen to match it yet - **check** |
| 0x022C | Battery cycles | 252 | | 1 | 252 cycles | |
| 0x022D | Bus voltage | 3781 | | 0.1 V | 378.1 V | |
| 0x022E | LLC bus voltage | 3466 | | 0.1 V | 346.6 V | |
| 0x022F | Buck current | 65495 | -41 | 0.01 A | -0.41 A | Sofar says unsigned; the value only makes sense signed |
| 0x0230 | Grid R voltage | 2390 | | 0.1 V | 239.0 V | |
| 0x0231 | Grid R current | 363 | | 0.01 A | 3.63 A | ten times 0x0207; perhaps the inverter's own AC current including reactive - **unexplained** |
| 0x0232 | Grid S voltage | 0 | | | - | unused |
| 0x0233 | Grid S current | 5 | | | (5) | undocumented small value; *(dump)* 4 |
| 0x0234 | Grid T voltage | 0 | | | - | unused |
| 0x0235 | Grid T current | 27 | | | (27) | undocumented; *(dump)* 25 |
| 0x0236 | "Generation current" | 102 | | 0.01 A | 1.02 A | the old sketch's solarPVAmps; doesn't match 40 W of solar (0.17 A) - **unexplained** |
| 0x0237 | Battery health (SOH) | 98 | | 1 % | 98 % | the 2017 document says "reserved"; the Hybrid one SOH - SOH fits |
| 0x0238 | Inverter temperature | 35 | yes | 1 °C | 35 °C | |
| 0x0239 | Heat-sink temperature | 26 | yes | 1 °C | 26 °C | end of the box's block read |
| 0x023A | Country (grid code) | 16 | | list | **16 = UK G83** | G83 is the old small-generator code (now G98) - his installer's choice |
| 0x023B | DC current component | 2 | yes | 1 mA | 2 mA | *(dump)* |
| 0x023C | DC voltage component | 65279 | -257 | 0.1 V | -25.7 V ? | *(dump)*; implausibly large - the scale may be 0.1 mV or the register means something else |
| 0x023D | Battery (BMS) fault 1 | 0 | | bits | none | *(dump)* |
| 0x023E | Battery (BMS) fault 2 | 43690 | | bits | 0xAAAA | *(dump)*; a filler pattern, not faults - **check his screen shows no battery fault** |
| 0x023F | Battery (BMS) fault 3 | 43522 | | bits | 0xAA02 | *(dump)*; as above |
| 0x0240-0x0255 | BMS faults 4-5, comms message, generation time, PV1/PV2 | - | | | **no answer** | not on this unit |

## Settings (function 04, 0x1000-0x10BF) - read only, never written

Grid code and protection settings, as his installer left them.  **All on the never-touch list.**
Units as Sofar's Hybrid document gives them; "?" where the document gives none.  Blocks marked
*no answer* never answered, in any size.

**0x1000 - grid connection**

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x1000 | Wait before connecting to the grid | 60 | 60 s |
| 0x1001 | Power ramp on connection | 100 | 100 (% of rated power per minute) |
| 0x1002 | Wait after a grid fault clears | 60 | 60 s |
| 0x1003 | Power ramp after a grid fault | 100 | 100 %/min |
| 0x1004 | Grid over-voltage limit before connecting | 2622 | 262.2 V |
| 0x1005 | Grid under-voltage limit before connecting | 2001 | 200.1 V |
| 0x1006 | Grid over-frequency limit before connecting | 5150 | 51.50 Hz |
| 0x1007 | Grid under-frequency limit before connecting | 4750 | 47.50 Hz |
| 0x1008-0x100F | Reserved | 0 (read as part of 0x1000+16) | - |

**0x1010 - grid voltage protection**

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x1010 | Voltage protections enabled | 15 | 0b1111: all four stages on |
| 0x1011 | Over-voltage stage 1 trip | 2622 | 262.2 V |
| 0x1012 | Over-voltage stage 1 time | 100 | 1.00 s (10 ms units) |
| 0x1013 | Over-voltage stage 2 trip | 2737 | 273.7 V (the document says 0.01 A: a typo) |
| 0x1014 | Over-voltage stage 2 time | 50 | 0.50 s |
| 0x1015 | Under-voltage stage 1 trip | 2001 | 200.1 V |
| 0x1016 | Under-voltage stage 1 time | 250 | 2.50 s |
| 0x1017 | Under-voltage stage 2 trip | 1840 | 184.0 V |
| 0x1018 | Under-voltage stage 2 time | 50 | 0.50 s |
| 0x1019 | 10-minute average over-voltage | 2530 | 253.0 V |
| 0x101A-0x101F | Reserved | 0 | - |

These are the UK G98/G83 limits (262.2 V/1 s, 273.7 V/0.5 s, 200.1 V/2.5 s, 184 V/0.5 s, 10-minute
average 253 V).

**0x1020 - grid frequency protection**

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x1020 | Frequency protections enabled | 15 | all four stages on |
| 0x1021 | Over-frequency stage 1 trip | 5150 | 51.50 Hz |
| 0x1022 | Over-frequency stage 1 time | 9000 | 90.00 s |
| 0x1023 | Over-frequency stage 2 trip | 5200 | 52.00 Hz |
| 0x1024 | Over-frequency stage 2 time | 60 | 0.60 s |
| 0x1025 | Under-frequency stage 1 trip | 4750 | 47.50 Hz |
| 0x1026 | Under-frequency stage 1 time | 2000 | 20.00 s |
| 0x1027 | Under-frequency stage 2 trip | 4700 | 47.00 Hz |
| 0x1028 | Under-frequency stage 2 time | 50 | 0.50 s |
| 0x1029-0x102F | Reserved | 0 | - |

**0x1030 - DC injection (DCI) protection**

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x1030 | DCI protections enabled | 3 | both stages on |
| 0x1031 | DCI stage 1 trip | 150 | 150 mA |
| 0x1032 | DCI stage 1 time | 80 | 0.80 s |
| 0x1033 | DCI stage 2 trip | 500 | 500 mA |
| 0x1034 | DCI stage 2 time | 10 | 0.10 s |
| 0x1035 | DCI injection test value | 0 | 0 mA |
| 0x1036-0x103F | Reserved | 0 (one 16-register read) | - |

**0x1040 - remote on/off and power limit**

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x1040 | Remote on/off enabled | 0 | off: remote switching not enabled |
| 0x1041 | Active power output | 100 | 100% (Sofar says 0.1% units, which would be 10% - this unit isn't limited to 10%, so whole percent here) |
| 0x1042 | Remote switch | 85 | 0x55 = **on** (0x66 would be off) |
| 0x1043 | (undocumented) | 2500 | 250.0 ? |
| 0x1044 | (undocumented) | 2650 | 265.0 ? (voltage-like; perhaps volt-watt limits) |
| 0x1045-0x1049 | Reserved | 65535 | 0xFFFF (unset) |
| 0x104A-0x104F | Reserved | 0 | - |

**0x1050 - power reduction with frequency**

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x1050 | Enable and mode | 0 | off |
| 0x1051 | Over-frequency derating starts | 5020 | 50.20 Hz |
| 0x1052 | Derating rate | 40 | 40 (%/Hz?) |
| 0x1053 | Recovery: highest frequency | 5020 | 50.20 Hz |
| 0x1054 | Recovery: lowest frequency | 4750 | 47.50 Hz |
| 0x1055 | Wait before reloading | 1 | 1 (s?) |
| 0x1056 | Recovery rate | 8 | 8 (%/min?) |
| 0x1057 | (undocumented) | 4975 | 49.75 Hz (under-frequency response?) |
| 0x1058 | (undocumented) | 133 | ? |
| 0x1059 | (undocumented) | 4985 | 49.85 Hz |
| 0x105A | (undocumented) | 60 | ? |
| 0x105B | (undocumented) | 17 | ? |
| 0x105C-0x105E | (undocumented) | 65535 | 0xFFFF (unset) |
| 0x105F | (undocumented) | 0 | |

**0x1060 - reactive power** (0x1070-0x107F: no answer)

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x1060 | Enable and mode | 0 | off (power factor 1) |
| 0x1061 | Power factor | 100 | 1.00 |
| 0x1062 | Fixed reactive power % | 0 | 0% |
| 0x1063 / 0x1064 | P-cos φ point 1: power factor / power % | 100 / 50 | 1.00 at 50% |
| 0x1065 / 0x1066 | Point 2 | 100 / 50 | 1.00 at 50% |
| 0x1067 / 0x1068 | Point 3 | 100 / 50 | 1.00 at 50% |
| 0x1069 / 0x106A | Point 4 | 95 / 100 | 0.95 at 100% |
| 0x106B | Lock-in voltage | 105 | 105% |
| 0x106C | Lock-out voltage | 100 | 100% |
| 0x106D | Q(U) high-voltage start | 108 | 108% |
| 0x106E | Q(U) high-voltage end | 110 | 110% |
| 0x106F | Q(U) low-voltage start | 92 | 92% |
| 0x1070-0x1074 | Q(U) rest | - | no answer |

**0x1080 - low-voltage ride-through (LVRT)**

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x1080 | LVRT enabled | 0 | off |
| 0x1081 | Enter LVRT below | 85 | 85% |
| 0x1082 / 0x1083 | Curve point 1: voltage / time | 0 / 200 | 0% for 200 (ms?) |
| 0x1084 / 0x1085 | Point 2 | 40 / 0 | 40%, 0 |
| 0x1086 / 0x1087 | Point 3 | 40 / 300 | 40%, 300 |
| 0x1088 / 0x1089 | Point 4 | 85 / 0 | 85%, 0 |
| 0x108A | Reactive current factor k | 2 | 2 |
| 0x108B | Wait after recovery | 0 | 0 |
| 0x108C | Power return rate | 200 | 200 |
| 0x108D-0x108F | Reserved | 0 | |
| 0x1090-0x109F | Reserved | - | no answer |

**0x10A0 - other protection**

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x10A0 | Anti-islanding enabled | 1 | on |
| 0x10A1 | Residual-current (GFCI) protection enabled | 1 | on |
| 0x10A2 | Insulation-resistance check enabled | 1 | on |
| 0x10A3 | Insulation-resistance trip | 300 | 300 (kΩ?) |
| 0x10A4-0x10AF | Reserved | 0 | |

**0x10B0 - battery** (the first dump's values here were leftovers - these are from agreeing
16-register reads, and through the fixed box)

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x10B0 | Battery type | 4 | **4 = general** (0 Darfon, 1 Pylon, 2 Soltaro, 3 AlphaESS, 0x100 default) |
| 0x10B1 | Capacity | 314 | 314 Ah (x ~51 V = about 16 kWh: a 16 kWh battery, confirmed) |
| 0x10B2 | Energy management | 0 | reserved |
| 0x10B3 | Max charge voltage | 540 | 54.0 V |
| 0x10B4 | Max charge current | 6500 | 65.00 A (a ceiling, not the actual current) |
| 0x10B5 | Over-voltage protection | 575 | 57.5 V |
| 0x10B6 | Min discharge voltage | 450 | 45.0 V |
| 0x10B7 | Max discharge current | 6500 | 65.00 A |
| 0x10B8 | Under-voltage protection | 420 | 42.0 V |
| 0x10B9 | **Depth of discharge** | 80 | **80%: stops discharging at 20% SOC** |
| 0x10BA | Depth of discharge on grid | 80 | 80% (the same) |
| 0x10BB | Empty battery voltage | 4670 | 46.70 V (lead-acid only) |
| 0x10BC | Full battery voltage | 5208 | 52.08 V (lead-acid only) |
| 0x10BD-0x10BF | Reserved | 0 | |
| 0x10C0-0x10FF | - | - | no answer |

## Information (function 04, 0x2000-0x200F)

| Reg | Sofar's name | Raw (ASCII) | Indicative |
|---|---|---|---|
| 0x2000 | Product code | 0 | 0 |
| 0x2001-0x2007 | Serial number (14 characters) | "SE" "1E" "S3" "30" "J9" "82" "31" | **SE1ES330J98231**: S = Sofar, E1 = storage inverter, E = Europe |
| 0x2008-0x2009 | Software version | "V2" "41" | **V2.41** |
| 0x200A-0x200B | Hardware version | "V1" "00" | V1.00 |
| 0x200C-0x200D | Reserved (2017) / DSP version | "V2" "40" | V2.40 |
| 0x200E-0x200F | Reserved / DSP version | "V2" "40" | V2.40 |
| 0x2010 onwards | - | - | no answer |

03 refuses 0x2000 (exception 2): the serial is read with 04 here.

## The work-mode block (function 03, 0x1200-0x120F)

| Reg | Sofar's name | Raw | Indicative |
|---|---|---|---|
| 0x1200 | Work mode | 3 | **3 = Passive** (0 auto, 1 time of use, 2 timed charge/discharge) |
| 0x1201 | Timed: charge start | 2615 | 0x0A37 = 10:55 |
| 0x1202 | Timed: charge end | 2590 | 0x0A1E = 10:30 |
| 0x1203 | Timed: discharge start | 2590 | 10:30 |
| 0x1204 | Timed: discharge end | 2590 | 10:30 |
| 0x1205 | Timed: charge power | 3000 | 3000 W |
| 0x1206 | Timed: discharge power | 3000 | 3000 W |
| 0x1207 | TOU: rule number | 0 | rule 0 |
| 0x1208 | TOU: forced charge start | 0 | 00:00 |
| 0x1209 | TOU: forced charge end | 0 | 00:00 |
| 0x120A | TOU: stop charging at SOC | 0 | 0% (unset) |
| 0x120B | TOU: charge power | 0 | 0 W |
| 0x120C | TOU: start date | 256 | 0x0100 = month 1, day 0 (unset) |
| 0x120D | TOU: end date | 256 | month 1, day 0 (unset) |
| 0x120E | TOU: weekdays | 0 | none |
| 0x120F | TOU: rule enabled | 0 | **off** |
| 0x1210-0x1215 | (passive heartbeat, standby, discharge, charge, auto) | - | **exception 2 on read**; Sofar: write-only |

The timed settings (10:55 / 10:30, 3000 W) are unused leftovers: they apply only in mode 2.

## What it means for the box

1. **Battery control should work as built.**  The inverter is in Passive mode already, so turning
   on *Battery > Control* needs nothing done on the inverter's screen.  Still to try, with the owner's
   OK (they are writes): the 0x42 reply ("OK" on the Battery page), a short manual Charge and
   Standby, and whether it goes to standby a minute after the box stops.
2. **The heartbeat question is half answered.**  With nothing sending 0x42 or 0x49 since
   Sofar2mqtt was unplugged, the inverter was **discharging into the house, self-use style**
   (battery -80 W, grid about 0 W), not in standby.  Either it carries on with its last command
   when the heartbeat stops (so Sofar's "standby after 1 minute" doesn't happen on V2.41), or the
   box's 5-second reads count as a heartbeat, as Stuart Pittaway found.  Unplugging the box's RS485
   for two minutes would tell the two apart.
3. **The floor is 20%**: the inverter's own depth of discharge (80%) stops it there.  The box's
   *Min charge* default is now 20% too (it was 10%, a leftover from AlphaRTU2TCP), and his box was
   set to 20% over Modbus (0xA00D) on 2026-12-30.  Sofar writes depth of discharge with its own
   function 0x13, which the box never sends (REGISTERS.md, never touch) - change it, if ever, on
   the inverter's screen.
4. **The inverter's own time-of-use could run Economy 7** without the box (0x1207-0x120F exist).
   Writing them is function 16 to 0x1200-0x120F - allowed by the gateway's *TCP writes*, but
   untested and probably an EEPROM write each time.  Not needed while the box runs the schedule.
5. **Home Assistant**: read the readings with 03 (blocks of up to 58 from 0x0200 work).  Leave 04
   (settings) out of any regular polling - it is slow and costs the box readings.  If HA ever
   shows settings, read them rarely (the box takes care of the alignment).
6. **Open questions to check on his screen**: the alarm bit 5 at
   0x022B, the BMS fault registers' 0xAAAA, 0x0231 (3.63 A) and 0x0236 (1.02 A) against what the
   inverter shows.
