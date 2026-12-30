#include "Control.h"

#include <time.h>

#include "config.h"
#include "Bus.h"
#include "CtRelay.h"
#include "Inverter.h"
#include "Log.h"
#include "Settings.h"
#include "Sofar.h"
#include "Timing.h"

namespace
{
	using control::Action;
	using control::Reason;

	control::Status st;
	Action overrideAct = Action::none;
	uint16_t overrideW = 2000;

	// What was last sent (so a change can be spotted), and checks on how it went.
	Action sentAction = Action::none;
	uint16_t sentWatts = 0;
	uint32_t mismatchSince = 0;		// 0 = running state matches the command
	bool forceSend = true;			// Boot, inverter back online, setting changed
	bool wasOnline = false;
	bool wasEnabled = false;

	// Per-period latch: the target was reached in this window, so hold.
	bool chargeHeld[PERIODS] = {};
	bool dischargeHeld[PERIODS] = {};
	bool manualHeld = false;		// A manual charge/discharge reached the limit

	// The guard in Auto (see Control.h): latches for "at the floor" / "at the ceiling", and
	// whether it has put the inverter in standby.
	bool floorLatch = false;
	bool ceilingLatch = false;
	bool guardStandby = false;
	bool guardSwitched = false;
	uint32_t guardSwitchedAt = 0;
	control::Guard guardNow = control::Guard::none;

	Interval heartbeatTimer(CONTROL_HEARTBEAT_MS, true);
	Interval decideTimer(CONTROL_DECIDE_MS, true);
	bool lastHeartbeatOk = true;
	uint8_t refusedInARow = 0;

	constexpr time_t CLOCK_VALID_AFTER = 1704067200;	// 2024-01-01: anything earlier is the unset clock

	uint8_t resultCode() { return st.statusWord & 0xFF; }
	uint8_t flags() { return st.statusWord >> 8; }

	bool inWindow(const Period& p, uint16_t now)
	{
		if (!p.enabled || p.start == p.end) return false;
		if (p.start < p.end) return now >= p.start && now < p.end;
		return now >= p.start || now < p.end;		// Crosses midnight
	}

	// ---- Sending ----

	const char* resultName(uint8_t code)
	{
		switch (code)
		{
		case sofar::PASSIVE_ACCEPTED: return "accepted";
		case sofar::PASSIVE_NOT_PASSIVE: return "REFUSED: not in Passive mode";
		case sofar::PASSIVE_CRC: return "REFUSED: CRC error";
		case sofar::PASSIVE_BUSY: return "busy (taken; battery can't now)";
		case sofar::PASSIVE_INVALID: return "REFUSED: invalid value";
		default: return "unknown result";
		}
	}

	void send(Action action, uint16_t watts, Reason reason)
	{
		uint16_t cmd = sofar::CMD_AUTO, value = sofar::VALUE_5555;
		switch (action)
		{
		case Action::charge: cmd = sofar::CMD_CHARGE; value = watts; break;
		case Action::discharge: cmd = sofar::CMD_DISCHARGE; value = watts; break;
		case Action::standby: cmd = sofar::CMD_STANDBY; value = sofar::VALUE_5555; break;
		default: break;
		}
		const uint8_t request[] = { sofar::FN_PASSIVE, static_cast<uint8_t>(cmd >> 8), static_cast<uint8_t>(cmd & 0xFF),
									static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value & 0xFF) };
		uint8_t reply[ModbusRtu::MAX_PDU];
		size_t replyLength = 0;
		uint8_t exception = 0;
		const ModbusResult r = bus::command(request, sizeof(request), reply, replyLength, true, &exception);

		st.commands++;
		st.sentAt = millis();
		sentAction = action;
		sentWatts = watts;
		mismatchSince = 0;
		forceSend = false;
		st.replied = r == ModbusResult::ok && replyLength == 4 && reply[0] == sofar::FN_PASSIVE && reply[1] == 2;
		if (st.replied)
		{
			st.statusWord = static_cast<uint16_t>((reply[2] << 8) | reply[3]);
			st.accepted = resultCode() == sofar::PASSIVE_ACCEPTED || resultCode() == sofar::PASSIVE_BUSY;
		}
		else
		{
			st.statusWord = 0;
			st.accepted = false;
		}
		if (!st.accepted)
		{
			st.refused++;
			if (refusedInARow < UINT8_MAX) refusedInARow++;
			if (refusedInARow == CONTROL_RETRIES_BEFORE_SLOW)
			{
				LOGF("Control: refused %u times in a row - trying every %lus from now on", refusedInARow,
					 static_cast<unsigned long>(CONTROL_SLOW_RETRY_MS / 1000));
			}
		}
		else
		{
			refusedInARow = 0;
		}

