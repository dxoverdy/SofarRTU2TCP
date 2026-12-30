/*
Control.h - battery control: Sofar's passive-mode commands, driven by a built-in schedule.

The inverter must be in Passive mode on its own screen (Settings > 12. Work Mode Set > 4. Set
Passive Mode).  Then it does only what it's told: Auto (its normal self-use), Charge at N watts,
Discharge at N watts, or Standby (the battery neither charges nor discharges - the house runs from
the grid and the sun).  The box tells it, with Sofar's function 0x42, and sends the 0x49 heartbeat
every CONTROL_HEARTBEAT_MS: Sofar says an inverter that hears no heartbeat for a minute goes to
standby.  So in Passive mode the box must stay running - see docs/CONTROL.md.

What to ask for, every CONTROL_DECIDE_MS:
	1. Control off: nothing (no commands, no heartbeat).
	2. A manual override (panel, or Modbus TCP 0xA001): that - within the limits below.
	3. Clock not set since boot: Auto.
	4. In an enabled charge period (Settings.h): Charge until the battery reaches the period's
	   target (at most maxSoc), then Standby - held until the window ends, so the house runs from the
	   cheap grid rather than the battery.  Charge periods win if periods overlap.
	5. In an enabled discharge period: Discharge until the floor (at least minSoc), then Standby or
	   Auto (floorAction).
	6. The CT relay on (and relayStandby): Standby - as the old sketch did.
	7. Otherwise: Auto.

The guard on Auto: the inverter's own Auto doesn't know the box's limits, so at minSoc the box
stops it discharging (Standby while the battery would discharge; Auto again when there's surplus to
export, so it can still charge from the sun), and at maxSoc (if below 100) the reverse.  "Battery
save" (the old sketch's mode, a manual choice) is the same with the floor everywhere: charge from
surplus, never discharge.  At most one switch a minute (CONTROL_GUARD_DWELL_MS).

Knowing it worked: the 0x42 reply says whether the command was accepted (or why not: not in
Passive mode, busy, bad value) and whether the battery is full or flat.  The running state
(0x0200) is then checked against the command; a command is sent again only when it changes,
when the inverter refused it or didn't answer (after CONTROL_RETRY_MS), when the inverter comes
back after being offline, or when the running state has disagreed for CONTROL_VERIFY_MS.

Modbus TCP: the box's own registers at 0xA000 (CONTROL_REG_*), so Home Assistant's standard
Modbus integration can read the schedule and drive the battery.  Function 0x42 itself is never
passed through from Modbus TCP.
*/
#pragma once

#include <Arduino.h>

namespace control
{
	// The numbers are what the Modbus TCP registers use.
	// batterySave is only ever an override: the box then asks for Auto or Standby (see guard).
	enum class Action : uint8_t { none = 0, autoMode = 1, charge = 2, discharge = 3, standby = 4, batterySave = 5 };
	enum class Reason : uint8_t { off = 0, manual, charge, discharge, outside, noClock, noData, relay, unsupported };	// unsupported: on, but the model takes no 0x42	// charge/discharge: Status::period
	// What the guard on Auto is doing: keeping the battery off the floor (minSoc), under the
	// ceiling (maxSoc), or never discharging (battery save).
	enum class Guard : uint8_t { none = 0, floor, ceiling, batterySave };

	struct Status
	{
		Action action = Action::none;		// What the box is asking the inverter for
		uint16_t watts = 0;
		Reason reason = Reason::off;
		uint8_t period = 0;					// With Reason::charge / discharge: which, 1-PERIODS
		bool held = false;					// A period's target was reached: holding in standby
		bool replied = false;				// The last command got a 0x42 reply
		bool accepted = false;				// ...and the inverter took it (accepted or busy)
		uint16_t statusWord = 0;			// That reply: low byte result, high byte flags
		uint32_t sentAt = 0;				// millis() of the last command
		uint32_t commands = 0;				// Sent since boot
		uint32_t refused = 0;				// Refused or unanswered
		uint32_t heartbeats = 0;
		uint32_t heartbeatFailures = 0;
	};

	void begin();
	void loop();

	bool enabled();
	void setEnabled(bool on);				// Saves.  Turning off sends Auto once.
	void setOverride(Action action, uint16_t watts);	// Action::none = back to the schedule
	Action overrideAction();
	uint16_t overrideWatts();
	void scheduleChanged();					// Decide again now

	const Status& status();
	Guard guard();							// What the guard on Auto is doing now
	const char* guardName(Guard g);			// "floor"
	const char* actionName(Action a);		// "Charge"
	const char* reasonName(Reason r);		// "Charge" (no period number)
	void reasonText(char* out, size_t size);	// Why, now: "Charge 3", "no period", "manual"...
	void describe(char* out, size_t size);	// "Charge 2000W" / "Off" - for the panel
	void replyText(char* out, size_t size);	// The last reply in words
	void replyShort(char* out, size_t size);	// The same in 21 characters: "OK +chg +dis", "Not Passive mode!"

	bool clockValid();						// NTP has set the clock since boot
	bool localMinutes(uint16_t& minutes);	// Local time of day, if the clock is valid

	// Modbus TCP registers (see docs/CONTROL.md for the map).
	constexpr uint16_t CONTROL_REG_FIRST = 0xA000;
	constexpr uint16_t CONTROL_REG_LAST = 0xA051;	// 0xA000-0xA010 status/settings, 0xA020- the periods
	bool isControlRegister(uint16_t reg);
	uint16_t readRegister(uint16_t reg);
	// Returns 0 if the value is acceptable (and, with apply, stores it), else a Modbus exception code.
	uint8_t writeRegister(uint16_t reg, uint16_t value, bool apply);
}
