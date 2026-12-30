/*
Sofar.h - the Sofar registers and commands this firmware uses, in one place (ME3000SP first; the
hybrids under "Models").

Every value here is in docs/REGISTERS.md with its sources and where they disagree.  In short:
	- Readings: function 0x03, registers 0x0200-0x0255 (Sofar's "storage inverter" block).
	- Settings: function 0x04 to read (0x1000-0x10BC); Sofar writes them with 0x13, which this
	  firmware never sends.
	- Control: Sofar's own function 0x42 ("passive mode"), with the 0x49 heartbeat.  The inverter
	  must be in Passive mode on its own screen (Settings > 12. Work Mode Set > 4. Set Passive Mode).
*/
#pragma once

#include <stdint.h>

namespace sofar
{
	// ---- Readings (function 0x03).  One block read covers 0x0200-0x0239. ----
	constexpr uint16_t REG_BLOCK_START = 0x0200;
	constexpr uint16_t REG_BLOCK_COUNT = 0x3A;			// to 0x0239 (heat sink temperature)

	constexpr uint16_t REG_RUN_STATE = 0x0200;			// 0-7, see RUN_* below
	constexpr uint16_t REG_FAULT_1 = 0x0201;			// 0x0201-0x0205: fault bit lists (0 = none)
	constexpr uint16_t REG_FAULT_COUNT = 5;
	constexpr uint16_t REG_GRID_VOLTS = 0x0206;			// U16, 0.1 V
	constexpr uint16_t REG_GRID_AMPS = 0x0207;			// S16, 0.01 A
	constexpr uint16_t REG_GRID_HZ = 0x020C;			// U16, 0.01 Hz
	constexpr uint16_t REG_BATTERY_POWER = 0x020D;		// S16, 0.01 kW (x10 W), + charging / - discharging
	constexpr uint16_t REG_BATTERY_VOLTS = 0x020E;		// U16, 0.01 V on real ME3000SPs (documents say 0.1 V)
	constexpr uint16_t REG_BATTERY_AMPS = 0x020F;		// S16, 0.01 A, + charging
	constexpr uint16_t REG_SOC = 0x0210;				// U16, %
	constexpr uint16_t REG_BATTERY_TEMP = 0x0211;		// S16, deg C
	constexpr uint16_t REG_GRID_POWER = 0x0212;			// S16, 0.01 kW, + exporting / - importing
	constexpr uint16_t REG_LOAD_POWER = 0x0213;			// U16, 0.01 kW
	constexpr uint16_t REG_INVERTER_POWER = 0x0214;		// S16, 0.01 kW, + out of the inverter
	constexpr uint16_t REG_SOLAR_POWER = 0x0215;		// U16, 0.01 kW (the solar CT)
	constexpr uint16_t REG_SOLAR_TODAY = 0x0218;		// U16, 0.01 kWh
	constexpr uint16_t REG_EXPORT_TODAY = 0x0219;		// U16, 0.01 kWh
	constexpr uint16_t REG_IMPORT_TODAY = 0x021A;		// U16, 0.01 kWh
	constexpr uint16_t REG_LOAD_TODAY = 0x021B;			// U16, 0.01 kWh
	constexpr uint16_t REG_COUNTDOWN = 0x022A;			// U16, s: start-up countdown before it works
	constexpr uint16_t REG_ALARM = 0x022B;				// U16, inverter alert bits
	constexpr uint16_t REG_CYCLES = 0x022C;				// U16, battery cycles
	constexpr uint16_t REG_INVERTER_TEMP = 0x0238;		// S16, deg C
	constexpr uint16_t REG_HEATSINK_TEMP = 0x0239;		// S16, deg C

	// Running state (0x0200) on the ME3000SP.  (The hybrids use a different 6-state list.)
	enum RunState : uint16_t
	{
		RUN_WAITING = 0,			// "WaitState" - also what standby looks like
		RUN_CHECK_CHARGE = 1,
		RUN_CHARGING = 2,
		RUN_CHECK_DISCHARGE = 3,
		RUN_DISCHARGING = 4,
		RUN_EPS = 5,
		RUN_FAULT = 6,
		RUN_PERMANENT_FAULT = 7,
	};

	// ---- Models ----
	// ME3000SP: everything above, surveyed on a real one (docs/ME3000SP-SURVEY.md).
	// HYD-ES (HYD 3000-6000-ES): the same 0x0200 block and 0x42 passive mode, but battery voltage in
	//   0.1 V and the hybrids' running-state list.  PV1/PV2 at 0x0250-0x0255.
	// HYD EP / KTL (the newer "G3" protocol): a different map from 0x0404, and no 0x42 - its passive
	//   control is function 16 writes to 0x1187-, unfinished in Igor's code, so the box offers
	//   readings only.
	// Both hybrids: from Igor Ybema's Sofar2mqtt (.Sofar2mqttYgor), not yet tried on a real one.
	enum Model : uint8_t { MODEL_ME3000SP = 0, MODEL_HYD_ES = 1, MODEL_HYD_G3 = 2 };
	constexpr uint8_t MODEL_COUNT = 3;