		char text[64];
		control::replyText(text, sizeof(text));
		char what[24];
		if (action == Action::charge || action == Action::discharge) snprintf(what, sizeof(what), "%s %uW", control::actionName(action), watts);
		else snprintf(what, sizeof(what), "%s", control::actionName(action));
		char why[24];
		control::reasonText(why, sizeof(why));
		(void)reason;
		LOGF("Control: %s (%s) -> %s", what, why,
			 r == ModbusResult::ok ? text : r == ModbusResult::exception ? "Modbus exception" : modbusResultName(r));
		if (r == ModbusResult::exception) LOGF("Control: exception code %u", exception);
		inverter::refreshSoon();
	}

	void heartbeat()
	{
		const uint8_t request[] = { sofar::FN_HEARTBEAT, sofar::REG_HEARTBEAT >> 8, sofar::REG_HEARTBEAT & 0xFF,
									sofar::VALUE_HEARTBEAT >> 8, sofar::VALUE_HEARTBEAT & 0xFF };
		uint8_t reply[ModbusRtu::MAX_PDU];
		size_t replyLength = 0;
		const ModbusResult r = bus::command(request, sizeof(request), reply, replyLength, false);
		const bool good = r == ModbusResult::ok;
		st.heartbeats++;
		if (!good) st.heartbeatFailures++;
		if (good != lastHeartbeatOk)
		{
			LOGF("Control: heartbeat %s", good ? "answered again" : modbusResultName(r));
			lastHeartbeatOk = good;
		}
		if (good && replyLength >= 4)
		{
			LOGF2("Control: heartbeat reply %02X %02X %02X %02X", reply[0], reply[1], reply[2], reply[3]);
		}
	}

	// ---- Deciding ----

	struct Want
	{
		Action action;
		uint16_t watts;
		Reason reason;
		bool held;
		uint8_t period = 0;		// 1-PERIODS for Reason::charge / discharge
	};

	// Auto, kept within the box's limits.  The inverter's own Auto knows nothing of minSoc/maxSoc,
	// so at the floor the box stops it discharging (standby while the battery would discharge,
	// back to Auto when there's surplus to export so the battery can charge from it); at the
	// ceiling (maxSoc below 100) the reverse.  saveMode: never discharge (the old "battery save").
	Want guardedAuto(bool saveMode, Reason reason)
	{
		const inverter::Snapshot& s = inverter::snapshot();
		const Settings& set = settings::get();
		guardNow = control::Guard::none;
		if (!s.valid)
		{
			return { Action::autoMode, 0, reason, false };
		}
		if (s.socPercent <= set.minSoc) floorLatch = true;
		else if (s.socPercent >= set.minSoc + CONTROL_SOC_HYSTERESIS) floorLatch = false;
		if (set.maxSoc < 100 && s.socPercent >= set.maxSoc) ceilingLatch = true;
		else if (set.maxSoc >= 100 || s.socPercent + CONTROL_SOC_HYSTERESIS <= set.maxSoc) ceilingLatch = false;

		const bool noDischarge = saveMode || floorLatch;
		const bool noCharge = ceilingLatch;
		if (!noDischarge && !noCharge)
		{
			guardStandby = false;
			return { Action::autoMode, 0, reason, false };
		}
		guardNow = saveMode ? control::Guard::batterySave : floorLatch ? control::Guard::floor : control::Guard::ceiling;
		if (noDischarge && noCharge)
		{
			guardStandby = true;
			return { Action::standby, 0, reason, true };
		}
		// Switch only on readings taken after the last command, and not more than once a minute.
		const uint32_t now = millis();
		const bool fresh = s.takenAt - st.sentAt < 0x80000000UL &&
						   (!guardSwitched || now - guardSwitchedAt >= CONTROL_GUARD_DWELL_MS);
		if (fresh)
		{
			const bool wantStandby = !guardStandby && ((noDischarge && s.batteryWatts <= -CONTROL_GUARD_WATTS) ||
													   (noCharge && s.batteryWatts >= CONTROL_GUARD_WATTS));
			const bool wantAuto = guardStandby && ((noDischarge && s.gridWatts >= CONTROL_GUARD_WATTS) ||
												   (noCharge && s.gridWatts <= -CONTROL_GUARD_WATTS));
			if (wantStandby || wantAuto)
			{
				guardStandby = wantStandby;
				guardSwitched = true;
				guardSwitchedAt = now;
				LOGF("Control: %s at %u%% - %s", control::guardName(guardNow), s.socPercent,
					 wantStandby ? (noDischarge ? "battery discharging: standby" : "battery charging: standby")
								 : (noDischarge ? "surplus to export: Auto (it can charge)" : "importing: Auto (it can discharge)"));
			}
		}
		return { guardStandby ? Action::standby : Action::autoMode, 0, reason, guardStandby };
	}

	// Charge towards target, holding in standby once there (or full).  latch: per period / manual.
	Want chargeTo(uint8_t target, uint16_t watts, Reason reason, bool& latch, const char* what)
	{
		const inverter::Snapshot& s = inverter::snapshot();
		const bool full = sentAction == Action::charge && st.replied && (flags() & sofar::FLAG_FULL);
		if (!latch && (s.socPercent >= target || full || watts == 0))
		{
			latch = true;
			LOGF("Control: %s reached %u%% (target %u%%%s) - holding", what, s.socPercent, target, full ? ", inverter says full" : "");
		}
		else if (latch && s.socPercent + CONTROL_SOC_HYSTERESIS <= target && watts > 0 && !full)
		{
			latch = false;
			LOGF("Control: %s down to %u%% - charging again", what, s.socPercent);
		}
		return { latch ? Action::standby : Action::charge, watts, reason, latch };
	}

	// Discharge down to floor, then hold in standby or go back to (guarded) Auto.
	Want dischargeTo(uint8_t floor, uint16_t watts, Reason reason, bool& latch, const char* what)
	{
		const inverter::Snapshot& s = inverter::snapshot();
		const bool flat = sentAction == Action::discharge && st.replied && (flags() & sofar::FLAG_FLAT);
		if (!latch && (s.socPercent <= floor || flat || watts == 0))
		{
			latch = true;
			LOGF("Control: %s down to %u%% (floor %u%%%s) - %s", what, s.socPercent, floor, flat ? ", inverter says flat" : "",
				 settings::get().floorAction ? "back to Auto" : "holding");
		}
		else if (latch && s.socPercent >= floor + CONTROL_SOC_HYSTERESIS && watts > 0 && !flat)
		{
			latch = false;
			LOGF("Control: %s up to %u%% - discharging again", what, s.socPercent);
		}
		if (!latch) return { Action::discharge, watts, reason, false };
		if (settings::get().floorAction == 1) return guardedAuto(false, reason);
		return { Action::standby, 0, reason, true };
	}

	Want decide()
	{
		const inverter::Snapshot& s = inverter::snapshot();
		const Settings& set = settings::get();
		guardNow = control::Guard::none;

		if (overrideAct != Action::none)
		{
			if (!s.valid && (overrideAct == Action::charge || overrideAct == Action::discharge))
			{
				return { overrideAct, overrideW, Reason::manual, false };	// No readings: can't check limits yet
			}
			switch (overrideAct)
			{
			case Action::charge: return chargeTo(set.maxSoc, overrideW, Reason::manual, manualHeld, "manual charge");
			case Action::discharge: return dischargeTo(set.minSoc, overrideW, Reason::manual, manualHeld, "manual discharge");
			case Action::standby: return { Action::standby, 0, Reason::manual, false };
			case Action::batterySave: return guardedAuto(true, Reason::manual);
			default: return guardedAuto(false, Reason::manual);
			}
		}
		uint16_t now;
		if (!control::localMinutes(now))
		{
			return guardedAuto(false, Reason::noClock);
		}

		Want want = { Action::none, 0, Reason::outside, false };
		bool found = false;
		for (uint8_t i = 0; i < PERIODS; i++)
		{
			const Period& p = set.charge[i];
			if (!inWindow(p, now))
			{
				chargeHeld[i] = false;
				continue;
			}
			if (found) continue;
			found = true;
			if (!s.valid) return { Action::none, 0, Reason::noData, false };	// Keep whatever was asked
			const uint8_t target = p.soc < set.maxSoc ? p.soc : set.maxSoc;
			char what[16];
			snprintf(what, sizeof(what), "charge %u", i + 1);
			want = chargeTo(target, p.watts, Reason::charge, chargeHeld[i], what);
			want.period = static_cast<uint8_t>(i + 1);
		}
		for (uint8_t i = 0; i < PERIODS; i++)
		{
			const Period& p = set.discharge[i];
			if (!inWindow(p, now))
			{
				dischargeHeld[i] = false;
				continue;
			}
			if (found) continue;
			found = true;
			if (!s.valid) return { Action::none, 0, Reason::noData, false };
			const uint8_t floor = p.soc > set.minSoc ? p.soc : set.minSoc;
			char what[16];
			snprintf(what, sizeof(what), "discharge %u", i + 1);
			want = dischargeTo(floor, p.watts, Reason::discharge, dischargeHeld[i], what);
			want.period = static_cast<uint8_t>(i + 1);
		}
		if (found) return want;
		if (ctrelay::on() && set.relayStandby)
		{
			return { Action::standby, 0, Reason::relay, false };	// As the old sketch: relay on = standby
		}
		return guardedAuto(false, Reason::outside);
	}

	// Does the inverter's running state agree with what it was told?
	bool stateMatches(Action action, const inverter::Snapshot& s)
	{
		if (!s.valid) return true;			// Can't tell
		if (s.runState >= sofar::RUN_EPS) return true;	// EPS / fault: sending again won't help
		switch (action)
		{
		case Action::charge:
			return s.runState == sofar::RUN_CHECK_CHARGE || s.runState == sofar::RUN_CHARGING || (flags() & sofar::FLAG_FULL);
		case Action::discharge:
			return s.runState == sofar::RUN_CHECK_DISCHARGE || s.runState == sofar::RUN_DISCHARGING || (flags() & sofar::FLAG_FLAT);
		case Action::standby:
			return s.runState == sofar::RUN_WAITING;
		default:
			return true;
		}
	}

	void run()
	{
		const Want want = decide();
		st.reason = want.reason;
		st.period = want.period;
		if (want.action == Action::none)
		{
			return;		// No readings yet inside a period: leave the inverter as it is
		}
		st.action = want.action;
		st.watts = (want.action == Action::charge || want.action == Action::discharge) ? want.watts : 0;
		st.held = want.held;

		if (!inverter::online())
		{
			return;
		}
		const uint32_t now = millis();
		const inverter::Snapshot& s = inverter::snapshot();
		const char* why = nullptr;
		if (forceSend) why = "start";
		else if (st.action != sentAction || st.watts != sentWatts) why = "change";
		else if (!st.accepted &&
				 now - st.sentAt >= (refusedInARow >= CONTROL_RETRIES_BEFORE_SLOW ? CONTROL_SLOW_RETRY_MS : CONTROL_RETRY_MS))
		{
			why = "retry";
		}
		else if (st.accepted && s.valid && s.takenAt - st.sentAt < 0x80000000UL && !stateMatches(st.action, s))
		{
			// Only readings taken after the command count.
			if (mismatchSince == 0) mismatchSince = now | 1;
			else if (now - mismatchSince >= CONTROL_VERIFY_MS && s.countdownSeconds == 0) why = "state disagrees";
		}
		else
		{
			mismatchSince = 0;
		}
		if (why)
		{
			if (strcmp(why, "change") != 0)
			{
				LOGF("Control: sending again (%s; inverter %s)", why, inverter::runStateName(s.runState));
			}
			send(st.action, st.watts, st.reason);
		}
	}
}

