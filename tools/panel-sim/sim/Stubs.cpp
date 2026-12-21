/*
Stubs.cpp - simulator-only stand-ins for the modules the real Ui.cpp calls, returning what a
healthy ME3000SP install might look like (PROVISIONAL figures).  Nothing here talks to hardware or the network.
*/
#include <deque>
#include <map>

#include "Sim.h"
#include "Settings.h"
#include "Bus.h"
#include "CtRelay.h"
#include "Display.h"
#include "EthBridge.h"
#include "Inverter.h"
#include "ModbusTcp.h"
#include "Net.h"
#include "NetLog.h"

SerialShim Serial;
EspShim ESP;
WiFiShim WiFi;

namespace sim
{
	uint32_t nowMs = 0;
	uint8_t shown[W * H] = {};
	bool captureBusy = false;
	std::deque<KeyEvent> keys;

	void pushKey(Key key, bool repeat, uint32_t heldMs) { keys.push_back({ key, repeat, heldMs }); }

	// 18 Dec 2026 14:32:05 UTC when the simulated clock started.
	constexpr time_t START_EPOCH = 1797604325;
	uint32_t startMs = 0;
	void setStart(uint32_t ms) { startMs = ms; }
	time_t epochNow() { return START_EPOCH + static_cast<time_t>((nowMs - startMs) / 1000); }
}

// The clock page shows time(nullptr) as the internet time: make it the simulated time.
extern "C" time_t time(time_t* t)
{
	const time_t now = sim::epochNow();
	if (t) *t = now;
	return now;
}

void logPrintf(const char* fmt, ...)
{
	(void)fmt;		// Quiet: the panel's LOGF lines aren't wanted in the tour output
}

const char* modbusResultName(ModbusResult r) { return r == ModbusResult::ok ? "ok" : "failed"; }
const char* modbusResultShort(ModbusResult r) { return r == ModbusResult::ok ? "OK" : "NO-RSP"; }

// ---------------------------------------------------------------------------------------------
// Display and buttons
// ---------------------------------------------------------------------------------------------
namespace
{
	Adafruit_SH1106G oled;
	bool isAwake = true;
}

namespace display
{
	void begin() {}
	bool present() { return true; }
	Adafruit_SH1106G& gfx() { return oled; }
	void show() { if (isAwake) oled.display(); }
	void setAwake(bool awake) { isAwake = awake; }
	bool awake() { return isAwake; }
	void showOta(const char*, int) {}
}

namespace buttons
{
	void begin() {}
	bool next(KeyEvent& e)
	{
		if (sim::keys.empty()) return false;
		e = sim::keys.front();
		sim::keys.pop_front();
		return true;
	}
	const char* name(Key key)
	{
		switch (key)
		{
		case Key::up: return "UP";
		case Key::down: return "DOWN";
		case Key::left: return "LEFT";
		case Key::right: return "RIGHT";
		case Key::mid: return "MID";
		case Key::set: return "SET";
		case Key::back: return "BACK";
		}
		return "?";
	}
}

// ---------------------------------------------------------------------------------------------
// The inverter's registers, the snapshot, the relay
// ---------------------------------------------------------------------------------------------
namespace
{
	std::map<uint16_t, uint16_t> regs;
	bus::Stats busStats;
	inverter::Snapshot snap;

	struct RegInit
	{
		RegInit()
		{
			busStats.transactions = 18234;
			busStats.cacheHits = 61407;
		}
	} regInit;
}

namespace bus
{
	void begin(uint32_t) {}
	void setBaudRate(uint32_t) {}
	uint32_t baudRate() { return 9600; }
	ModbusResult read(uint16_t start, uint16_t count, uint16_t* values, bool, uint8_t*)
	{
		for (uint16_t i = 0; i < count; i++) values[i] = regs[start + i];
		busStats.transactions++;
		return ModbusResult::ok;
	}
	ModbusResult writeSingle(uint16_t reg, uint16_t value, uint8_t*) { regs[reg] = value; return ModbusResult::ok; }
	ModbusResult writeMultiple(uint16_t start, const uint16_t* values, uint16_t count, uint8_t*)
	{
		for (uint16_t i = 0; i < count; i++) regs[start + i] = values[i];
		return ModbusResult::ok;
	}
	ModbusResult readInt16(uint16_t reg, int32_t& out) { out = static_cast<int16_t>(regs[reg]); return ModbusResult::ok; }
	ModbusResult readUInt16(uint16_t reg, int32_t& out) { out = regs[reg]; return ModbusResult::ok; }
	ModbusResult readInt32(uint16_t reg, int32_t& out) { out = static_cast<int32_t>((regs[reg] << 16) | regs[reg + 1]); return ModbusResult::ok; }
	void setRelay(uint32_t) {}
	bool relaying() { return false; }
	void setSearching(bool) {}
	bool paused() { return false; }
	void clearCache() {}
	const Stats& stats() { return busStats; }
	size_t cachedRegisters() { return 24; }
}

namespace inverter
{
	void begin()
	{
		snap.valid = true;
		snap.runState = 4;		// Discharging
		snap.socPercent = 64;
		snap.batteryWatts = 1240;
		snap.gridWatts = 80;
		snap.solarWatts = 1650;
		snap.loadWatts = 2970;
	}
	void loop() {}
	bool online() { return true; }
	const char* serialNumber() { return ""; }
	const char* statusText() { return "Online 9600 baud"; }
	const Snapshot& snapshot() { snap.takenAt = millis(); return snap; }
	const char* runStateName(uint16_t state)
	{
		static const char* const NAMES[] = { "Waiting", "Checking", "Charging", "Check dischg", "Discharging", "EPS", "Fault", "Perm. fault" };
		return state < 8 ? NAMES[state] : "Unknown";
	}
	void flashLed() {}
}

namespace ctrelay
{
	void begin() {}
	void apply() {}
	bool on() { return settings::get().ctRelay; }
}

namespace bridge
{
	void begin() {}
	void loop() {}
	bool started() { return false; }
	bool linkUp() { return false; }
	IPAddress clientIp() { return IPAddress(0, 0, 0, 0); }
	void setForwarding(bool) {}
}

namespace modbustcp
{
	void begin() {}
	void loop() {}
	State state() { return State::gateway; }
	const char* stateName() { return "gateway"; }
	uint8_t clientCount() { return 1; }
}

namespace net
{
	void begin() {}
	void loop() {}
	void serviceOta() {}
	bool wifiConnected() { return true; }
	bool otaInProgress() { return false; }
	const char* hostname() { return "SofarRTU2TCP"; }
	const char* ssid() { return "HomeWiFi"; }
	const char* builtInSsid() { return "HomeWiFi"; }
	bool onBuiltIn() { return true; }
	bool hasSaved() { return false; }
	uint8_t scan(Network* out, uint8_t max)
	{
		const Network list[] = { { "HomeWiFi", -48, false }, { "HomeWiFi-5G", -61, false }, { "Neighbours", -80, false } };
		uint8_t n = 0;
		for (; n < max && n < 3; n++) out[n] = list[n];
		return n;
	}
	void join(const char*, const char*, const char*) {}
	Join joinState() { return Join::none; }
	uint32_t joinSeconds() { return 0; }
	const char* joinSsid() { return ""; }
	void forget() {}
}
