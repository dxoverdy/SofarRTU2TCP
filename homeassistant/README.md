# Home Assistant

**Nothing here is ready to load yet.**  The Sofar package can only be written once the register survey
(CLAUDE.md) has confirmed the ME3000SP's registers, scales and signs.

## The plan
Reuse AlphaRTU2TCP's dashboards by giving the Sofar package the **same entity-naming pattern**, so a
find-and-replace of `alpha_` with `sofar_` carries the dashboards across:

1. `sofarrtu2tcp.yaml` - a package like AlphaRTU2TCP's: one `modbus:` hub (`sofarrtu2tcp`, slave 1,
   the box's address), sensors with `unique_id`s and the same names as the Alpha ones where the
   meaning matches (`sensor.sofar_grid_power`, `sensor.sofar_battery_power`, `sensor.sofar_battery_soc`,
   `sensor.sofar_solar_power`, `sensor.sofar_load`...), the derived sensors (import/export split,
   energy integrals for the Energy dashboard, daily utility meters), and the house-load clamp at 0.
2. `sofar-dashboard.yaml` - from `reference-alphartu2tcp/alpha-dashboard.yaml` with the prefix
   changed; drop what the ME3000SP doesn't have, and replace the **Dispatch** tab with one for the
   box's control registers at 0xA000 (control on/off, manual override incl. battery save, limits,
   the CT relay as a `switch` on 0xA00A - replacing his old relay button - the four periods - see
   [docs/CONTROL.md](../docs/CONTROL.md)).  Registers and scales: [docs/REGISTERS.md](../docs/REGISTERS.md).
3. Where the old setup's dashboards (the reference repo, below) show something his household relies
   on, keep it.

## Reference copies
- `reference-alphartu2tcp/` - AlphaRTU2TCP's package and dashboard as they were on 2026-12-21
  (AlphaESS registers - **don't load them against a Sofar**).
- The old Sofar2mqtt Home Assistant setup (MQTT sensors, Node-RED flows, dashboards, the Economy 7
  flow) is in Dan's public repo **Integrating-Sofar2mqtt-with-Home-Assistant** - reference only, not
  to be reused as is.  See CLAUDE.md, "First steps".

## Before testing against his system
Stop the Modbus polling of any Home Assistant that might read a box while it's moved between
inverters (`modbus.stop`, resume with `modbus.reload`): another inverter's totals look like meter
resets and poison the energy statistics.