namespace control
{
	void begin()
	{
		wasEnabled = settings::get().control && inverter::passiveSupported();
		LOGF("Control: %s", wasEnabled ? "on - the inverter should be in Passive mode"
				 : settings::get().control ? "on, but not for this inverter model (the box sends nothing)"
				 : "off (the box sends the inverter nothing)");
	}

	void loop()
	{
		// On, unless the inverter model doesn't take Sofar's 0x42 commands (then nothing is sent).
		const bool on = settings::get().control && inverter::passiveSupported();
		if (on != wasEnabled)
		{
			wasEnabled = on;
			forceSend = true;
			if (!on)
			{
				// Leave the inverter doing its own thing rather than stuck in charge/standby.
				LOGF("Control: turned off - sending Auto once");
				st.reason = Reason::off;
				st.period = 0;
				if (inverter::online() && inverter::passiveSupported()) send(Action::autoMode, 0, Reason::off);
				sentAction = Action::none;
				st.action = Action::none;
				st.held = false;
			}
			else
			{
				LOGF("Control: turned on");
				decideTimer = Interval(CONTROL_DECIDE_MS, true);
			}
		}
		if (!on)
		{
			if (settings::get().control) st.reason = Reason::unsupported;
			return;
		}

		const bool online = inverter::online();
		if (online && !wasOnline) forceSend = true;		// It may have restarted: tell it again
		wasOnline = online;

		if (online && heartbeatTimer.due())
		{
			heartbeat();
		}
		if (decideTimer.due())
		{
			run();
		}
	}

