# Reference material: Sofar ME3000SP RS485 / Modbus

Everything found on Sofar's Modbus interface for the ME3000SP, collected on 2026-12-21.  What it adds
up to - every register, scale, sign, write and command, with where the sources disagree - is in
**[docs/REGISTERS.md](../docs/REGISTERS.md)**.  This page says what each source is and how far to
trust it.

> **`raw/` is kept locally only** (git-ignored since 2026-12-30): it holds copies of other people's
> work - Sofar's PDFs are Sofar's; greentangerine's and rjpearce's code have **no licence** (all
> rights reserved) - so it isn't committed.  The links below say where each came from.  (Earlier
> commits still contain it: rewrite history before this repo goes public.)

## Sofar's own documents (`raw/pdf/`)

| File | What it is | Trust |
|---|---|---|
| `oem-SOFARSOLAR-ModBus-RTU-2017-11-27.pdf` | **"SOFARSOLAR ModBus-RTU Communication Protocol", 2017-11-27**, English, 15 pages.  The storage-inverter readings 0x0200-0x0245 with scales and the ME3000SP's 8 running states, fault/alarm bits, battery settings 0x10B0-0x10BC (read with function 04), information 0x2000-0x200F, the serial-number format.  No writes, no passive mode.  [openenergymonitor.org](https://community.openenergymonitor.org/uploads/short-url/dF8j79PsvtCS0xQ5aPxHXO4HZDE.pdf); the same text is in [greentangerine/ME3000](https://github.com/greentangerine/ME3000). | Good for the readings.  Battery voltage scale wrong (see REGISTERS.md). |
| `greentangerine-ME3000SP-Passive-mode-protocol.pdf` | **"ME3000SP 被动模式协议" (passive mode protocol)**, Chinese/English, 4 pages.  Function 0x42 commands, the reply's status word, the 0x49 heartbeat, Auto with a grid target (firmware V1.40+), the 0x41 EPS enable, and **worked frames with CRCs**.  The most authoritative source for control.  [greentangerine/ME3000](https://github.com/greentangerine/ME3000/blob/master/ME3000SP%20Passive%20mode%20protocol.pdf) | High. |
| `iobroker-storage-and-hybrid-inverter-protocol.pdf` | **"Hybrid inverter ModBus-RTU protocol"** - the full storage/hybrid protocol, machine-translated (Italian Word bookmark errors throughout), 73 pages.  Every function code (including **0x30 factory reset and the other dangerous ones**), settings 0x1000-0x10BC (read 04, write 0x13), the broadcast address 0x88, passive mode 0x42/0x49 with the 1-minute heartbeat rule, and the **0x1200 work-mode block** (work mode, timed charge, TOU, passive mode as plain registers, written with function 16).  [forum.iobroker.net](https://forum.iobroker.net/assets/uploads/files/1638097185191-modbus-communication-protocol-storage-and-hybrid-inverter.pdf) | Good, with care: covers the hybrids too (their 6-state run list is not the ME3000SP's), and one section heading is wrong (EPS is 0x41, not 0x49). |
| `pdfcoffee-SofarHYD-ES-ME3000SP-v1.04-preview.txt` | Text of the free preview of **"SofarHYD ES ME3000SP Modbus Protocol" v1.04 (2019-05-25)** - the version mimikm's integration was built from.  Version history (1.00 May 2018 ... 1.04 "ID35 CT fault"), the function-code table, part of the register list.  The full PDF is behind a download wall at [pdfcoffee](https://pdfcoffee.com/sofarhyd-es-me3000sp-modbus-protocol-pdf-free.html) and [scribd](https://www.scribd.com/document/653442600/SofarHYD-ES-ME3000SP-Modbus-protocol). | Matches the hybrid document where they overlap. |
| `openems-three-phase-storage-protocol.pdf` | Sofar's three-phase storage protocol (V100, 2020), machine-translated.  **Not the ME3000SP** (different register map, 0x0400+).  Kept because it shows how Sofar marks factory-reset and restart settings. | Other models only. |

Not downloaded: Sofar's 2023 "SOFAR Modbus User Guide" and V1.17 documents on community.jeedom.com
(the newer G3 / HYD-EP register map at 0x0400+, not the ME3000SP).

## Projects that talk to real ME3000SPs (`raw/code/`)

| Files | Project | What it shows |
|---|---|---|
| `cmcgerty-Sofar2mqtt.*` | [cmcgerty/Sofar2mqtt](https://github.com/cmcgerty/Sofar2mqtt) (GPL-3.0) - the original that `legacy/` came from | The register list, the 0x42 commands, the 9 s 0x49 heartbeat "to keep the inverter awake", reading the 0x42 reply as a 2-byte status. |
| `stuartpittaway-esphome-*` | [stuartpittaway/ESPHOME_ME3000SP](https://github.com/stuartpittaway/ESPHOME_ME3000SP) (GPL-3.0), ESPHome, "tested on a real ME3000SP" | Scales used on real hardware (**battery voltage 0.01 V**), the menu path to Passive mode, decoding the 0x42 reply, **an RS485 hang after ~7 days of constant 5 s polling** (so it reads few, contiguous blocks).  It stopped sending the heartbeat and says reads are enough - Sofar's documents say otherwise. |
| `rjpearce-*` | [rjpearce/sofar2mqtt-python](https://github.com/rjpearce/sofar2mqtt-python) (no licence) | A register file for "HYD-ES and ME3000-SP" including **work mode 0x1200** read with 03 and written with 16, and 0x42 for charge/discharge with Auto = 0x5555.  Only tested on HYD-EP, it says. |
| `mimikm-*` | [mimikm/HA-Sofar-Modbus](https://github.com/mimikm/HA-Sofar-Modbus) (MIT), a Home Assistant integration; ME3000SP support is a beta "tested against a simulator, not real hardware" | Says the ME3000SP has **no** passive set-points, native timing/TOU, clock or remote on/off over Modbus - which contradicts the hybrid document.  Gateways in "Modbus TCP conversion" mode drop 0x42. |
| `greentangerine-*` | [greentangerine/ME3000](https://github.com/greentangerine/ME3000) (no licence), Python on a Raspberry Pi with Octopus Go charging | The 0x42 function as a minimalmodbus custom function; the reply is "byte count, status". |

## Pages read but not copied
- [blog.jingo.uk - Notes on using an ME3000SP inverter](https://blog.jingo.uk/test/) (2024): ESPHome config with **battery voltage x0.01**, the serial number at 0x2001 read with function 04, the CT clamp direction must be "FREEZE"d or the inverter can export the battery, the solar CT disconnected makes the relays cycle, "don't update the firmware unless you need to".
- [stuartpittaway/ESPHOME_ME3000SP issue 3](https://github.com/stuartpittaway/ESPHOME_ME3000SP/issues/3): the control design; open questions on the heartbeat and what happens when the ESP stops.
- [cmcgerty/Sofar2mqtt discussion 43](https://github.com/cmcgerty/Sofar2mqtt/discussions/43): a WiFi-manager variant of the sketch; battery-save mode working "really well" for a week.
- [mimikm/HA-Sofar-Modbus issue 1](https://github.com/mimikm/HA-Sofar-Modbus/issues/1): "built from Sofar's ME3000SP Modbus protocol (v1.04)".
- Not reachable: [diysolarforum "Write register Sofar 0x42"](https://diysolarforum.com/threads/write-register-sofar-0x42-66.66018/) (blocks automated reading).  Forum threads on [navitron](https://www.navitron.org.uk/forum/index.php?topic=31519.0), [boards.ie](https://www.boards.ie/discussion/2058220335/sofar-me3000sp), [speakev](https://www.speakev.com/threads/anyone-else-using-a-sofar-me3000sp.168508/) and [openenergymonitor](https://community.openenergymonitor.org/t/best-use-of-sofar-me3000sp-battery-inverter/23187) are user experience rather than protocol.

## His own setup (reference, outside this repo)
`~/Documents/Arduino/Integrating-Sofar2mqtt-with-Home-Assistant` (a public repo): the Node-RED
flows that scaled the old sketch's raw values on **a real ME3000SP** (battery voltage /100, current
/100, power x10 signed, energy x0.01 kWh), and the Economy 7 flow the box's schedule replaces.
