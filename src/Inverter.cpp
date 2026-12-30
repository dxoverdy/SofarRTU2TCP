#include "Inverter.h"

#include "config.h"
#include "pins.h"
#include "Bus.h"
#include "Sofar.h"
#include "Settings.h"
#include "Log.h"
#include "Timing.h"

namespace
{
	constexpr uint32_t KNOWN_BAUD_RATES[] = { 9600, 115200, 19200, 57600, 38400, 14400, 4800 };
	constexpr size_t KNOWN_BAUD_RATE_COUNT = sizeof(KNOWN_BAUD_RATES) / sizeof(KNOWN_BAUD_RATES[0]);
	constexpr uint32_t BAUD_ATTEMPT_INTERVAL_MS = 2000;		// Keeps the panel responsive with no inverter
	constexpr uint32_t SNAPSHOT_INTERVAL_MS = 5000;
	constexpr uint32_t LED_FLASH_MS = 30;

	bool isOnline = false;
	size_t baudIndex = 0;
	Interval baudTimer(BAUD_ATTEMPT_INTERVAL_MS, true);
	Interval snapshotTimer(SNAPSHOT_INTERVAL_MS, true);
	uint32_t ledOnAt = 0;
	bool ledOn = false;

	inverter::Snapshot snap;
	char status[40] = "Starting";
	uint8_t model = sofar::MODEL_ME3000SP;		// What the readings are taken as (Settings::model)

	uint16_t healthRegisterFor(uint8_t m)
	{
		return m == sofar::MODEL_HYD_G3 ? sofar::G3_REG_RUN_STATE : HEALTH_CHECK_REGISTER;
	}

	void setLed(bool on)
	{
		digitalWrite(PIN_STATUS_LED, (on == STATUS_LED_ACTIVE_HIGH) ? HIGH : LOW);
		ledOn = on;
	}

	bool ok(ModbusResult r)
	{
		if (r != ModbusResult::ok)
		{
			snprintf(status, sizeof(status), "%s", modbusResultShort(r));
			return false;
		}
		return true;
	}

	void tryNextBaudRate()
	{
		const uint32_t baud = INVERTER_BAUD_RATE ? INVERTER_BAUD_RATE : KNOWN_BAUD_RATES[baudIndex];
		baudIndex = (baudIndex + 1) % KNOWN_BAUD_RATE_COUNT;
		LOGF("Trying inverter at %lu baud", static_cast<unsigned long>(baud));

		bus::setBaudRate(baud);
		uint16_t value;
		bus::setSearching(true);
		const ModbusResult r = bus::read(healthRegisterFor(model), 1, &value, false);
		bus::setSearching(false);
		if (r == ModbusResult::ok)
		{
			LOGF("Inverter answered at %lu baud", static_cast<unsigned long>(baud));
			isOnline = true;
			snprintf(status, sizeof(status), "Online %lu baud", static_cast<unsigned long>(baud));
			inverter::flashLed();
		}
		else
		{
			snprintf(status, sizeof(status), "Search %lu: %s", static_cast<unsigned long>(baud), modbusResultShort(r));
		}
	}

	bool shortReads = false;		// The inverter refused the long read: use the four short ones

	// Values for 0x0200-0x0239, from one long read or four short ones.  Registers outside the
	// short reads are left at 0.
	bool readBlock(uint16_t* v)
	{
		using namespace sofar;
		memset(v, 0, REG_BLOCK_COUNT * sizeof(uint16_t));
		ModbusResult longRead = ModbusResult::ok;
		if (!shortReads)
		{
			longRead = bus::read(REG_BLOCK_START, REG_BLOCK_COUNT, v);
			if (longRead == ModbusResult::ok) return true;
		}
		// Refused or unanswered (some inverters ignore reads they don't like): the short reads.
		struct Part { uint16_t start, count; };
		static const Part PARTS[] = { { 0x0200, 0x18 }, { 0x022A, 3 }, { 0x0238, 2 } };	// 0x0200-0x0217, ...
		for (const Part& p : PARTS)
		{
			if (!ok(bus::read(p.start, p.count, &v[p.start - REG_BLOCK_START]))) return false;
		}
		if (!shortReads)
		{
			LOGF("Inverter: a %u-register read of 0x%04X failed (%s) but short reads work - using them from now on",
				 REG_BLOCK_COUNT, REG_BLOCK_START, modbusResultName(longRead));
			shortReads = true;
		}
		return true;
	}