	bool enabled() { return settings::get().control; }

	void setEnabled(bool on)
	{
		if (settings::get().control == on) return;
		settings::get().control = on;
		settings::save();
	}

	void setOverride(Action action, uint16_t watts)
	{
		if (action != overrideAct) manualHeld = false;
		overrideAct = action;
		if (action == Action::charge || action == Action::discharge)
		{
			overrideW = watts > settings::maxWatts() ? settings::maxWatts() : watts;
		}
		LOGF("Control: %s%s", action == Action::none ? "back to the schedule" : "manual ", action == Action::none ? "" : actionName(action));
		scheduleChanged();
	}

	Action overrideAction() { return overrideAct; }
	uint16_t overrideWatts() { return overrideW; }
	void scheduleChanged() { decideTimer = Interval(CONTROL_DECIDE_MS, true); }
	const Status& status() { return st; }
	Guard guard() { return enabled() ? guardNow : Guard::none; }

	const char* guardName(Guard g)
	{
		switch (g)
		{
		case Guard::floor: return "floor";
		case Guard::ceiling: return "ceiling";
		case Guard::batterySave: return "battery save";
		default: return "";
		}
	}

	const char* actionName(Action a)
	{
		switch (a)
		{
		case Action::autoMode: return "Auto";
		case Action::charge: return "Charge";
		case Action::discharge: return "Discharge";
		case Action::standby: return "Standby";
		case Action::batterySave: return "Battery save";
		default: return "None";
		}
	}

