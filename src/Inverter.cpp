#include "Inverter.h"

#include "config.h"
#include "pins.h"
#include "Bus.h"
#include "Sofar.h"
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
		const ModbusResult r = bus::read(HEALTH_CHECK_REGISTER, 1, &value, false);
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

	void refreshSnapshot()
	{
		using namespace sofar;
		uint16_t v[REG_BLOCK_COUNT];
		inverter::flashLed();
		if (!readBlock(v))
		{
			snap.valid = false;
			return;
		}
		auto u = [&](uint16_t reg) -> int32_t { return v[reg - REG_BLOCK_START]; };
		auto s16 = [&](uint16_t reg) -> int32_t { return static_cast<int16_t>(v[reg - REG_BLOCK_START]); };
		inverter::Snapshot next;
		next.runState = static_cast<uint16_t>(u(REG_RUN_STATE));
		for (uint16_t i = 0; i < REG_FAULT_COUNT; i++) next.fault |= u(REG_FAULT_1 + i) != 0;
		next.socPercent = static_cast<uint16_t>(u(REG_SOC));
		next.batteryWatts = s16(REG_BATTERY_POWER) * 10;
		next.gridWatts = s16(REG_GRID_POWER) * 10;
		next.loadWatts = u(REG_LOAD_POWER) * 10;
		next.solarWatts = u(REG_SOLAR_POWER) * 10;
		next.gridDeciVolts = u(REG_GRID_VOLTS);
		next.batteryCentiVolts = u(REG_BATTERY_VOLTS);
		next.batteryTemp = static_cast<int16_t>(s16(REG_BATTERY_TEMP));
		next.inverterTemp = static_cast<int16_t>(s16(REG_INVERTER_TEMP));
		next.countdownSeconds = static_cast<uint16_t>(u(REG_COUNTDOWN));
		next.importTodayCentiKwh = static_cast<uint16_t>(u(REG_IMPORT_TODAY));
		next.exportTodayCentiKwh = static_cast<uint16_t>(u(REG_EXPORT_TODAY));
		next.valid = true;
		next.takenAt = millis();
		if (next.runState != snap.runState || !snap.valid)
		{
			LOGF("Inverter: %s, %u%%, battery %ldW", inverter::runStateName(next.runState), next.socPercent,
				 static_cast<long>(next.batteryWatts));
		}
		snap = next;
		snprintf(status, sizeof(status), "Online %lu baud", static_cast<unsigned long>(bus::baudRate()));
	}
}

namespace inverter
{
	void begin()
	{
		pinMode(PIN_STATUS_LED, OUTPUT);
		setLed(false);
		bus::begin(INVERTER_BAUD_RATE ? INVERTER_BAUD_RATE : KNOWN_BAUD_RATES[0]);
	}

	void loop()
	{
		const uint32_t now = millis();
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

	void flashLed()
	{
		setLed(true);
		ledOnAt = millis();
	}
}
