/*
test.cpp - runs the REAL src/Control.cpp and src/Settings.cpp on a Mac against a fake ME3000SP, and
checks the schedule does what it should: the Economy 7 night (BST and GMT), holding at the target,
the inverter refusing (not in Passive mode), manual override, discharge floors, windows across
midnight, the inverter dropping off the bus, and the Modbus TCP control registers.

The fake inverter follows Sofar's documents (docs/REGISTERS.md): 0x42 replies "fn, 2, status word"
(low byte result: 0 accepted, 1 not in Passive mode, 3 busy; high byte flags: full, flat...), the
0x49 heartbeat is answered, and like the real thing the charge level stops at 99% with the
battery full.

	tools/control-test/build.sh
*/
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "Arduino.h"
#include "Bus.h"
#include "Control.h"
#include "CtRelay.h"
#include "Inverter.h"
#include "Settings.h"
#include "Sofar.h"
#include "TimeZones.h"

SerialShim Serial;
EspShim ESP;

namespace sim
{
	uint32_t nowMs = 1;
	uint8_t shown[128 * 64] = {};
	bool captureBusy = false;
	void onShow() {}
	time_t epochBase = 0;		// UTC at nowMs = 0
	time_t epochNow() { return epochBase + static_cast<time_t>(nowMs / 1000); }
}

extern "C" time_t time(time_t* t)
{
	const time_t now = sim::epochNow();
	if (t) *t = now;
	return now;
}

// ---- The log: printed with local time, and kept for checks ----
namespace
{
	std::vector<std::string> logLines;
	bool echo = true;

	std::string localClock()
	{
		const time_t t = sim::epochNow();
		struct tm l;
		localtime_r(&t, &l);
		char b[32];
		strftime(b, sizeof(b), "%H:%M:%S %Z", &l);
		return b;
	}
}