	const char* reasonName(Reason r)
	{
		switch (r)
		{
		case Reason::off: return "off";
		case Reason::manual: return "manual";
		case Reason::charge: return "Charge";
		case Reason::discharge: return "Discharge";
		case Reason::outside: return "no period";
		case Reason::noClock: return "clock not set";
		case Reason::noData: return "no readings";
		case Reason::relay: return "CT relay on";
		case Reason::unsupported: return "not this model";
		}
		return "?";
	}

	void reasonText(char* out, size_t size)
	{
		if (st.reason == Reason::charge || st.reason == Reason::discharge)
		{
			snprintf(out, size, "%s %u", reasonName(st.reason), st.period);
		}
		else
		{
			snprintf(out, size, "%s", reasonName(st.reason));
		}
	}

	void describe(char* out, size_t size)
	{
		if (!enabled())
		{
			snprintf(out, size, "Off");
		}
		else if (st.action == Action::charge || st.action == Action::discharge)
		{
			snprintf(out, size, "%s %uW", actionName(st.action), st.watts);
		}
		else
		{
			snprintf(out, size, "%s", actionName(st.action));
		}
	}

	void replyText(char* out, size_t size)
	{
		if (st.commands == 0)
		{
			snprintf(out, size, "nothing sent yet");
			return;
		}
		if (!st.replied)
		{
			snprintf(out, size, "no reply");
			return;
		}
		const uint8_t f = flags();
		snprintf(out, size, "%s%s%s%s%s", resultName(resultCode()), (f & sofar::FLAG_CHARGE_ENABLED) ? ", can charge" : "",
				 (f & sofar::FLAG_DISCHARGE_ENABLED) ? ", can discharge" : "", (f & sofar::FLAG_FULL) ? ", FULL" : "",
				 (f & sofar::FLAG_FLAT) ? ", FLAT" : "");
	}