	// A hybrid's running state, as the ME3000SP's list (sofar::RunState), so battery control works
	// the same on every model: "normal" becomes charging / discharging / waiting by the battery.
	uint16_t fromHybridState(uint16_t state, int32_t batteryWatts)
	{
		using namespace sofar;
		// HYD-ES state 6: "normal1" in Colin McGerty's Sofar2mqtt (his hybrid build called it
		// discharging, and 2 charging); on the EP/KTL 6 is "upgrading".  Treated as normal here.
		if (state == 6 && model == MODEL_HYD_ES) state = HYB_NORMAL;
		switch (state)
		{
		case HYB_WAITING: return RUN_WAITING;
		case HYB_CHECKING: return RUN_CHECK_CHARGE;
		case HYB_NORMAL: return batteryWatts >= 50 ? RUN_CHARGING : batteryWatts <= -50 ? RUN_DISCHARGING : RUN_WAITING;
		case HYB_EPS: return RUN_EPS;
		case HYB_SELF_CHARGING: return RUN_CHARGING;
		case HYB_PERMANENT_FAULT: return RUN_PERMANENT_FAULT;
		default: return RUN_FAULT;		// Fault, upgrading, unknown: nothing to send to
		}
	}

	// ME3000SP and HYD-ES: the 0x0200 block.
	bool readStorageBlock(inverter::Snapshot& next)
	{
		using namespace sofar;
		uint16_t v[REG_BLOCK_COUNT];
		if (!readBlock(v)) return false;
		auto u = [&](uint16_t reg) -> int32_t { return v[reg - REG_BLOCK_START]; };
		auto s16 = [&](uint16_t reg) -> int32_t { return static_cast<int16_t>(v[reg - REG_BLOCK_START]); };
		next.rawState = static_cast<uint16_t>(u(REG_RUN_STATE));
		for (uint16_t i = 0; i < REG_FAULT_COUNT; i++) next.fault |= u(REG_FAULT_1 + i) != 0;
		next.socPercent = static_cast<uint16_t>(u(REG_SOC));
		next.batteryWatts = s16(REG_BATTERY_POWER) * 10;
		next.gridWatts = s16(REG_GRID_POWER) * 10;
		next.loadWatts = u(REG_LOAD_POWER) * 10;
		next.solarWatts = u(REG_SOLAR_POWER) * 10;
		next.gridDeciVolts = u(REG_GRID_VOLTS);
		// 0.01 V on the ME3000SP (survey), 0.1 V on the HYD-ES (Igor's fix "me3000 bat volt calculation")
		next.batteryCentiVolts = u(REG_BATTERY_VOLTS) * (model == MODEL_HYD_ES ? 10 : 1);
		next.batteryTemp = static_cast<int16_t>(s16(REG_BATTERY_TEMP));
		next.inverterTemp = static_cast<int16_t>(s16(REG_INVERTER_TEMP));
		next.countdownSeconds = static_cast<uint16_t>(u(REG_COUNTDOWN));
		next.importTodayCentiKwh = static_cast<uint16_t>(u(REG_IMPORT_TODAY));
		next.exportTodayCentiKwh = static_cast<uint16_t>(u(REG_EXPORT_TODAY));
		next.runState = model == MODEL_HYD_ES ? fromHybridState(next.rawState, next.batteryWatts) : next.rawState;
		return true;
	}

	// HYD EP / KTL ("G3"): blocks at 0x0404, 0x0484, 0x0604, plus PV and energy (optional).
	bool readG3(inverter::Snapshot& next)
	{
		using namespace sofar;
		uint16_t sys[G3_SYSTEM_COUNT], grid[G3_GRID_COUNT], bat[G3_BATTERY_COUNT];
		if (!ok(bus::read(G3_REG_SYSTEM, G3_SYSTEM_COUNT, sys))) return false;
		if (!ok(bus::read(G3_REG_GRID, G3_GRID_COUNT, grid))) return false;
		if (!ok(bus::read(G3_REG_BATTERY, G3_BATTERY_COUNT, bat))) return false;
		auto s16 = [](uint16_t v) -> int32_t { return static_cast<int16_t>(v); };
		next.rawState = sys[G3_REG_RUN_STATE - G3_REG_SYSTEM];
		next.inverterTemp = static_cast<int16_t>(s16(sys[G3_REG_INVERTER_TEMP - G3_REG_SYSTEM]));
		next.gridWatts = s16(grid[G3_REG_GRID_POWER - G3_REG_GRID]) * 10;
		next.gridDeciVolts = grid[G3_REG_GRID_VOLTS - G3_REG_GRID];
		next.loadWatts = s16(grid[G3_REG_LOAD_POWER - G3_REG_GRID]) * 10;
		next.batteryCentiVolts = bat[0] * 10;
		next.batteryWatts = s16(bat[2]) * 10;
		next.batteryTemp = static_cast<int16_t>(s16(bat[3]));
		next.socPercent = bat[4];
		uint16_t pv = 0;
		if (bus::read(G3_REG_SOLAR_POWER, 1, &pv) == ModbusResult::ok) next.solarWatts = pv * 100;
		uint16_t e[G3_ENERGY_COUNT];
		if (bus::read(G3_REG_ENERGY, G3_ENERGY_COUNT, e) == ModbusResult::ok)
		{
			next.importTodayCentiKwh = static_cast<uint16_t>((static_cast<uint32_t>(e[0]) << 16) | e[1]);
			next.exportTodayCentiKwh = static_cast<uint16_t>((static_cast<uint32_t>(e[4]) << 16) | e[5]);
		}
		next.fault = next.rawState == HYB_FAULT || next.rawState == HYB_PERMANENT_FAULT;
		next.runState = fromHybridState(next.rawState, next.batteryWatts);
		return true;
	}