void logPrintf(const char* fmt, ...)
{
	char buf[256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	std::string line = buf;
	while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
	logLines.push_back(line);
	if (echo) printf("    [%s] %s\n", localClock().c_str(), line.c_str());
}

const char* modbusResultName(ModbusResult r) { return r == ModbusResult::ok ? "ok" : r == ModbusResult::noResponse ? "noResponse" : "failed"; }
const char* modbusResultShort(ModbusResult r) { return r == ModbusResult::ok ? "OK" : "NO-RSP"; }

// ---- The fake ME3000SP ----
namespace fake
{
	bool passive = true;			// Work mode on its screen
	bool passiveModel = true;		// The model takes 0x42 (not the HYD EP/KTL)
	bool online = true;
	double soc = 40;
	uint16_t cmd = sofar::CMD_STANDBY;
	uint16_t watts = 0;
	uint16_t countdown = 0;
	int commands = 0;
	int heartbeats = 0;
	std::vector<std::string> sent;	// "Charge 2000" etc., with the local time

	const char* name(uint16_t c)
	{
		switch (c)
		{
		case sofar::CMD_STANDBY: return "Standby";
		case sofar::CMD_DISCHARGE: return "Discharge";
		case sofar::CMD_CHARGE: return "Charge";
		case sofar::CMD_AUTO: return "Auto";
		}
		return "?";
	}

	int load = 400;					// House, W
	int solar = 0;					// The AC-coupled PV, W
	constexpr double HW_FLOOR = 5;	// The inverter's own depth of discharge
	constexpr double FULL = 99;		// Where the ME3000SP's charge level stops

	// Battery power (+ charging) for the current command, sun and load.
	int batteryWatts()
	{
		const int net = solar - load;
		switch (cmd)
		{
		case sofar::CMD_CHARGE: return soc >= FULL ? 0 : watts;
		case sofar::CMD_DISCHARGE: return soc <= HW_FLOOR ? 0 : -static_cast<int>(watts);
		case sofar::CMD_AUTO:
			if (net > 0) return soc >= FULL ? 0 : net;		// Surplus into the battery
			return soc <= HW_FLOOR ? 0 : net;				// Battery covers the house
		default: return 0;									// Standby
		}
	}
	int gridWatts() { return solar - load - batteryWatts(); }	// + exporting

	uint16_t runState()
	{
		const int b = batteryWatts();
		if (b > 0) return sofar::RUN_CHARGING;
		if (b < 0) return sofar::RUN_DISCHARGING;
		return sofar::RUN_WAITING;
	}

	// One simulated second: 4.8 kWh battery.
	void second()
	{
		soc += batteryWatts() / 3600.0 / 4800.0 * 100.0;
		if (soc > FULL) soc = FULL;
		if (soc < 0) soc = 0;
	}
}

namespace
{
	inverter::Snapshot snap;
}

namespace inverter
{
	bool online() { return fake::online; }
	const Snapshot& snapshot()
	{
		snap.valid = fake::online;
		snap.socPercent = static_cast<uint16_t>(std::floor(fake::soc));
		snap.runState = fake::runState();
		snap.batteryWatts = fake::batteryWatts();
		snap.gridWatts = fake::gridWatts();
		snap.countdownSeconds = fake::countdown;
		snap.takenAt = millis();
		return snap;
	}
	const char* runStateName(uint16_t s)
	{
		static const char* const N[] = { "Waiting", "Check charge", "Charging", "Check dischg", "Discharging", "EPS", "Fault", "Perm. fault" };
		return s < 8 ? N[s] : "Unknown";
	}
	void refreshSoon() {}
	void flashLed() {}
	bool passiveSupported() { return fake::passiveModel; }
}

namespace ctrelay
{
	int applied = 0;
	void begin() {}
	void apply() { applied++; control::scheduleChanged(); }
	bool on() { return settings::get().relayFitted && settings::get().ctRelay; }
}

namespace bus
{
	ModbusResult command(const uint8_t* req, size_t len, uint8_t* reply, size_t& replyLength, bool, uint8_t*)
	{
		replyLength = 0;
		if (!fake::online) return ModbusResult::noResponse;
		if (req[0] == sofar::FN_HEARTBEAT && len == 5)
		{
			fake::heartbeats++;
			const uint8_t r[] = { sofar::FN_HEARTBEAT, 2, 0, 0 };
			memcpy(reply, r, 4);
			replyLength = 4;
			return ModbusResult::ok;
		}
		if (req[0] != sofar::FN_PASSIVE || len != 5) return ModbusResult::exception;
		fake::commands++;
		const uint16_t c = static_cast<uint16_t>((req[1] << 8) | req[2]);
		const uint16_t v = static_cast<uint16_t>((req[3] << 8) | req[4]);
		uint8_t result = sofar::PASSIVE_ACCEPTED, flags = 0;
		if (!fake::passive) result = sofar::PASSIVE_NOT_PASSIVE;
		else if ((c == sofar::CMD_CHARGE || c == sofar::CMD_DISCHARGE) && v > 3000) result = sofar::PASSIVE_INVALID;
		else
		{
			fake::cmd = c;
			fake::watts = (c == sofar::CMD_CHARGE || c == sofar::CMD_DISCHARGE) ? v : 0;
			if (fake::soc >= 99) flags |= sofar::FLAG_FULL;
			else flags |= sofar::FLAG_CHARGE_ENABLED;
			if (fake::soc <= 10) flags |= sofar::FLAG_FLAT;
			else flags |= sofar::FLAG_DISCHARGE_ENABLED;
			if ((c == sofar::CMD_CHARGE && fake::soc >= 99) || (c == sofar::CMD_DISCHARGE && fake::soc <= 10)) result = sofar::PASSIVE_BUSY;
		}
		char line[96];
		snprintf(line, sizeof(line), "%s %s %u -> %u", localClock().c_str(), fake::name(c), (c == sofar::CMD_CHARGE || c == sofar::CMD_DISCHARGE) ? v : 0, result);
		fake::sent.push_back(line);
		const uint8_t r[] = { sofar::FN_PASSIVE, 2, flags, result };
		memcpy(reply, r, 4);
		replyLength = 4;
		return ModbusResult::ok;
	}
}

// ---- Test helpers ----
namespace
{
	int failures = 0, checks = 0;

	void check(bool ok, const char* what)
	{
		checks++;
		if (!ok) failures++;
		printf("  %s  %s\n", ok ? "PASS" : "FAIL", what);
	}

	// Run the box for this many simulated seconds (100ms ticks, like the real loop but cheaper).
	void run(uint32_t seconds)
	{
		for (uint32_t s = 0; s < seconds; s++)
		{
			for (int t = 0; t < 10; t++)
			{
				sim::nowMs += 100;
				control::loop();
			}
			fake::second();
		}
	}

	// Set the simulated clock so that local time is hh:mm on the given date.
	void setLocal(int year, int month, int day, int hh, int mm)
	{
		struct tm l = {};
		l.tm_year = year - 1900;
		l.tm_mon = month - 1;
		l.tm_mday = day;
		l.tm_hour = hh;
		l.tm_min = mm;
		l.tm_isdst = -1;
		const time_t want = mktime(&l);
		sim::epochBase = want - static_cast<time_t>(sim::nowMs / 1000);
	}

	void runUntilLocal(int hh, int mm)
	{
		for (int guard = 0; guard < 48 * 60; guard++)
		{
			uint16_t m = 0;
			control::localMinutes(m);
			if (m == hh * 60 + mm) return;
			run(60 - static_cast<uint32_t>(sim::epochNow() % 60));
		}
	}

	size_t sentCount() { return fake::sent.size(); }
	std::string lastSent() { return fake::sent.empty() ? "" : fake::sent.back(); }
	bool lastIs(const char* what) { return lastSent().find(what) != std::string::npos; }
	void section(const char* name) { printf("\n== %s ==\n", name); }

	void freshInverter(double soc, int solar = 0, int load = 400)
	{
		fake::solar = solar;
		fake::load = load;
		fake::passive = true;
		fake::online = true;
		fake::soc = soc;
		fake::cmd = sofar::CMD_AUTO;
		fake::watts = 0;
	}

	void useZone(const char* zone)
	{
		setenv("TZ", timezones::posixFor(zone), 1);
		tzset();
	}
}

int main()
{
	useZone("Europe/London");
	settings::begin();
	control::begin();

	// ---------------------------------------------------------------------------------------
	section("Control off (the default): the box sends nothing");
	setLocal(2027, 6, 14, 23, 0);
	freshInverter(40);
	run(3 * 3600);
	check(sentCount() == 0 && fake::heartbeats == 0, "no commands and no heartbeats in 3 hours");
	check(!settings::get().control, "control is off by default");
	const Period& c1 = settings::get().charge[0];
	check(c1.enabled && c1.start == 30 && c1.end == 450 && c1.watts == 2000 && c1.soc == 100,
		  "default Charge 1 is Economy 7: 00:30-07:30, 2000 W, to 100%");
	check(settings::get().maxSoc == 100 && settings::get().minSoc == 20, "default limits 100% / 20% (the inverter's own floor)");
	// The scenarios below were written around a 10% floor; the value is arbitrary, so keep it.
	settings::get().minSoc = 10;

	// ---------------------------------------------------------------------------------------
	section("Economy 7 night in summer, with Europe/London chosen (BST): 23:00 -> 08:00");
	setLocal(2027, 6, 14, 23, 0);
	freshInverter(40);
	control::setEnabled(true);
	run(5);
	check(lastIs("Auto"), "turning control on outside a period sends Auto at once");
	const size_t afterOn = sentCount();
	const int beatsBefore = fake::heartbeats;
	const time_t beatsFrom = sim::epochNow();
	runUntilLocal(0, 29);
	check(sentCount() == afterOn, "nothing more sent before 00:30 (no chatter)");
	const long expectedBeats = static_cast<long>(sim::epochNow() - beatsFrom) / 10;
	printf("  (%d heartbeats in %ld s)\n", fake::heartbeats - beatsBefore, static_cast<long>(sim::epochNow() - beatsFrom));
	check(std::labs(fake::heartbeats - beatsBefore - expectedBeats) <= 1, "heartbeat every 10 s");
	runUntilLocal(0, 31);
	check(lastIs("Charge 2000"), "00:30 local (23:30 UTC in BST): Charge 2000 W");
	check(lastSent().find("00:30") != std::string::npos, "...sent within the first minute of the window");
	run(4 * 3600);	// 04:31: 40% -> 99% takes ~1.4 h at 2 kW into 4.8 kWh
	check(lastIs("Standby"), "battery full (stuck at 99%, inverter says FULL): Standby - holding");
	check(control::status().held, "status says held");
	check(fake::runState() == sofar::RUN_WAITING, "inverter idle: the house runs from the grid");
	const size_t heldAt = sentCount();
	runUntilLocal(7, 29);
	check(sentCount() == heldAt, "held until the window ends - no commands while holding");
	check(fake::soc >= 99, "battery still full at 07:29 (nothing discharged in the cheap window)");
	runUntilLocal(7, 31);
	check(lastIs("Auto"), "07:30: Auto (normal self-use)");
	runUntilLocal(8, 0);
	printf("  Commands sent tonight:\n");
	for (const std::string& s : fake::sent) printf("    %s\n", s.c_str());
	check(sentCount() <= 6, "a handful of commands all night");

	// ---------------------------------------------------------------------------------------
	section("Winter, Europe/London (GMT): the window follows local time");
	fake::sent.clear();
	setLocal(2027, 1, 18, 0, 20);
	freshInverter(60);
	control::scheduleChanged();
	run(5);
	runUntilLocal(0, 31);
	check(lastIs("Charge 2000") && lastSent().find("00:30:") != std::string::npos && lastSent().find("GMT") != std::string::npos,
		  "00:30 GMT: Charge");

	// ---------------------------------------------------------------------------------------
	section("The default zone is UTC: Economy 7 on GMT all year, no BST shift");
	check(strcmp(settings::get().timeZone, "UTC") == 0, "default time zone UTC");
	useZone(settings::get().timeZone);
	fake::sent.clear();
	setLocal(2027, 7, 1, 0, 20);		// 1 July, 00:20 UTC = 01:20 BST
	freshInverter(50);
	control::scheduleChanged();
	run(5);
	runUntilLocal(0, 31);
	{
		const time_t t = sim::epochNow();
		struct tm u;
		gmtime_r(&t, &u);
		setenv("TZ", timezones::posixFor("Europe/London"), 1);
		tzset();
		struct tm l;
		localtime_r(&t, &l);
		useZone("UTC");
		printf("  (now %02d:%02d UTC = %02d:%02d on a UK clock)\n", u.tm_hour, u.tm_min, l.tm_hour, l.tm_min);
		check(lastIs("Charge 2000") && lastSent().find("00:30:") != std::string::npos && lastSent().find("UTC") != std::string::npos,
			  "in July: Charge at 00:30 UTC");
		check(l.tm_hour == 1 && l.tm_min == 31, "...which is 01:30 on the UK clock, as an E7 meter does");
	}
	setLocal(2027, 7, 1, 7, 29);
	runUntilLocal(7, 31);
	check(lastIs("Auto"), "Auto at 07:30 UTC (08:30 BST)");
	useZone("Europe/London");

	// ---------------------------------------------------------------------------------------
	section("Inverter not in Passive mode: refused, retried, then works");
	fake::sent.clear();
	setLocal(2027, 1, 19, 0, 25);
	freshInverter(50);
	control::scheduleChanged();
	run(5);
	runUntilLocal(0, 29);
	fake::passive = false;		// Someone set it back to Auto mode on its screen
	runUntilLocal(0, 30);
	run(5);
	check(lastIs("Charge 2000 -> 1"), "Charge refused with result 1 (not Passive)");
	char text[96];
	control::replyText(text, sizeof(text));
	check(strstr(text, "not in Passive mode") != nullptr, "reply in words: \"not in Passive mode\"");
	const size_t refusedAt = sentCount();
	run(65);
	check(sentCount() - refusedAt == 2, "retried every 30 s (2 retries in 65 s)");
	run(60);
	check(sentCount() - refusedAt == 3, "after 4 refusals in a row...");
	run(240);
	check(sentCount() - refusedAt == 3, "...no retry for 5 minutes (log not flooded)");
	run(65);
	check(sentCount() - refusedAt == 4, "...then every 5 minutes");
	fake::passive = true;
	run(305);
	check(lastIs("Charge 2000 -> 0") && control::status().accepted, "accepted once Passive mode is set");
	const size_t okAt = sentCount();
	run(300);
	check(sentCount() == okAt, "no more retries once accepted");

	// ---------------------------------------------------------------------------------------
	section("Manual override");
	fake::sent.clear();
	control::setOverride(control::Action::discharge, 1500);
	run(2);
	check(lastIs("Discharge 1500"), "Discharge 1500 W sent at once");
	run(600);
	check(sentCount() == 1, "...and not repeated");
	control::setOverride(control::Action::none, 0);
	run(2);
	check(lastIs("Charge 2000"), "back to the schedule: Charge (still in the E7 window)");

	// ---------------------------------------------------------------------------------------
	section("Discharge period with a floor, then Auto");
	fake::sent.clear();
	Settings& s = settings::get();
	s.discharge[0] = { true, 16 * 60, 19 * 60, 3000, 20 };
	settings::save();
	setLocal(2027, 1, 19, 15, 58);
	freshInverter(30);
	control::scheduleChanged();
	run(5);
	runUntilLocal(16, 1);
	check(lastIs("Discharge 3000"), "16:00: Discharge 3000 W");
	run(30 * 60);
	check(lastIs("Standby") && control::status().held, "down to 20%: Standby, held");
	check(fake::soc >= 19 && fake::soc <= 21, "battery left at the floor");
	runUntilLocal(19, 1);
	check(lastIs("Auto"), "19:00: Auto");

	// ---------------------------------------------------------------------------------------
	section("A window across midnight (23:00-02:00), and overlap");
	fake::sent.clear();
	s.discharge[0].enabled = false;
	s.charge[1] = { true, 23 * 60, 2 * 60, 1000, 80 };
	settings::save();
	setLocal(2027, 1, 20, 22, 58);
	freshInverter(50);
	control::scheduleChanged();
	run(5);
	runUntilLocal(23, 1);
	check(lastIs("Charge 1000"), "23:00: Charge 2 at 1000 W");
	runUntilLocal(0, 31);
	check(lastIs("Charge 2000") || lastIs("Standby"), "00:30: Charge 1 wins the overlap (2000 W, or holding if full)");
	s.charge[1].enabled = false;
	settings::save();

	// ---------------------------------------------------------------------------------------
	section("Inverter drops off the bus and comes back");
	fake::sent.clear();
	setLocal(2027, 1, 21, 10, 0);
	freshInverter(70);
	control::scheduleChanged();
	run(15);
	const size_t before = sentCount();
	fake::online = false;
	run(120);
	check(sentCount() == before, "nothing sent while it's away");
	fake::cmd = sofar::CMD_STANDBY;		// It restarted, forgetting the command
	fake::online = true;
	run(15);
	check(lastIs("Auto") && sentCount() == before + 1, "told again when it's back");

	// ---------------------------------------------------------------------------------------
	section("Running state disagrees: sent again after 90 s");
	fake::sent.clear();
	setLocal(2027, 1, 22, 0, 40);
	freshInverter(50);
	control::scheduleChanged();
	run(15);
	check(lastIs("Charge 2000"), "charging");
	fake::cmd = sofar::CMD_STANDBY;		// Something else changed it
	run(60);
	check(sentCount() == 1, "not re-sent within 60 s");
	run(60);
	check(sentCount() == 2 && lastIs("Charge 2000"), "re-sent after ~90 s of disagreement");

	// ---------------------------------------------------------------------------------------
	section("No clock: Auto");
	fake::sent.clear();
	sim::epochBase = 1000 - static_cast<time_t>(sim::nowMs / 1000);	// 1970: never synced
	control::scheduleChanged();
	run(15);
	check(lastIs("Auto") && control::status().reason == control::Reason::noClock, "clock not set -> Auto");

	// ---------------------------------------------------------------------------------------
	section("Modbus TCP control registers");
	setLocal(2027, 1, 23, 12, 0);
	check(control::readRegister(0xA000) == 1, "0xA000 control on");
	check(control::readRegister(0xA020) == 1 && control::readRegister(0xA021) == 30 && control::readRegister(0xA022) == 730 &&
		  control::readRegister(0xA023) == 2000 && control::readRegister(0xA024) == 100,
		  "0xA020-0xA024 Charge 1: on, 0030, 0730, 2000 W, 100%");
	check(control::readRegister(0xA009) == 1200, "0xA009 local time 1200");
	check(control::writeRegister(0xA021, 2460, false) == 3, "start 24:60 refused (illegal value)");
	check(control::writeRegister(0xA023, 3001, false) == 3, "3001 W refused");
	check(control::writeRegister(0xA003, 1, false) == 2, "read-only register refused (illegal address)");
	check(control::writeRegister(0xA021, 45, true) == 0 && settings::get().charge[0].start == 45, "start 00:45 written");
	control::writeRegister(0xA021, 30, true);
	check(control::writeRegister(0xA04D, 1, false) == 0 && control::writeRegister(0xA051, 15, false) == 0 &&
		  control::writeRegister(0xA052, 1, false) == 2, "Discharge 5 at 0xA04D-0xA051; nothing past it");
	check(control::writeRegister(0xA015, 1, false) == 2, "0xA011-0xA01F unused (illegal address)");
	fake::sent.clear();
	control::writeRegister(0xA002, 800, true);
	control::writeRegister(0xA001, 2, true);
	run(2);
	check(lastIs("Charge 800"), "0xA001=2, 0xA002=800: Charge 800 W now");
	control::writeRegister(0xA001, 0, true);
	run(2);
	check(lastIs("Auto"), "0xA001=0: back to the schedule (Auto at noon)");

	// ---------------------------------------------------------------------------------------
	section("Limits: max charge 80% caps the E7 charge");
	fake::sent.clear();
	settings::get().maxSoc = 80;
	settings::save();
	setLocal(2027, 2, 1, 0, 29);
	freshInverter(60);
	control::scheduleChanged();
	run(5);
	runUntilLocal(0, 31);
	check(lastIs("Charge 2000"), "00:30: Charge");
	run(3600);
	check(lastIs("Standby") && fake::soc >= 80 && fake::soc < 81.5, "stopped and held at 80% (period says 100%)");
	settings::get().maxSoc = 100;
	settings::save();

	// ---------------------------------------------------------------------------------------
	section("The floor in Auto: no discharging below 10%, but solar can still charge it");
	fake::sent.clear();
	setLocal(2027, 2, 1, 20, 0);
	freshInverter(13);		// Evening, house on the battery
	control::scheduleChanged();
	run(15);
	check(lastIs("Auto"), "Auto above the floor");
	run(3 * 3600);
	check(lastIs("Standby") && control::guard() == control::Guard::floor, "at 10%: Standby (guard: floor)");
	check(fake::soc >= 9.5 && fake::soc < 11, "battery left at the floor, not the inverter's own 5%");
	const size_t guardAt = sentCount();
	run(3600);
	check(sentCount() == guardAt, "no flapping overnight (house on the grid)");
	fake::solar = 1500;		// Morning sun: surplus shows as export while in standby
	run(130);
	check(lastIs("Auto") && fake::batteryWatts() > 0, "surplus: back to Auto, the battery charges from the sun");
	fake::solar = 0;		// Cloud: it would discharge again
	run(130);
	check(lastIs("Standby"), "...and standby again when it would discharge");
	fake::solar = 3000;
	run(15 * 60);
	check(lastIs("Auto") && control::guard() == control::Guard::none && fake::soc > 13, "charged past the floor + 3%: guard off");
	printf("  Commands:\n");
	for (const std::string& c : fake::sent) printf("    %s\n", c.c_str());

	// ---------------------------------------------------------------------------------------
	section("Battery save (the old sketch's mode, now a manual choice)");
	fake::sent.clear();
	setLocal(2027, 2, 2, 11, 0);
	freshInverter(50, 0, 400);
	control::setOverride(control::Action::batterySave, 0);
	run(80);
	check(lastIs("Standby") && control::guard() == control::Guard::batterySave, "house load at 50%: Standby, battery kept");
	fake::solar = 2000;
	run(80);
	check(lastIs("Auto") && fake::batteryWatts() > 0, "sun: Auto, charging from the surplus");
	control::setOverride(control::Action::none, 0);
	run(15);
	check(control::guard() == control::Guard::none, "back to the schedule: no guard at 50%");

	// ---------------------------------------------------------------------------------------
	section("Discharge to the floor, then Auto (the 'At min: Auto' option)");
	fake::sent.clear();
	Settings& set2 = settings::get();
	set2.floorAction = 1;
	set2.discharge[0] = { true, 16 * 60, 19 * 60, 3000, 5 };	// Below the box's 10%: the box's floor wins
	settings::save();
	setLocal(2027, 2, 3, 15, 59);
	freshInverter(20);
	control::scheduleChanged();
	run(5);
	runUntilLocal(16, 1);
	check(lastIs("Discharge 3000"), "16:00: Discharge 3000 W");
	run(20 * 60);
	check(fake::soc >= 9.5 && fake::soc < 11, "stopped at the box's 10%, not the period's 5%");
	run(5 * 60);
	check(lastIs("Standby") && control::guard() == control::Guard::floor, "then Auto with the floor guard (standby while the house would drain it)");
	set2.floorAction = 0;
	set2.discharge[0].enabled = false;
	settings::save();

	// ---------------------------------------------------------------------------------------
	section("CT relay: on = Standby, off = back to normal (the old house sketch)");
	fake::sent.clear();
	setLocal(2027, 2, 4, 18, 0);
	freshInverter(60);
	control::scheduleChanged();
	run(15);
	check(lastIs("Auto"), "relay off: Auto");
	check(control::writeRegister(0xA00A, 1, false) == 2 && !settings::get().relayFitted, "no relay fitted: 0xA00A refused");
	settings::get().relayFitted = true;
	check(control::writeRegister(0xA00A, 1, true) == 0 && settings::get().ctRelay && ctrelay::applied > 0, "0xA00A=1: relay on (Modbus)");
	run(2);
	check(lastIs("Standby") && control::status().reason == control::Reason::relay, "relay on: Standby at once");
	setLocal(2027, 2, 5, 0, 29);
	run(5);
	runUntilLocal(0, 31);
	check(lastIs("Charge 2000"), "E7 window still charges with the relay on (as the old flow)");
	setLocal(2027, 2, 5, 7, 29);
	runUntilLocal(7, 31);
	check(lastIs("Standby"), "07:30 with the relay still on: Standby");
	control::writeRegister(0xA00A, 0, true);
	run(2);
	check(lastIs("Auto"), "relay off: Auto");
	settings::get().relayStandby = false;
	control::writeRegister(0xA00A, 1, true);
	run(2);
	check(lastIs("Auto"), "relayStandby off: the relay switches alone");
	control::writeRegister(0xA00A, 0, true);
	settings::get().relayStandby = true;

	// ---------------------------------------------------------------------------------------
	section("Limit registers");
	check(control::readRegister(0xA00C) == 100 && control::readRegister(0xA00D) == 10, "0xA00C/0xA00D: 100% / 10%");
	check(control::writeRegister(0xA00D, 95, false) == 3, "min 95% refused (must be 10% under the max)");
	check(control::writeRegister(0xA00C, 15, false) == 3, "max 15% refused");
	check(control::writeRegister(0xA001, 5, false) == 0 && control::writeRegister(0xA001, 6, false) == 3, "override 5 (battery save) ok, 6 refused");
	check(control::writeRegister(0xA00D, 20, true) == 0 && settings::get().minSoc == 20, "min 20% written");
	control::writeRegister(0xA00D, 10, true);

	// ---------------------------------------------------------------------------------------
	section("Five periods of each: Charge 5 runs, is reported, and is kept in flash");
	check(PERIODS == 5, "PERIODS is 5");
	fake::sent.clear();
	Settings& s5 = settings::get();
	s5.charge[4] = { true, 13 * 60, 15 * 60, 1500, 90 };
	s5.discharge[2] = { true, 17 * 60, 18 * 60, 2500, 30 };
	settings::save();
	setLocal(2027, 3, 1, 12, 58);
	freshInverter(40);
	control::scheduleChanged();
	run(5);
	runUntilLocal(13, 1);
	{
		char why[24];
		control::reasonText(why, sizeof(why));
		check(lastIs("Charge 1500") && strcmp(why, "Charge 5") == 0 && control::readRegister(0xA010) == 5 &&
			  control::readRegister(0xA005) == static_cast<uint16_t>(control::Reason::charge),
			  "13:00: Charge 5 at 1500 W; why = \"Charge 5\", 0xA010 = 5");
	}
	check(control::readRegister(0xA020 + 4 * 5 + 1) == 1300 && control::readRegister(0xA020 + 7 * 5 + 3) == 2500,
		  "Charge 5 start and Discharge 3 power in their registers");
	settings::begin();		// Read everything back from flash
	check(settings::get().charge[4].enabled && settings::get().charge[4].start == 13 * 60 && settings::get().charge[4].soc == 90 &&
		  settings::get().discharge[2].watts == 2500, "periods 3-5 survive a reload from flash");
	{
		size_t before = logLines.size();
		settings::begin();
		bool noisy = false;
		for (size_t i = before; i < logLines.size(); i++) noisy |= logLines[i].find("NOT_FOUND") != std::string::npos;
		check(!noisy, "no errors for periods never saved");
	}
	s5.charge[4].enabled = false;
	s5.discharge[2].enabled = false;
	settings::save();

	// ---------------------------------------------------------------------------------------
	section("Turning control off sends Auto once, then nothing");
	fake::sent.clear();
	setLocal(2027, 1, 24, 1, 0);
	freshInverter(50);
	control::scheduleChanged();
	run(15);
	check(lastIs("Charge"), "charging in the window");
	const int beats = fake::heartbeats;
	control::setEnabled(false);
	run(3600);
	check(sentCount() == 2 && lastIs("Auto"), "one Auto, then silence");
	check(fake::heartbeats == beats, "heartbeats stop");

	// ---------------------------------------------------------------------------------------
	section("A model without 0x42 (HYD EP/KTL): control on sends nothing at all");
	fake::sent.clear();
	fake::passiveModel = false;
	const int beats2 = fake::heartbeats;
	setLocal(2027, 1, 25, 1, 0);		// Inside Charge 1
	freshInverter(50);
	control::setEnabled(true);
	run(3600);
	check(sentCount() == 0 && fake::heartbeats == beats2, "no commands, no heartbeats in an hour of a charge window");
	check(control::readRegister(0xA005) == 8, "0xA005 says 8: not for this model");
	fake::passiveModel = true;
	run(30);
	check(lastIs("Charge"), "back on a model with 0x42: charging in the window");
	control::setEnabled(false);
	run(10);

	printf("\n%d checks, %d failed\n", checks, failures);
	return failures ? 1 : 0;
}
