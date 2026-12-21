#include "Inverter.h"

#include "config.h"
#include "pins.h"
#include "Bus.h"
#include "Log.h"
#include "Timing.h"

namespace
{
	constexpr uint32_t KNOWN_BAUD_RATES[] = { 9600, 115200, 19200, 57600, 38400, 14400, 4800 };
	constexpr size_t KNOWN_BAUD_RATE_COUNT = sizeof(KNOWN_BAUD_RATES) / sizeof(KNOWN_BAUD_RATES[0]);
	constexpr uint32_t BAUD_ATTEMPT_INTERVAL_MS = 2000;		// Keeps the panel responsive with no inverter
	constexpr uint32_t SNAPSHOT_INTERVAL_MS = 5000;
	constexpr uint32_t LED_FLASH_MS = 30;

	// PROVISIONAL (Sofar2mqtt, ME3000SP)
	constexpr uint16_t REG_RUN_STATE = 0x0200;
	constexpr uint16_t REG_BATTERY_W = 0x020D;
	constexpr uint16_t REG_SOC = 0x0210;
	constexpr uint16_t REG_GRID_W = 0x0212;
	constexpr uint16_t REG_LOAD_W = 0x0213;
	constexpr uint16_t REG_PV_W = 0x0215;
	constexpr int32_t POWER_SCALE = 10;		// Sofar2mqtt multiplied battery power by 10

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

	// Stops at the first failure, so an unplugged cable costs one timeout.
	void refreshSnapshot()
	{
		inverter::Snapshot next;
		int32_t v = 0;
		inverter::flashLed();
		if (!ok(bus::readUInt16(REG_RUN_STATE, v))) { snap.valid = false; return; }
		next.runState = static_cast<uint16_t>(v);
		if (!ok(bus::readUInt16(REG_SOC, v))) { snap.valid = false; return; }
		next.socPercent = static_cast<uint16_t>(v);
		if (!ok(bus::readInt16(REG_BATTERY_W, v))) { snap.valid = false; return; }
		next.batteryWatts = v * POWER_SCALE;
		if (!ok(bus::readInt16(REG_GRID_W, v))) { snap.valid = false; return; }
		next.gridWatts = v * POWER_SCALE;
		if (!ok(bus::readInt16(REG_LOAD_W, v))) { snap.valid = false; return; }
		next.loadWatts = v * POWER_SCALE;
		if (!ok(bus::readUInt16(REG_PV_W, v))) { snap.valid = false; return; }
		next.solarWatts = v * POWER_SCALE;
		next.valid = true;
		next.takenAt = millis();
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

	// ME3000SP running states (Sofar2mqtt).  PROVISIONAL.
	const char* runStateName(uint16_t state)
	{
		static const char* const NAMES[] = { "Waiting", "Checking", "Charging", "Check dischg", "Discharging", "EPS", "Fault", "Perm. fault" };
		return state < sizeof(NAMES) / sizeof(NAMES[0]) ? NAMES[state] : "Unknown";
	}

	void flashLed()
	{
		setLed(true);
		ledOnAt = millis();
	}
}