	void replyShort(char* out, size_t size)
	{
		if (st.commands == 0) { snprintf(out, size, "Nothing sent yet"); return; }
		if (!st.replied) { snprintf(out, size, "No reply"); return; }
		static const char* const RESULTS[] = { "OK", "Not Passive mode!", "CRC error", "Busy", "Bad value" };
		const uint8_t code = resultCode(), f = flags();
		snprintf(out, size, "%s%s%s%s%s", code < 5 ? RESULTS[code] : "Result ?", (f & sofar::FLAG_CHARGE_ENABLED) ? " +chg" : "",
				 (f & sofar::FLAG_DISCHARGE_ENABLED) ? " +dis" : "", (f & sofar::FLAG_FULL) ? " FULL" : "", (f & sofar::FLAG_FLAT) ? " FLAT" : "");
	}

	bool clockValid()
	{
		return time(nullptr) > CLOCK_VALID_AFTER;
	}

	bool localMinutes(uint16_t& minutes)
	{
		if (!clockValid()) return false;
		const time_t t = time(nullptr);
		struct tm local;
		localtime_r(&t, &local);
		minutes = static_cast<uint16_t>(local.tm_hour * 60 + local.tm_min);
		return true;
	}

	// ---- Modbus TCP registers ----
	//	0xA000 control on (0/1)                      RW
	//	0xA001 manual override (Action; 0 = schedule, 5 = battery save) RW
	//	0xA002 override watts                         RW
	//	0xA003 asking the inverter for (Action)       R
	//	0xA004 at watts                               R
	//	0xA005 why (Reason)                           R
	//	0xA006 last 0x42 reply status word (0xFFFF none) R
	//	0xA007 clock set (0/1)                        R
	//	0xA008 holding at a period's target (0/1)     R
	//	0xA009 local time, HHMM                        R
	//	0xA00A CT relay (0/1)                         RW
	//	0xA00B CT relay on = battery standby (0/1)    RW
	//	0xA00C max charge % (20-100)                  RW
	//	0xA00D min charge % - the floor (0-90)        RW
	//	0xA00E at a discharge floor: 0 standby, 1 Auto RW
	//	0xA00F guard on Auto (Guard: 0 none, 1 floor, 2 ceiling, 3 battery save) R
	//	0xA010 which period (1-5) when 0xA005 is charge or discharge, else 0   R
	//	0xA020 + 5n: period n (0-4 charge 1-5, 5-9 discharge 1-5): enabled, start HHMM, end HHMM, watts, soc %   RW

	bool isControlRegister(uint16_t reg) { return reg >= CONTROL_REG_FIRST && reg <= CONTROL_REG_LAST; }

	namespace
	{
		constexpr uint16_t PERIOD_BASE = 0xA020;

		Period* periodFor(uint16_t reg, uint8_t& field)
		{
			if (reg < PERIOD_BASE) return nullptr;
			const uint16_t n = (reg - PERIOD_BASE) / 5;
			field = static_cast<uint8_t>((reg - PERIOD_BASE) % 5);
			Settings& s = settings::get();
			if (n < PERIODS) return &s.charge[n];
			if (n < 2 * PERIODS) return &s.discharge[n - PERIODS];
			return nullptr;
		}

		uint16_t toHhmm(uint16_t minutes) { return static_cast<uint16_t>((minutes / 60) * 100 + minutes % 60); }
		bool fromHhmm(uint16_t hhmm, uint16_t& minutes)
		{
			if (hhmm / 100 > 23 || hhmm % 100 > 59) return false;
			minutes = static_cast<uint16_t>((hhmm / 100) * 60 + hhmm % 100);
			return true;
		}
	}