	// Hybrids' running state (HYD-ES 0x0200; G3 0x0404, which adds 6 upgrading, 7 self-charging).
	enum HybridState : uint16_t
	{
		HYB_WAITING = 0, HYB_CHECKING = 1, HYB_NORMAL = 2, HYB_EPS = 3, HYB_FAULT = 4, HYB_PERMANENT_FAULT = 5,
		HYB_UPGRADING = 6, HYB_SELF_CHARGING = 7,
	};

	// HYD-ES PV inputs (beyond the 0x0200-0x0239 block)
	constexpr uint16_t ES_REG_PV_START = 0x0250;		// PV1 V, A, W, PV2 V, A, W (0.1 V, 0.01 A, x10 W)
	constexpr uint16_t ES_REG_PV_COUNT = 6;

	// HYD EP / KTL (G3) readings, function 03.  Scales from Igor's table.
	constexpr uint16_t G3_REG_SYSTEM = 0x0404;			// Block 0x0404-0x041A
	constexpr uint16_t G3_SYSTEM_COUNT = 0x17;
	constexpr uint16_t G3_REG_RUN_STATE = 0x0404;		// HybridState
	constexpr uint16_t G3_REG_INVERTER_TEMP = 0x0418;	// S16, deg C
	constexpr uint16_t G3_REG_GRID = 0x0484;			// Block 0x0484-0x04AF
	constexpr uint16_t G3_GRID_COUNT = 0x2C;
	constexpr uint16_t G3_REG_GRID_HZ = 0x0484;			// U16, 0.01 Hz
	constexpr uint16_t G3_REG_INVERTER_POWER = 0x0485;	// S16, x10 W
	constexpr uint16_t G3_REG_GRID_POWER = 0x0488;		// S16, x10 W, + exporting (to confirm)
	constexpr uint16_t G3_REG_GRID_VOLTS = 0x048D;		// U16, 0.1 V
	constexpr uint16_t G3_REG_LOAD_POWER = 0x04AF;		// S16, x10 W
	constexpr uint16_t G3_REG_SOLAR_POWER = 0x05C4;		// U16, x100 W (Igor: won't read in a block)
	constexpr uint16_t G3_REG_BATTERY = 0x0604;			// Battery 1: V (0.1), A (S16 0.01), W (S16 x10), temp, SOC
	constexpr uint16_t G3_BATTERY_COUNT = 5;
	constexpr uint16_t G3_REG_BATTERY_TOTAL = 0x0667;	// All batteries: W (S16 x100), average SOC
	constexpr uint16_t G3_REG_ENERGY = 0x068C;			// U32 pairs, 0.01 kWh: import today, (total), export today
	constexpr uint16_t G3_ENERGY_COUNT = 6;

	// ---- Passive mode (function 0x42): request fn, command (2 bytes), value (2 bytes) ----
	constexpr uint8_t FN_PASSIVE = 0x42;
	constexpr uint16_t CMD_STANDBY = 0x0100;			// value 0x5555
	constexpr uint16_t CMD_DISCHARGE = 0x0101;			// value = watts, 0-3000
	constexpr uint16_t CMD_CHARGE = 0x0102;				// value = watts, 0-3000
	constexpr uint16_t CMD_AUTO = 0x0103;				// value 0x5555 = 0 W grid target (V1.40+ takes
														// a signed target; 0x5555 works on every version)
	constexpr uint16_t VALUE_5555 = 0x5555;

	// Reply: fn, byte count (2), status word.  Low byte = result, high byte = battery flags.
	enum PassiveResult : uint8_t
	{
		PASSIVE_ACCEPTED = 0,
		PASSIVE_NOT_PASSIVE = 1,	// "Invalid mode": the inverter isn't in Passive mode
		PASSIVE_CRC = 2,
		PASSIVE_BUSY = 3,			// Taken, but the battery can't follow now (see flags)
		PASSIVE_INVALID = 4,		// Bad value
	};
	constexpr uint8_t FLAG_CHARGE_ENABLED = 0x01;
	constexpr uint8_t FLAG_DISCHARGE_ENABLED = 0x02;
	constexpr uint8_t FLAG_FULL = 0x04;					// Battery full: charging prohibited
	constexpr uint8_t FLAG_FLAT = 0x08;					// Battery flat: discharging prohibited

	// ---- Heartbeat (function 0x49): 01 49 22 01 22 02 1E DD.  Reply shaped like 0x42's. ----
	constexpr uint8_t FN_HEARTBEAT = 0x49;
	constexpr uint16_t REG_HEARTBEAT = 0x2201;
	constexpr uint16_t VALUE_HEARTBEAT = 0x2202;
}
