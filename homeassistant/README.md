# Home Assistant

- **[sofarrtu2tcp.yaml](sofarrtu2tcp.yaml)** - the package: the Modbus hub, readings, energy
  counters, the box's control registers, and the helpers and scripts for the Battery tab.
- **[sofar-dashboard.yaml](sofar-dashboard.yaml)** - the dashboard: Now, Today, Details, Battery.

How to install them and use them: the main [README](../README.md#home-assistant).  Register
details: the README's register reference.

Built-in cards and the core Modbus integration only - nothing from HACS.  Signs follow Sofar's:
battery + charging, grid + exporting.  The package fits the ME3000SP and HYD-ES (set the battery
voltage scale to 0.1 on a HYD-ES); the HYD EP/KTL has a different register map.