	uint16_t readRegister(uint16_t reg)
	{
		uint8_t field = 0;
		if (const Period* p = periodFor(reg, field))
		{
			switch (field)
			{
			case 0: return p->enabled;
			case 1: return toHhmm(p->start);
			case 2: return toHhmm(p->end);
			case 3: return p->watts;
			default: return p->soc;
			}
		}
		uint16_t minutes = 0;
		switch (reg)
		{
		case 0xA000: return enabled();
		case 0xA001: return static_cast<uint16_t>(overrideAct);
		case 0xA002: return overrideW;
		case 0xA003: return static_cast<uint16_t>(enabled() ? st.action : Action::none);
		case 0xA004: return enabled() ? st.watts : 0;
		case 0xA005: return static_cast<uint16_t>(enabled() ? st.reason : Reason::off);
		case 0xA006: return st.replied ? st.statusWord : 0xFFFF;
		case 0xA007: return clockValid();
		case 0xA008: return st.held;
		case 0xA009: return localMinutes(minutes) ? toHhmm(minutes) : 0xFFFF;
		case 0xA00A: return settings::get().ctRelay;
		case 0xA00B: return settings::get().relayStandby;
		case 0xA00C: return settings::get().maxSoc;
		case 0xA00D: return settings::get().minSoc;
		case 0xA00E: return settings::get().floorAction;
		case 0xA00F: return static_cast<uint16_t>(guard());
		case 0xA010: return enabled() ? st.period : 0;
		default: return 0;
		}
	}

	uint8_t writeRegister(uint16_t reg, uint16_t value, bool apply)
	{
		constexpr uint8_t ILLEGAL_ADDRESS = 0x02, ILLEGAL_VALUE = 0x03;
		uint8_t field = 0;
		if (Period* p = periodFor(reg, field))
		{
			uint16_t minutes = 0;
			switch (field)
			{
			case 0: if (value > 1) return ILLEGAL_VALUE; if (apply) p->enabled = value; break;
			case 1: if (!fromHhmm(value, minutes)) return ILLEGAL_VALUE; if (apply) p->start = minutes; break;
			case 2: if (!fromHhmm(value, minutes)) return ILLEGAL_VALUE; if (apply) p->end = minutes; break;
			case 3: if (value > settings::maxWatts()) return ILLEGAL_VALUE; if (apply) p->watts = value; break;
			default: if (value > 100) return ILLEGAL_VALUE; if (apply) p->soc = static_cast<uint8_t>(value); break;
			}
			if (apply)
			{
				settings::save();		// Writes to flash only what changed
				scheduleChanged();
			}
			return 0;
		}
		switch (reg)
		{
		case 0xA000:
			if (value > 1) return ILLEGAL_VALUE;
			if (apply) setEnabled(value != 0);
			return 0;
		case 0xA001:
			if (value > static_cast<uint16_t>(Action::batterySave)) return ILLEGAL_VALUE;
			if (apply) setOverride(static_cast<Action>(value), overrideW);
			return 0;
		case 0xA002:
			if (value > settings::maxWatts()) return ILLEGAL_VALUE;
			if (apply)
			{
				overrideW = value;
				scheduleChanged();
			}
			return 0;
		case 0xA00A:
			if (!settings::get().relayFitted) return ILLEGAL_ADDRESS;		// No relay on this box
			if (value > 1) return ILLEGAL_VALUE;
			if (apply && settings::get().ctRelay != (value != 0))
			{
				settings::get().ctRelay = value != 0;
				settings::save();
				ctrelay::apply();
			}
			return 0;
		case 0xA00B:
		case 0xA00E:
			if (value > 1) return ILLEGAL_VALUE;
			if (apply)
			{
				if (reg == 0xA00B) settings::get().relayStandby = value != 0;
				else settings::get().floorAction = static_cast<uint8_t>(value);
				settings::save();
				scheduleChanged();
			}
			return 0;
		case 0xA00C:
		case 0xA00D:
			// Kept at least 10% apart; writing one that crowds the other is refused.
			if (reg == 0xA00C ? (value < 20 || value > 100 || value < settings::get().minSoc + 10u)
							  : (value > 90 || value + 10u > settings::get().maxSoc))
			{
				return ILLEGAL_VALUE;
			}
			if (apply)
			{
				(reg == 0xA00C ? settings::get().maxSoc : settings::get().minSoc) = static_cast<uint8_t>(value);
				settings::save();
				scheduleChanged();
			}
			return 0;
		default:
			return ILLEGAL_ADDRESS;		// Read-only or unused
		}
	}
}