	void refreshSnapshot()
	{
		inverter::Snapshot next;
		inverter::flashLed();
		const bool got = model == sofar::MODEL_HYD_G3 ? readG3(next) : readStorageBlock(next);
		if (!got)
		{
			snap.valid = false;
			return;
		}
		next.valid = true;
		next.takenAt = millis();
		if (next.rawState != snap.rawState || !snap.valid)
		{
			LOGF("Inverter: %s, %u%%, battery %ldW", inverter::stateText(next), next.socPercent,
				 static_cast<long>(next.batteryWatts));
		}
		snap = next;
		snprintf(status, sizeof(status), "Online %lu baud", static_cast<unsigned long>(bus::baudRate()));
	}

	// A different model chosen: start again (its own health register, its own readings).
	void useModel(uint8_t m)
	{
		model = m < sofar::MODEL_COUNT ? m : static_cast<uint8_t>(sofar::MODEL_ME3000SP);
		bus::setHealthRegister(healthRegisterFor(model));
		shortReads = false;
		snap = inverter::Snapshot();
	}
}

namespace inverter
{
	void begin()
	{
		pinMode(PIN_STATUS_LED, OUTPUT);
		setLed(false);
		bus::begin(INVERTER_BAUD_RATE ? INVERTER_BAUD_RATE : KNOWN_BAUD_RATES[0]);
		useModel(settings::get().model);
		LOGF("Inverter model: %s", modelName(model));
	}

	void loop()
	{
		const uint32_t now = millis();
		if (settings::get().model != model)
		{
			useModel(settings::get().model);
			LOGF("Inverter model now %s: reading it afresh", modelName(model));
			refreshSoon();
		}
		if (ledOn && now - ledOnAt >= LED_FLASH_MS)
		{
			setLed(false);
		}
		if (!isOnline)
		{
			if (baudTimer.due())
			{
				tryNextBaudRate();
			}
			return;
		}
		if (snapshotTimer.due())
		{
			refreshSnapshot();
		}
	}

	bool online() { return isOnline && !bus::paused(); }
	const char* serialNumber() { return ""; }
	const char* statusText() { return status; }
	const Snapshot& snapshot() { return snap; }
	void refreshSoon() { snapshotTimer = Interval(SNAPSHOT_INTERVAL_MS, true); }

	// ME3000SP running states (Sofar's 2017 document; Sofar.h).  "Waiting" is also standby.
	const char* runStateName(uint16_t state)
	{
		static const char* const NAMES[] = { "Waiting", "Check charge", "Charging", "Check dischg", "Discharging", "EPS", "Fault", "Perm. fault" };
		return state < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[state] : "Unknown";
	}

	// For the display: the model's own name for its state ("Normal" on a hybrid shows whether
	// the battery is charging or discharging).
	const char* stateText(const Snapshot& s)
	{
		if (model == sofar::MODEL_ME3000SP) return runStateName(s.rawState);
		if (s.rawState == sofar::HYB_NORMAL || (model == sofar::MODEL_HYD_ES && s.rawState == 6))
		{
			return s.runState == sofar::RUN_CHARGING ? "Charging" : s.runState == sofar::RUN_DISCHARGING ? "Discharging" : "Normal";
		}
		static const char* const NAMES[] = { "Waiting", "Checking", "Normal", "EPS", "Fault", "Perm. fault", "Upgrading", "Self-charge" };
		return s.rawState < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[s.rawState] : "Unknown";
	}

	const char* modelName(uint8_t m)
	{
		static const char* const NAMES[] = { "ME3000SP", "HYD-ES", "HYD EP/KTL" };
		return m < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[m] : "?";
	}

	uint8_t currentModel() { return model; }

	// Sofar's 0x42 passive commands: the ME3000SP and HYD-ES.  The EP/KTL ("G3") has its own
	// write-register control, unfinished in Sofar2mqtt and untested: the box doesn't send it.
	bool passiveSupported() { return model != sofar::MODEL_HYD_G3; }

	void flashLed()
	{
		setLed(true);
		ledOnAt = millis();
	}
}
