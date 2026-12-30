/*
Ui.cpp - the front panel: status pages and the menu.

Navigation is a stack of screens: SET/MID/RIGHT go in, BACK/LEFT come out one level.
Screen kinds:
	status   - the LEFT/RIGHT status pages (Overview, Network, System)
	menu     - a list from one of the menu tables below; the right column shows current values
	edit     - the generic editor: one or more fields (watts, %, time, choice, IP octet...)
	confirm  - "are you sure" before anything is written to the inverter
	result   - a short message that times out back to where it came from
	page     - live pages with their own drawing: active dispatch, faults, clock, help text

Battery: control on/off, a manual override, and the four periods of the built-in schedule
(Control.h).  These are the box's own settings, kept in its flash; nothing is written to the
inverter's settings.
*/
#include "Ui.h"

#include <WiFi.h>

#include "config.h"
#include "Bus.h"
#include "Control.h"
#include "Buttons.h"
#include "CtRelay.h"
#include "Display.h"
#include "Inverter.h"
#include "Log.h"
#include "ModbusTcp.h"
#include "Net.h"
#include "Settings.h"
#include "Sofar.h"
#include "TimeZones.h"
#include "Timing.h"

namespace
{
	// ==========================================================================================
	// Layout and basic drawing
	// ==========================================================================================
	constexpr int16_t ROW_Y[] = { 12, 22, 32, 42, 52 };
	constexpr uint8_t ROWS = 5;
	constexpr uint8_t COLS = display::COLUMNS;
	constexpr uint32_t REDRAW_MS = 500;
	constexpr uint32_t RESULT_SHOW_MS = 4000;

	Adafruit_SH1106G& g() { return display::gfx(); }
	bool blink = false;

	// Header: title on the left; flags on the right:
	//   * alive   R inverter answering on RS485   W WiFi   G Modbus TCP gateway listening
	//   digit: Modbus TCP clients connected
	void drawHeader(const char* title)
	{
		g().setTextColor(SH110X_WHITE);
		g().setCursor(0, 0);
		char shortTitle[16];		// 15 characters, so the title never runs into the flags
		strlcpy(shortTitle, title, sizeof(shortTitle));
		g().print(shortTitle);
		const modbustcp::State st = modbustcp::state();
		const uint8_t clients = modbustcp::clientCount();
		char flags[8];
		snprintf(flags, sizeof(flags), "%c%c%c%c%c", blink ? '*' : ' ', inverter::online() ? 'R' : ' ',
				 net::wifiConnected() ? 'W' : ' ', st == modbustcp::State::gateway ? 'G' : ' ',
				 clients ? static_cast<char>('0' + (clients > 9 ? 9 : clients)) : ' ');
		g().setCursor(display::WIDTH - 5 * 6, 0);
		g().print(flags);
		g().drawFastHLine(0, 9, display::WIDTH, SH110X_WHITE);
	}

	// A row with left- and right-aligned text; inverted when highlighted.
	void drawRow(uint8_t row, const char* left, const char* right = nullptr, bool highlight = false)
	{
		if (row >= ROWS)
		{
			return;
		}
		const int16_t y = ROW_Y[row];
		if (highlight)
		{
			g().fillRect(0, y - 1, display::WIDTH, 10, SH110X_WHITE);
			g().setTextColor(SH110X_BLACK);
		}
		else
		{
			g().setTextColor(SH110X_WHITE);
		}
		// Shorten the left text if it would run into the right-hand value.
		const size_t rightLen = right ? strlen(right) : 0;
		const size_t room = rightLen ? (COLS > rightLen + 1 ? COLS - rightLen - 1 : 0) : COLS;
		char leftFit[COLS + 1];
		strlcpy(leftFit, left, room + 1 < sizeof(leftFit) ? room + 1 : sizeof(leftFit));
		g().setCursor(highlight ? 2 : 0, y);
		g().print(leftFit);
		if (right && *right)
		{
			g().setCursor(display::WIDTH - static_cast<int16_t>(strlen(right)) * 6 - (highlight ? 2 : 0), y);
			g().print(right);
		}
		g().setTextColor(SH110X_WHITE);
	}

	void drawFooter(const char* text)
	{
		g().setCursor(0, ROW_Y[ROWS - 1] + 2);
		g().print(text);
	}

	void formatWatts(char* out, size_t size, int32_t watts)
	{
		if (watts >= 10000 || watts <= -10000)
		{
			snprintf(out, size, "%.1fkW", watts / 1000.0);
		}
		else
		{
			snprintf(out, size, "%ldW", static_cast<long>(watts));
		}
	}

	[[maybe_unused]] void formatDuration(char* out, size_t size, uint32_t minutes)
	{
		snprintf(out, size, "%02lu:%02lu", static_cast<unsigned long>(minutes / 60), static_cast<unsigned long>(minutes % 60));
	}

	// ==========================================================================================
	// Screen stack
	// ==========================================================================================
	enum class Kind : uint8_t { status, menu, edit, confirm, result, page, text };
	enum class PageId : uint8_t { none, wifiStatus, wifiJoin, battery };

	struct Menu;

	struct Frame
	{
		Kind kind = Kind::status;
		const Menu* menu = nullptr;
		PageId page = PageId::none;
		uint8_t index = 0;		// Selected row (menus) / status page number
		uint8_t top = 0;		// First visible row (menus, scrolling pages)
	};

	constexpr uint8_t STACK_DEPTH = 8;
	Frame stack[STACK_DEPTH];
	uint8_t depth = 1;			// stack[0] is always the status pages
	bool safe = false;
	bool dirty = true;
	uint32_t lastActivity = 0;
	uint32_t lastDraw = 0;

	Frame& top() { return stack[depth - 1]; }

	void push(const Frame& f)
	{
		if (depth < STACK_DEPTH)
		{
			stack[depth++] = f;
		}
		dirty = true;
	}

	void pop()
	{
		if (depth > 1)
		{
			depth--;
		}
		dirty = true;
	}

	void popTo(Kind kind)		// Pop until the top is of this kind (or only the status pages remain)
	{
		while (depth > 1 && top().kind != kind)
		{
			depth--;
		}
		dirty = true;
	}

	void goHome()
	{
		depth = 1;
		stack[0].index = 0;
		dirty = true;
	}

	// ==========================================================================================
	// Menus
	// ==========================================================================================
	struct Item
	{
		const char* label;
		void (*open)(uint8_t arg);			// What SET does
		uint8_t arg;
		void (*value)(uint8_t arg, char* out, size_t size);	// Right column, or nullptr
	};

	struct Menu
	{
		const char* title;
		const Item* items;
		uint8_t count;
		void (*onEnter)();					// e.g. read the inverter's settings; nullptr if none
		bool (*onLeave)();					// false = don't leave yet (it pushed a confirm)
	};

	void openSub(uint8_t which);		// Defined with the menu tables

	void openMenu(const Menu* m)
	{
		Frame f;
		f.kind = Kind::menu;
		f.menu = m;
		push(f);
		if (m->onEnter)
		{
			m->onEnter();
		}
	}

	void openPage(PageId id)
	{
		Frame f;
		f.kind = Kind::page;
		f.page = id;
		push(f);
	}

	// ==========================================================================================
	// Result and confirm screens
	// ==========================================================================================
	char resultTitle[COLS + 1] = "";
	char resultLines[3][COLS + 1] = {};
	uint32_t resultShownAt = 0;

	void showResult(const char* title, const char* l0, const char* l1 = "", const char* l2 = "")
	{
		strlcpy(resultTitle, title, sizeof(resultTitle));
		strlcpy(resultLines[0], l0 ? l0 : "", sizeof(resultLines[0]));
		strlcpy(resultLines[1], l1 ? l1 : "", sizeof(resultLines[1]));
		strlcpy(resultLines[2], l2 ? l2 : "", sizeof(resultLines[2]));
		resultShownAt = millis();
		Frame f;
		f.kind = Kind::result;
		push(f);
	}

	char confirmTitle[COLS + 1] = "";
	char confirmLines[4][COLS + 1] = {};
	void (*confirmYes)() = nullptr;

	void askConfirm(const char* title, void (*onYes)(), const char* l0, const char* l1 = "", const char* l2 = "", const char* l3 = "")
	{
		strlcpy(confirmTitle, title, sizeof(confirmTitle));
		strlcpy(confirmLines[0], l0, sizeof(confirmLines[0]));
		strlcpy(confirmLines[1], l1, sizeof(confirmLines[1]));
		strlcpy(confirmLines[2], l2, sizeof(confirmLines[2]));
		strlcpy(confirmLines[3], l3, sizeof(confirmLines[3]));
		confirmYes = onYes;
		Frame f;
		f.kind = Kind::confirm;
		push(f);
	}

	// "Working..." straight away, because RS485 writes take a moment.
	void showBusy(const char* title, const char* line)
	{
		g().clearDisplay();
		drawHeader(title);
		drawRow(1, line);
		drawRow(2, "please wait...");
		display::show();
	}

	void discardKeys()
	{
		KeyEvent e;
		while (buttons::next(e)) {}
	}

	// ==========================================================================================
	// The editor
	// ==========================================================================================
	enum class FieldKind : uint8_t { watts, hours, minutes, percent, seconds, choice, number };

	struct Field
	{
		const char* label;		// nullptr: shares the previous field's row
		FieldKind kind;
		int32_t value;
		int32_t min;
		int32_t max;
		int32_t step;
		bool wraps;
		char sep;				// Printed before this field when it shares a row (':' or '-' or '.')
		const char* const* choices;	// FieldKind::choice: value is an index into this
		const char* unit;		// FieldKind::number
	};

	struct Editor
	{
		char title[COLS + 1] = "";
		Field fields[12];
		uint8_t count = 0;
		uint8_t focus = 0;
		const char* footer = "SET save  BACK cancel";
		void (*done)() = nullptr;	// SET on the editor
	};
	Editor editor;

	void newEditor(const char* title, void (*done)(), const char* footer = "SET save  BACK cancel")
	{
		editor = Editor();
		strlcpy(editor.title, title, sizeof(editor.title));
		editor.done = done;
		editor.footer = footer;
	}

	void addField(const char* label, FieldKind kind, int32_t value, int32_t min, int32_t max, int32_t step = 1,
				  bool wraps = false, char sep = ':', const char* const* choices = nullptr, const char* unit = "")
	{
		if (editor.count >= sizeof(editor.fields) / sizeof(editor.fields[0]))
		{
			return;
		}
		editor.fields[editor.count++] = { label, kind, value < min ? min : (value > max ? max : value), min, max, step, wraps, sep,
										  choices, unit };
	}

	[[maybe_unused]] void addDuration(const char* label, uint16_t minutes)
	{
		addField(label, FieldKind::hours, minutes / 60, 0, 23, 1, true);
		addField(nullptr, FieldKind::minutes, minutes % 60, 0, 59, 1, true, ':');
	}

	// Two HH:MM times on one row: "HH:MM-HH:MM"
	[[maybe_unused]] void addPeriod(const char* label, uint16_t startH, uint16_t startM, uint16_t stopH, uint16_t stopM)
	{
		addField(label, FieldKind::hours, startH, 0, 23, 1, true);
		addField(nullptr, FieldKind::minutes, startM, 0, 59, 1, true, ':');
		addField(nullptr, FieldKind::hours, stopH, 0, 23, 1, true, '-');
		addField(nullptr, FieldKind::minutes, stopM, 0, 59, 1, true, ':');
	}

	void openEditor()
	{
		Frame f;
		f.kind = Kind::edit;
		push(f);
	}

	[[maybe_unused]] uint32_t editorDurationMinutes(uint8_t hoursField)
	{
		const uint32_t total = editor.fields[hoursField].value * 60 + editor.fields[hoursField + 1].value;
		return total == 0 ? 1 : total;		// 00:00 would mean no time at all
	}

	void fieldText(const Field& f, char* out, size_t size)
	{
		switch (f.kind)
		{
		case FieldKind::watts: snprintf(out, size, "%ldW", static_cast<long>(f.value)); break;
		case FieldKind::hours:
		case FieldKind::minutes: snprintf(out, size, "%02ld", static_cast<long>(f.value)); break;
		case FieldKind::percent: snprintf(out, size, "%ld%%", static_cast<long>(f.value)); break;
		case FieldKind::seconds:
			if (f.value == 0) snprintf(out, size, "never");
			else snprintf(out, size, "%lds", static_cast<long>(f.value));
			break;
		case FieldKind::choice: snprintf(out, size, "%s", f.choices[f.value]); break;
		case FieldKind::number: snprintf(out, size, "%ld%s", static_cast<long>(f.value), f.unit); break;
		}
	}

	void drawEditor()
	{
		uint8_t row = 0;
		for (uint8_t i = 0; i < editor.count && row < ROWS - 1; row++)
		{
			const int16_t y = ROW_Y[row];
			g().setTextColor(SH110X_WHITE);
			g().setCursor(0, y);
			g().print(editor.fields[i].label);

			// This field plus any that share its row, right-aligned as a group.
			uint8_t end = i + 1;
			while (end < editor.count && editor.fields[end].label == nullptr)
			{
				end++;
			}
			char texts[4][COLS + 1];		// Up to 4 fields share a row (HH:MM-HH:MM, a.b.c.d)
			int16_t width = 0;
			for (uint8_t j = i; j < end && j - i < 4; j++)
			{
				fieldText(editor.fields[j], texts[j - i], sizeof(texts[0]));
				width += static_cast<int16_t>(strlen(texts[j - i])) * 6 + (j > i ? 6 : 0);
			}
			int16_t x = display::WIDTH - width - 2;
			for (uint8_t j = i; j < end && j - i < 4; j++)
			{
				if (j > i)
				{
					g().setCursor(x, y);
					g().print(editor.fields[j].sep);
					x += 6;
				}
				const int16_t w = static_cast<int16_t>(strlen(texts[j - i])) * 6;
				if (j == editor.focus)
				{
					g().fillRect(x - 1, y - 1, w + 2, 10, SH110X_WHITE);
					g().setTextColor(SH110X_BLACK);
				}
				g().setCursor(x, y);
				g().print(texts[j - i]);
				g().setTextColor(SH110X_WHITE);
				x += w;
			}
			i = end;
		}
		drawFooter(editor.footer);
	}

	void adjustFocused(int direction, uint32_t heldMs)
	{
		Field& f = editor.fields[editor.focus];
		// Hold to accelerate: x1, then x10, then x100 - but never jump more than a tenth of the range.
		int32_t multiplier = heldMs >= 3000 ? 100 : heldMs >= 1500 ? 10 : 1;
		const int32_t range = f.max - f.min;
		while (multiplier > 1 && f.step * multiplier > range / 10)
		{
			multiplier /= 10;
		}
		int32_t next = f.value + direction * f.step * multiplier;
		if (multiplier > 1)
		{
			next = (next / (f.step * multiplier)) * (f.step * multiplier);	// Snap to round numbers
		}
		if (next > f.max) next = f.wraps ? f.min : f.max;
		if (next < f.min) next = f.wraps ? f.max : f.min;
		f.value = next;
	}

	// ==========================================================================================
	// Status pages
	// ==========================================================================================
	const char* const PAGE_TITLES[] = { "Overview", "Battery", "Network", "System" };
	constexpr uint8_t PAGE_COUNT = 4;

	// Battery + charging / - discharging; grid + exporting / - importing (docs/REGISTERS.md).
	void drawOverview()
	{
		const inverter::Snapshot& s = inverter::snapshot();
		char right[24];
		if (!inverter::online() || !s.valid)
		{
			drawRow(0, inverter::online() ? "Waiting for data" : "Inverter offline");
			drawRow(1, inverter::statusText());
			return;
		}

		snprintf(right, sizeof(right), "%u%%", s.socPercent);
		drawRow(0, inverter::stateText(s), right);

		const int16_t barWidth = static_cast<int16_t>(((display::WIDTH - 4) * static_cast<int32_t>(s.socPercent > 100 ? 100 : s.socPercent)) / 100);
		g().drawRect(0, ROW_Y[1], display::WIDTH, 7, SH110X_WHITE);
		g().fillRect(2, ROW_Y[1] + 2, barWidth, 3, SH110X_WHITE);

		formatWatts(right, sizeof(right), s.batteryWatts);
		drawRow(2, "Battery", right);
		formatWatts(right, sizeof(right), s.gridWatts);
		drawRow(3, "Grid", right);

		char solar[12], load[12], line[COLS + 1];
		formatWatts(solar, sizeof(solar), s.solarWatts);
		formatWatts(load, sizeof(load), s.loadWatts);
		snprintf(line, sizeof(line), "Sun %s", solar);
		snprintf(right, sizeof(right), "Load %s", load);
		drawRow(4, line, right);
	}

	void drawBattery()
	{
		char right[COLS + 1], line[48];
		control::describe(right, sizeof(right));
		drawRow(0, "Asking", right);
		if (!control::enabled())
		{
			drawRow(1, "Control is off: the");
			drawRow(2, "box sends nothing");
			drawRow(3, "Menu > Battery");
			return;
		}
		const control::Status& st = control::status();
		const control::Guard guard = control::guard();
		if (guard != control::Guard::none) snprintf(right, sizeof(right), "%s", control::guardName(guard));
		else
		{
			char why[COLS - 5];		// Room for " held"
			control::reasonText(why, sizeof(why));
			snprintf(right, sizeof(right), "%s%s", why, st.held ? " held" : "");
		}
		drawRow(1, "Why", right);
		control::replyShort(line, sizeof(line));
		drawRow(2, "Reply", line);
		if (control::clockValid())
		{
			// The schedule's time, with its zone ("00:30 UTC"): periods are in this zone.
			const time_t t = time(nullptr);
			struct tm local;
			localtime_r(&t, &local);
			strftime(right, sizeof(right), "%H:%M %Z", &local);
		}
		else snprintf(right, sizeof(right), "not set");
		drawRow(3, "Clock", right);
		if (st.heartbeatFailures == 0) snprintf(right, sizeof(right), "%lu ok", static_cast<unsigned long>(st.heartbeats));
		else snprintf(right, sizeof(right), "%lu/%lu bad", static_cast<unsigned long>(st.heartbeatFailures), static_cast<unsigned long>(st.heartbeats));
		drawRow(4, "Heartbeat", right);
	}

	void drawNetwork()
	{
		char right[24];
		if (net::wifiConnected())
		{
			snprintf(right, sizeof(right), "%ddBm", WiFi.RSSI());
			drawRow(0, "WiFi", right);
			drawRow(1, WiFi.localIP().toString().c_str());
		}
		else
		{
			drawRow(0, "WiFi", "connecting");
		}
		snprintf(right, sizeof(right), "%u client%s", modbustcp::clientCount(), modbustcp::clientCount() == 1 ? "" : "s");
		drawRow(2, "Modbus TCP", modbustcp::state() == modbustcp::State::gateway ? right : modbustcp::stateName());
		drawRow(3, "TCP writes", settings::get().modbusTcpWrites ? "allowed" : "read-only");
		drawRow(4, "Name", net::hostname());
	}

	void drawSystem()
	{
		char right[24];
		drawRow(0, "Firmware", FW_VERSION);
		const uint64_t up = uptimeMs() / 1000;
		snprintf(right, sizeof(right), "%lud %02lu:%02lu", static_cast<unsigned long>(up / 86400),
				 static_cast<unsigned long>((up / 3600) % 24), static_cast<unsigned long>((up / 60) % 60));
		drawRow(1, "Uptime", right);
		if (inverter::online())
		{
			snprintf(right, sizeof(right), "%lu baud", static_cast<unsigned long>(bus::baudRate()));
		}
		else
		{
			snprintf(right, sizeof(right), "searching");
		}
		drawRow(2, "RS485", right);
		drawRow(3, "Inverter", inverter::modelName(settings::get().model));
		const bus::Stats& st = bus::stats();
		const uint32_t reads = st.transactions + st.cacheHits;
		snprintf(right, sizeof(right), "%lu%% hit", static_cast<unsigned long>(reads ? (st.cacheHits * 100ULL) / reads : 0));
		drawRow(4, "Cache", right);
	}

	// ==========================================================================================
	// The box's own settings
	// ==========================================================================================
	const char* const ON_OFF[] = { "Off", "On" };

	void screenValue(uint8_t, char* out, size_t size)
	{
		const uint16_t t = settings::get().screenTimeoutSeconds;
		if (t == 0) snprintf(out, size, "never");
		else snprintf(out, size, "%us", t);
	}

	void screenEdited()
	{
		settings::get().screenTimeoutSeconds = editor.fields[0].value;
		settings::save();
		pop();
	}

	void openScreen(uint8_t)
	{
		newEditor("Screen off", screenEdited);
		addField("Off after", FieldKind::seconds, settings::get().screenTimeoutSeconds, 0, 3600, 10);
		openEditor();
	}

	// The CT relay (CtRelay.h): a custom extra on one box, tucked away here; also on the web API and
	// Modbus 0xA00A.  Fitted, the pin's state (high = CT cut), and whether high also means standby.
	const char* const FITTED[] = { "No", "Yes" };
	// Off = GPIO4 low, relay released (normal); On = high, relay clicked (CT cut, + standby if linked).
	const char* const RELAY_STATE[] = { "Off: " CT_RELAY_LOW_TEXT, "On: " CT_RELAY_HIGH_TEXT };
	const char* const RELAY_LINK[] = { "nothing", "standby" };

	void relayValue(uint8_t, char* out, size_t size)
	{
		const Settings& s = settings::get();
		if (!s.relayFitted) snprintf(out, size, "not fitted");
		else if (!ctrelay::on()) snprintf(out, size, "Off (normal)");
		else snprintf(out, size, "%s", s.relayStandby ? "On (standby)" : "On");
	}

	void relayEdited()
	{
		Settings& s = settings::get();
		s.relayFitted = editor.fields[0].value != 0;
		s.ctRelay = s.relayFitted && editor.fields[1].value != 0;
		s.relayStandby = editor.fields[2].value != 0;
		settings::save();		// Not fitted: the relay is set low
		ctrelay::apply();
		pop();
	}

	// The old sketch: relay on (high) = CT cut (+ battery standby), off (low) = back to normal.
	void openRelay(uint8_t)
	{
		const Settings& s = settings::get();
		newEditor("CT relay", relayEdited);
		addField("Fitted", FieldKind::choice, s.relayFitted ? 1 : 0, 0, 1, 1, true, ':', FITTED);
		addField("Relay", FieldKind::choice, s.ctRelay ? 1 : 0, 0, 1, 1, true, ':', RELAY_STATE);
		addField("On also", FieldKind::choice, s.relayStandby ? 1 : 0, 0, 1, 1, true, ':', RELAY_LINK);
		editor.footer = "On = GPIO4 high";
		openEditor();
	}

	// Which Sofar: how the box reads it and whether it can control the battery (Inverter.h).
	const char* const MODEL_NAMES[] = { "ME3000SP", "HYD-ES", "HYD EP/KTL" };
	static_assert(sizeof(MODEL_NAMES) / sizeof(MODEL_NAMES[0]) == sofar::MODEL_COUNT, "one name per model");

	void modelValue(uint8_t, char* out, size_t size)
	{
		snprintf(out, size, "%s", MODEL_NAMES[settings::get().model < sofar::MODEL_COUNT ? settings::get().model : 0]);
	}

	void modelEdited()
	{
		const uint8_t m = static_cast<uint8_t>(editor.fields[0].value);
		const bool changed = m != settings::get().model;
		settings::get().model = m;
		settings::save();
		if (changed) LOGF("Inverter model set to %s from the panel", MODEL_NAMES[m]);
		pop();
		if (changed && m != sofar::MODEL_ME3000SP)
		{
			showResult("Inverter", m == sofar::MODEL_HYD_G3 ? "Readings only: no" : "Untested here -", m == sofar::MODEL_HYD_G3 ? "battery control yet" : "check the readings",
					   "Please report back");
		}
	}

	void openModel(uint8_t)
	{
		newEditor("Inverter", modelEdited);
		addField("Model", FieldKind::choice, settings::get().model, 0, sofar::MODEL_COUNT - 1, 1, true, ':', MODEL_NAMES);
		editor.footer = "ME3000SP is tested";
		openEditor();
	}

	// Time zone for the battery schedule: the whole list as one choice field; the menu shows just the
	// place ("London").  UTC never shifts; elsewhere the periods follow the local clock.
	const char* zoneNames[96];

	void zoneValue(uint8_t, char* out, size_t size)
	{
		const char* zone = settings::get().timeZone;
		const char* slash = strrchr(zone, '/');
		snprintf(out, size, "%s", slash ? slash + 1 : zone);
	}

	void zoneEdited()
	{
		Settings& s = settings::get();
		const char* chosen = zoneNames[editor.fields[0].value];
		const bool changed = strcmp(chosen, s.timeZone) != 0;
		strlcpy(s.timeZone, chosen, sizeof(s.timeZone));
		settings::save();
		configTzTime(timezones::posixFor(s.timeZone), CLOCK_NTP_SERVER_1, CLOCK_NTP_SERVER_2);
		control::scheduleChanged();
		if (changed) LOGF("Time zone set to %s from the panel", s.timeZone);
		pop();
		if (changed && strcmp(s.timeZone, "UTC") != 0)
		{
			showResult("Time zone", "Periods follow local", "time: move them when", "the clocks change");
		}
	}

	void openZone(uint8_t)
	{
		const size_t count = std::min(timezones::count(), sizeof(zoneNames) / sizeof(zoneNames[0]));
		for (size_t i = 0; i < count; i++) zoneNames[i] = timezones::name(i);
		const int current = timezones::find(settings::get().timeZone);
		newEditor("Time zone", zoneEdited);
		addField("", FieldKind::choice, current < 0 ? 0 : current, 0, static_cast<int32_t>(count) - 1, 1, true, ':', zoneNames);
		editor.footer = "UTC: never shifts";
		openEditor();
	}

	void restartConfirmed()
	{
		showBusy("Restart", "Restarting...");
		delay(300);
		ESP.restart();
	}

	void openRestart(uint8_t)
	{
		askConfirm("Restart", restartConfirmed, "Restart the box?", "(not the inverter)", "Back in ~10 seconds");
	}

	// ==========================================================================================
	// Battery: control on/off, manual override, the four periods (Control.h, Settings.h)
	// ==========================================================================================
	// Override: tell the battery what to do now, whatever the schedule says, until set back to "Off"
	// (which returns to the schedule).  Not kept over a restart.
	const char* const OVERRIDE_CHOICES[] = { "Off (schedule)", "Auto", "Charge", "Discharge", "Standby", "Batt. save" };	// control::Action order

	void controlValue(uint8_t, char* out, size_t size)
	{
		snprintf(out, size, "%s", control::enabled() ? "On" : "Off");
	}

	void controlOnConfirmed()
	{
		control::setEnabled(true);
		popTo(Kind::menu);
	}

	void controlOffConfirmed()
	{
		control::setEnabled(false);
		popTo(Kind::menu);
	}

	void controlEdited()
	{
		const bool on = editor.fields[0].value != 0;
		if (on == control::enabled())
		{
			pop();
			return;
		}
		if (on)
		{
			askConfirm("Control on", controlOnConfirmed, "Inverter must be in", "Passive mode first:", "Settings>12>4", "SET: on  BACK: no");
		}
		else
		{
			askConfirm("Control off", controlOffConfirmed, "Sends Auto once, then", "nothing. In Passive", "mode it then idles.", "SET: off  BACK: no");
		}
	}

	void openControl(uint8_t)
	{
		newEditor("Battery control", controlEdited);
		addField("Control", FieldKind::choice, control::enabled() ? 1 : 0, 0, 1, 1, true, ':', ON_OFF);
		openEditor();
	}

	void nowValue(uint8_t, char* out, size_t size)
	{
		const control::Action a = control::overrideAction();
		snprintf(out, size, "%s", !control::enabled() || a == control::Action::none ? "off" : OVERRIDE_CHOICES[static_cast<uint8_t>(a)]);
	}

	void nowEdited()
	{
		const control::Action a = static_cast<control::Action>(editor.fields[0].value);
		control::setOverride(a, static_cast<uint16_t>(editor.fields[1].value));
		pop();
	}

	void openNow(uint8_t)
	{
		if (!control::enabled())
		{
			showResult("Battery", "Turn Control on first", "(Menu > Battery >", "Control)");
			return;
		}
		newEditor("Override", nowEdited);
		addField("Do", FieldKind::choice, static_cast<int32_t>(control::overrideAction()), 0, 5, 1, true, ':', OVERRIDE_CHOICES);
		addField("Power", FieldKind::watts, control::overrideWatts(), 100, settings::maxWatts(), 100);
		editor.footer = "SET go  BACK cancel";
		openEditor();
	}

	// arg: 0,1 charge periods; 2,3 discharge periods
	Period& periodAt(uint8_t arg)
	{
		Settings& s = settings::get();
		if (arg >= 2 * PERIODS) arg = 0;		// Never past the arrays
		return arg < PERIODS ? s.charge[arg] : s.discharge[arg - PERIODS];
	}

	void periodValue(uint8_t arg, char* out, size_t size)
	{
		const Period& p = periodAt(arg);
		if (!p.enabled) snprintf(out, size, "off");
		else snprintf(out, size, "%02u:%02u-%02u:%02u", p.start / 60, p.start % 60, p.end / 60, p.end % 60);
	}

	uint8_t periodEditing = 0;

	void periodEdited()
	{
		Period& p = periodAt(periodEditing);
		p.enabled = editor.fields[0].value != 0;
		p.start = static_cast<uint16_t>(editor.fields[1].value * 60 + editor.fields[2].value);
		p.end = static_cast<uint16_t>(editor.fields[3].value * 60 + editor.fields[4].value);
		p.watts = static_cast<uint16_t>(editor.fields[5].value);
		p.soc = static_cast<uint8_t>(editor.fields[6].value);
		settings::save();
		control::scheduleChanged();
		LOGF("Battery: %s %u set from the panel", periodEditing < PERIODS ? "charge" : "discharge", periodEditing % PERIODS + 1);
		pop();
		if (p.enabled && p.start == p.end)
		{
			showResult("Battery", "Start = end:", "this period never", "runs");
		}
	}

	void openPeriod(uint8_t arg)
	{
		const Period& p = periodAt(arg);
		const bool charge = arg < PERIODS;
		periodEditing = arg;
		char title[COLS + 1];
		snprintf(title, sizeof(title), "%s %u", charge ? "Charge" : "Discharge", arg % PERIODS + 1);
		newEditor(title, periodEdited);
		addField("Use", FieldKind::choice, p.enabled ? 1 : 0, 0, 1, 1, true, ':', ON_OFF);
		addPeriod("Time", p.start / 60, p.start % 60, p.end / 60, p.end % 60);
		addField("Power", FieldKind::watts, p.watts, 100, settings::maxWatts(), 100);
		addField(charge ? "Charge to" : "Down to", FieldKind::percent, p.soc, charge ? 10 : 0, 100, 1);
		openEditor();
	}

	void openBatteryStatus(uint8_t) { openPage(PageId::battery); }

	// Battery menu: how many periods of each kind are on.  arg is the submenu's openSub number:
	// SUB_CHARGE or SUB_DISCHARGE (anything else counts charge, never past the array).
	constexpr uint8_t SUB_CHARGE = 3, SUB_DISCHARGE = 4;
	void periodsValue(uint8_t arg, char* out, size_t size)
	{
		const uint8_t first = arg == SUB_DISCHARGE ? PERIODS : 0;
		uint8_t on = 0;
		for (uint8_t i = 0; i < PERIODS; i++) on += periodAt(first + i).enabled ? 1 : 0;
		snprintf(out, size, "%u on", on);
	}

	// Limits: the box's own charge ceiling and floor, and what a discharge does at the floor.
	const char* const FLOOR_ACTIONS[] = { "Standby", "Auto" };

	void limitsValue(uint8_t, char* out, size_t size)
	{
		snprintf(out, size, "%u-%u%%", settings::get().minSoc, settings::get().maxSoc);
	}

	void limitsEdited()
	{
		Settings& s = settings::get();
		const uint8_t wantMin = static_cast<uint8_t>(editor.fields[1].value);
		s.maxSoc = static_cast<uint8_t>(editor.fields[0].value);
		s.minSoc = wantMin;
		s.floorAction = static_cast<uint8_t>(editor.fields[2].value);
		settings::save();		// Keeps them at least 10% apart
		control::scheduleChanged();
		pop();
		if (s.minSoc != wantMin)
		{
			char line[COLS + 1];
			snprintf(line, sizeof(line), "Min set to %u%%", s.minSoc);
			showResult("Limits", line, "(10% below the max)");
		}
	}

	void openLimits(uint8_t)
	{
		const Settings& s = settings::get();
		newEditor("Limits", limitsEdited);
		addField("Max charge", FieldKind::percent, s.maxSoc, 20, 100, 1);
		addField("Min charge", FieldKind::percent, s.minSoc, 0, 90, 1);
		addField("At min", FieldKind::choice, s.floorAction, 0, 1, 1, true, ':', FLOOR_ACTIONS);
		openEditor();
	}

	// ==========================================================================================
	// TCP writes: pass Modbus TCP writes on to the inverter (0x1200-0x1215 only)
	// ==========================================================================================
	const char* const WRITES[] = { "Read-only", "Allowed" };

	void writesValue(uint8_t, char* out, size_t size)
	{
		snprintf(out, size, "%s", WRITES[settings::get().modbusTcpWrites ? 1 : 0]);
	}

	void writesEdited()
	{
		settings::get().modbusTcpWrites = editor.fields[0].value != 0;
		settings::save();
		LOGF("Modbus TCP writes %s from the panel", settings::get().modbusTcpWrites ? "allowed" : "off");
		pop();
	}

	void openWrites(uint8_t)
	{
		newEditor("TCP writes", writesEdited);
		addField("Writes", FieldKind::choice, settings::get().modbusTcpWrites, 0, 1, 1, true, ':', WRITES);
		openEditor();
	}

	// ==========================================================================================
	// Text editor: UP/DOWN change the character under the cursor (hold to go faster), LEFT/RIGHT
	// move, MID deletes, SET keeps, BACK cancels.  Past the end, UP/DOWN add a character.
	// ==========================================================================================
	const char TEXT_ANY[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
	const char TEXT_HOSTNAME[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";

	struct TextEditor
	{
		char title[COLS + 1] = "";
		char text[65] = "";
		uint8_t max = 0;
		uint8_t cursor = 0;
		const char* chars = TEXT_ANY;
		void (*done)() = nullptr;
	};
	TextEditor textEd;

	void openText(const char* title, const char* initial, uint8_t max, const char* chars, void (*done)())
	{
		textEd = TextEditor();
		strlcpy(textEd.title, title, sizeof(textEd.title));
		textEd.max = max < sizeof(textEd.text) - 1 ? max : sizeof(textEd.text) - 1;
		strlcpy(textEd.text, initial, textEd.max + 1);
		textEd.cursor = static_cast<uint8_t>(strlen(textEd.text));
		textEd.chars = chars;
		textEd.done = done;
		Frame f;
		f.kind = Kind::text;
		push(f);
	}

	void textAdjust(int direction, uint32_t heldMs)
	{
		const size_t len = strlen(textEd.text);
		const int n = static_cast<int>(strlen(textEd.chars));
		if (textEd.cursor >= len)
		{
			if (len >= textEd.max) return;
			textEd.text[len] = textEd.chars[direction > 0 ? 0 : n - 1];		// A new character
			textEd.text[len + 1] = '\0';
			return;
		}
		const char* at = strchr(textEd.chars, textEd.text[textEd.cursor]);
		int index = at ? static_cast<int>(at - textEd.chars) : 0;
		const int step = heldMs >= 3000 ? 10 : heldMs >= 1200 ? 3 : 1;
		index = ((index + direction * step) % n + n) % n;
		textEd.text[textEd.cursor] = textEd.chars[index];
	}

	void textKey(const KeyEvent& e)
	{
		const size_t len = strlen(textEd.text);
		if (e.key == Key::up) textAdjust(+1, e.heldMs);
		else if (e.key == Key::down) textAdjust(-1, e.heldMs);
		else if (e.key == Key::left) { if (textEd.cursor > 0) textEd.cursor--; }
		else if (e.key == Key::right) { if (textEd.cursor < len && textEd.cursor < textEd.max) textEd.cursor++; }
		else if (e.repeat) return;
		else if (e.key == Key::mid)
		{
			if (textEd.cursor < len) memmove(&textEd.text[textEd.cursor], &textEd.text[textEd.cursor + 1], len - textEd.cursor);
			else if (len > 0) { textEd.text[len - 1] = '\0'; textEd.cursor--; }
		}
		else if (e.key == Key::set && textEd.done) textEd.done();
		else if (e.key == Key::back) pop();
	}

	void drawText()
	{
		const size_t len = strlen(textEd.text);
		const uint8_t width = COLS;
		const uint8_t first = textEd.cursor >= width ? textEd.cursor - width + 1 : 0;
		const int16_t y = ROW_Y[0];
		for (uint8_t col = 0; col < width && first + col <= len; col++)
		{
			const uint8_t i = first + col;
			const char c = i < len ? textEd.text[i] : '_';
			const int16_t x = col * 6;
			if (i == textEd.cursor)
			{
				g().fillRect(x, y - 1, 6, 10, SH110X_WHITE);
				g().setTextColor(SH110X_BLACK);
			}
			g().setCursor(x, y);
			g().print(c);
			g().setTextColor(SH110X_WHITE);
		}
		char count[12];
		snprintf(count, sizeof(count), "%u/%u", static_cast<unsigned>(len), textEd.max);
		drawRow(2, "UP/DN char L/R move");
		drawRow(3, "MID delete", count);
		drawFooter("SET keep  BACK cancel");
	}

	// ==========================================================================================
	// WiFi: device name, network and password are edited here, then Connect tries them and goes
	// back to the network in use if they don't work.  Clear forgets the saved network and name.
	// ==========================================================================================
	char wifiName[sizeof(Settings::deviceName)] = "";
	char wifiNet[net::SSID_SIZE] = "";
	char wifiPass[net::PASSWORD_SIZE] = "";
	bool wifiPassEdited = false;

	void wifiLoad()
	{
		strlcpy(wifiName, net::hostname(), sizeof(wifiName));
		strlcpy(wifiNet, net::ssid(), sizeof(wifiNet));
		wifiPass[0] = '\0';
		wifiPassEdited = false;
	}

	enum WifiIndex : uint8_t { WIFI_STATUS, WIFI_NAME, WIFI_NET, WIFI_PASS };

	void wifiValue(uint8_t which, char* out, size_t size)
	{
		switch (which)
		{
		case WIFI_STATUS: snprintf(out, size, "%s", net::wifiConnected() ? "connected" : "down"); break;
		case WIFI_NAME: snprintf(out, size, "%s", wifiName); break;
		case WIFI_NET: snprintf(out, size, "%s", wifiNet); break;
		case WIFI_PASS:
			snprintf(out, size, "%s", !wifiPassEdited ? (strcmp(wifiNet, net::ssid()) == 0 ? "unchanged" : "not set")
										: wifiPass[0] ? "new" : "none");
			break;
		}
	}

	void wifiNameEdited()
	{
		if (!settings::validDeviceName(textEd.text))
		{
			pop();
			showResult("Device name", "Letters, digits and", "- only, not at the", "start or end");
			return;
		}
		strlcpy(wifiName, textEd.text, sizeof(wifiName));
		pop();
	}

	void wifiPassDone()
	{
		strlcpy(wifiPass, textEd.text, sizeof(wifiPass));
		wifiPassEdited = true;
		pop();
	}

	void openWifiPass(uint8_t)
	{
		openText("WiFi password", wifiPassEdited ? wifiPass : "", net::PASSWORD_SIZE - 1, TEXT_ANY, wifiPassDone);
	}

	// A network was chosen: a different, secured network needs its password next.
	void wifiNetChosen(const char* ssid, bool open)
	{
		const bool changed = strcmp(ssid, wifiNet) != 0;
		strlcpy(wifiNet, ssid, sizeof(wifiNet));
		if (changed)
		{
			wifiPass[0] = '\0';
			wifiPassEdited = open;		// An open network needs no password
			if (!open) openWifiPass(0);
		}
	}

	void wifiSsidTyped()
	{
		char typed[net::SSID_SIZE];
		strlcpy(typed, textEd.text, sizeof(typed));
		pop();		// The text editor
		pop();		// The network list
		if (typed[0]) wifiNetChosen(typed, false);
	}

	constexpr uint8_t WIFI_SCAN_MAX = 12;
	net::Network wifiFound[WIFI_SCAN_MAX];
	Item wifiScanItems[WIFI_SCAN_MAX + 1];
	Menu wifiScanMenu = { "Networks", wifiScanItems, 0, nullptr, nullptr };

	void wifiScanValue(uint8_t i, char* out, size_t size)
	{
		snprintf(out, size, "%s%d", wifiFound[i].open ? "open " : "", wifiFound[i].rssi);
	}

	void wifiScanPicked(uint8_t i)
	{
		if (i >= wifiScanMenu.count - 1)
		{
			openText("Network name", "", net::SSID_SIZE - 1, TEXT_ANY, wifiSsidTyped);
			return;
		}
		pop();		// The list
		wifiNetChosen(wifiFound[i].ssid, wifiFound[i].open);
	}

	void openWifiScan(uint8_t)
	{
		showBusy("WiFi", "Looking for networks");
		const uint8_t n = net::scan(wifiFound, WIFI_SCAN_MAX);
		for (uint8_t i = 0; i < n; i++) wifiScanItems[i] = { wifiFound[i].ssid, wifiScanPicked, i, wifiScanValue };
		wifiScanItems[n] = { "Type a name...", wifiScanPicked, n, nullptr };
		wifiScanMenu.count = n + 1;
		discardKeys();
		openMenu(&wifiScanMenu);
	}

	void openWifiName(uint8_t)
	{
		openText("Device name", wifiName, sizeof(wifiName) - 1, TEXT_HOSTNAME, wifiNameEdited);
	}

	void wifiConnectConfirmed()
	{
		pop();
		net::join(wifiName, wifiNet, wifiPassEdited ? wifiPass : nullptr);
		openPage(PageId::wifiJoin);
	}

	void openWifiConnect(uint8_t)
	{
		char l0[48], l1[48], l2[48];		// askConfirm cuts them to the screen width
		snprintf(l0, sizeof(l0), "Join %s", wifiNet);
		snprintf(l1, sizeof(l1), "as %s?", wifiName);
		snprintf(l2, sizeof(l2), "Else back to %s", net::ssid());
		askConfirm("Connect", wifiConnectConfirmed, l0, l1, l2);
	}

	void wifiClearConfirmed()
	{
		pop();
		net::forget();
		wifiLoad();
		showResult("WiFi cleared", "Back to the built-in", net::ssid(), net::hostname());
	}

	void openWifiClear(uint8_t)
	{
		askConfirm("Clear WiFi", wifiClearConfirmed, "Forget the saved", "network and name?", "Back to built-in");
	}

	void openWifiStatus(uint8_t) { openPage(PageId::wifiStatus); }

	void drawWifiStatus()
	{
		char right[COLS + 1];
		drawRow(0, net::ssid(), net::onBuiltIn() ? "built-in" : "saved");
		if (net::wifiConnected())
		{
			drawRow(1, "IP", WiFi.localIP().toString().c_str());
			snprintf(right, sizeof(right), "%ddBm", WiFi.RSSI());
			drawRow(2, "Signal", right);
		}
		else
		{
			drawRow(1, "Not connected");
		}
		drawRow(3, "Name", net::hostname());
	}

	void drawWifiJoin()
	{
		char line[COLS + 1];
		switch (net::joinState())
		{
		case net::Join::trying:
			snprintf(line, sizeof(line), "Joining %s", net::joinSsid());
			drawRow(0, line);
			snprintf(line, sizeof(line), "%lus...", static_cast<unsigned long>(net::joinSeconds()));
			drawRow(1, line);
			break;
		case net::Join::joined:
			snprintf(line, sizeof(line), "Joined %s", net::joinSsid());
			drawRow(0, line);
			drawRow(1, "IP", net::wifiConnected() ? WiFi.localIP().toString().c_str() : "...");
			drawRow(2, "Saved");
			break;
		case net::Join::failed:
			snprintf(line, sizeof(line), "Couldn't join %s", net::joinSsid());
			drawRow(0, line);
			snprintf(line, sizeof(line), "Back to %s", net::ssid());
			drawRow(1, line);
			break;
		default: break;
		}
		drawFooter("BACK done");
	}

	// The device name, as WiFi > Name + Connect: tried on the network in use, kept once it works.
	void nameValue(uint8_t, char* out, size_t size)
	{
		snprintf(out, size, "%s", net::hostname());
	}

	void deviceNameEdited()
	{
		if (!settings::validDeviceName(textEd.text))
		{
			pop();
			showResult("Name", "Letters, digits and", "- only, not at the", "start or end");
			return;
		}
		char name[sizeof(Settings::deviceName)];
		strlcpy(name, textEd.text, sizeof(name));
		pop();
		if (strcmp(name, net::hostname()) == 0) return;
		net::join(name, net::ssid(), nullptr);
		LOGF("Device name changing to %s from the panel", name);
		openPage(PageId::wifiJoin);
	}

	void openDeviceName(uint8_t)
	{
		openText("Name", net::hostname(), sizeof(Settings::deviceName) - 1, TEXT_HOSTNAME, deviceNameEdited);
	}

	// ==========================================================================================
	// Menu tables
	// ==========================================================================================

	const Item MAIN_ITEMS[] = {
		{ "Battery", openSub, 2, nullptr },
		{ "WiFi", openSub, 1, nullptr },
		{ "SofarRTU2TCP", openSub, 0, nullptr },
	};
	const Menu MAIN_MENU = { "Menu", MAIN_ITEMS, sizeof(MAIN_ITEMS) / sizeof(MAIN_ITEMS[0]), nullptr, nullptr };

	const Item DEVICE_ITEMS[] = {
		{ "Name", openDeviceName, 0, nameValue },
		{ "Inverter", openModel, 0, modelValue },
		{ "Time zone", openZone, 0, zoneValue },
		{ "CT relay", openRelay, 0, relayValue },
		{ "TCP writes", openWrites, 0, writesValue },
		{ "Screen off", openScreen, 0, screenValue },
		{ "Restart device", openRestart, 0, nullptr },
	};
	const Menu DEVICE_MENU = { "SofarRTU2TCP", DEVICE_ITEMS, sizeof(DEVICE_ITEMS) / sizeof(DEVICE_ITEMS[0]), nullptr, nullptr };

	const Item BATTERY_ITEMS[] = {
		{ "Control", openControl, 0, controlValue },
		{ "Override", openNow, 0, nowValue },
		{ "Charge times", openSub, SUB_CHARGE, periodsValue },
		{ "Discharge times", openSub, SUB_DISCHARGE, periodsValue },
		{ "Limits", openLimits, 0, limitsValue },
		{ "Status", openBatteryStatus, 0, nullptr },
	};
	const Menu BATTERY_MENU = { "Battery", BATTERY_ITEMS, sizeof(BATTERY_ITEMS) / sizeof(BATTERY_ITEMS[0]), nullptr, nullptr };

	// The periods (PERIODS of each, Settings.h); arg indexes charge 0-4, then discharge 0-4.
	static_assert(PERIODS == 5, "the period menus below list five of each");
	const Item CHARGE_ITEMS[] = {
		{ "Charge 1", openPeriod, 0, periodValue }, { "Charge 2", openPeriod, 1, periodValue },
		{ "Charge 3", openPeriod, 2, periodValue }, { "Charge 4", openPeriod, 3, periodValue },
		{ "Charge 5", openPeriod, 4, periodValue },
	};
	const Menu CHARGE_MENU = { "Charge times", CHARGE_ITEMS, PERIODS, nullptr, nullptr };
	const Item DISCHARGE_ITEMS[] = {
		{ "Discharge 1", openPeriod, 5, periodValue }, { "Discharge 2", openPeriod, 6, periodValue },
		{ "Discharge 3", openPeriod, 7, periodValue }, { "Discharge 4", openPeriod, 8, periodValue },
		{ "Discharge 5", openPeriod, 9, periodValue },
	};
	const Menu DISCHARGE_MENU = { "Discharge times", DISCHARGE_ITEMS, PERIODS, nullptr, nullptr };

	const Item WIFI_ITEMS[] = {
		{ "Status", openWifiStatus, WIFI_STATUS, wifiValue },
		{ "Name", openWifiName, WIFI_NAME, wifiValue },
		{ "Network", openWifiScan, WIFI_NET, wifiValue },
		{ "Password", openWifiPass, WIFI_PASS, wifiValue },
		{ "Connect", openWifiConnect, 0, nullptr },
		{ "Clear", openWifiClear, 0, nullptr },
	};
	const Menu WIFI_MENU = { "WiFi", WIFI_ITEMS, sizeof(WIFI_ITEMS) / sizeof(WIFI_ITEMS[0]), wifiLoad, nullptr };

	void openSub(uint8_t which)
	{
		static const Menu* const SUBS[] = { &DEVICE_MENU, &WIFI_MENU, &BATTERY_MENU, &CHARGE_MENU, &DISCHARGE_MENU };
		openMenu(SUBS[which]);
	}

	void drawMenu(Frame& f)
	{
		const Menu& m = *f.menu;
		if (f.index < f.top) f.top = f.index;
		if (f.index >= f.top + ROWS) f.top = f.index - ROWS + 1;
		for (uint8_t row = 0; row < ROWS && f.top + row < m.count; row++)
		{
			const uint8_t i = f.top + row;
			char value[COLS + 1] = "";
			if (m.items[i].value)
			{
				m.items[i].value(m.items[i].arg, value, sizeof(value));
			}
			drawRow(row, m.items[i].label, value, i == f.index);
		}
	}

	// ==========================================================================================
	// Keys
	// ==========================================================================================
	bool isSelect(Key k) { return k == Key::set || k == Key::mid; }
	bool isBack(Key k) { return k == Key::back || k == Key::left; }

	void leaveMenu()
	{
		const Menu* m = top().menu;
		if (m && m->onLeave && !m->onLeave())
		{
			return;		// It asked a question first
		}
		pop();
	}

	void onKey(const KeyEvent& e)
	{
		if (safe)
		{
			return;
		}
		Frame& f = top();
		switch (f.kind)
		{
		case Kind::status:
			if (e.repeat) break;
			if (e.key == Key::left) f.index = (f.index + PAGE_COUNT - 1) % PAGE_COUNT;
			else if (e.key == Key::right) f.index = (f.index + 1) % PAGE_COUNT;
			else if (isSelect(e.key)) openMenu(&MAIN_MENU);
			else if (e.key == Key::back) display::setAwake(false);
			break;

		case Kind::menu:
		{
			const uint8_t count = f.menu->count;
			if (e.key == Key::up) f.index = (f.index + count - 1) % count;
			else if (e.key == Key::down) f.index = (f.index + 1) % count;
			else if (e.repeat) break;
			else if (isBack(e.key)) leaveMenu();
			else if (isSelect(e.key) || e.key == Key::right)
			{
				const Item& item = f.menu->items[f.index];
				item.open(item.arg);
			}
			break;
		}

		case Kind::edit:
			// UP/DOWN move between the fields (as in a menu), LEFT/RIGHT change the one picked
			// (hold to go faster).  (2026-12-30: the other way round felt backwards.)
			if (e.key == Key::up) editor.focus = (editor.focus + editor.count - 1) % editor.count;
			else if (e.key == Key::down) editor.focus = (editor.focus + 1) % editor.count;
			else if (e.key == Key::right) adjustFocused(+1, e.heldMs);
			else if (e.key == Key::left) adjustFocused(-1, e.heldMs);
			else if (e.repeat) break;
			else if (e.key == Key::back) pop();
			else if (isSelect(e.key) && editor.done) editor.done();
			break;

		case Kind::text:
			textKey(e);
			break;

		case Kind::confirm:
			if (e.repeat) break;
			if (isSelect(e.key) && confirmYes) confirmYes();
			else if (isBack(e.key)) pop();
			break;

		case Kind::result:
			if (!e.repeat) pop();
			break;

		case Kind::page:
			if (e.key == Key::up && f.top > 0) f.top--;
			else if (e.key == Key::down) {}
			else if (e.repeat) break;
			else if (isBack(e.key))
			{
				if (f.page == PageId::wifiJoin) wifiLoad();		// Show what is in use now
				pop();
			}
			break;
		}
		dirty = true;
	}

	// ==========================================================================================
	// Drawing
	// ==========================================================================================
	void draw()
	{
		g().clearDisplay();
		g().setTextColor(SH110X_WHITE);
		if (safe)
		{
			drawHeader("SAFE MODE");
			drawRow(0, "Repeated crashes:");
			drawRow(1, "WiFi + OTA only.");
			drawRow(2, "Upload a fixed build");
			drawRow(4, net::wifiConnected() ? WiFi.localIP().toString().c_str() : "WiFi connecting");
			display::show();
			return;
		}

		Frame& f = top();
		switch (f.kind)
		{
		case Kind::status:
			drawHeader(PAGE_TITLES[f.index]);
			if (f.index == 0) drawOverview();
			else if (f.index == 1) drawBattery();
			else if (f.index == 2) drawNetwork();
			else drawSystem();
			break;
		case Kind::menu:
			drawHeader(f.menu->title);
			drawMenu(f);
			break;
		case Kind::edit:
			drawHeader(editor.title);
			drawEditor();
			break;
		case Kind::text:
			drawHeader(textEd.title);
			drawText();
			break;
		case Kind::confirm:
			drawHeader(confirmTitle);
			for (uint8_t i = 0; i < 4; i++) drawRow(i, confirmLines[i]);
			drawFooter(confirmLines[3][0] ? "" : "SET yes    BACK no");
			break;
		case Kind::result:
			drawHeader(resultTitle);
			for (uint8_t i = 0; i < 3; i++) drawRow(i, resultLines[i]);
			break;
		case Kind::page:
			switch (f.page)
			{
			case PageId::wifiStatus: drawHeader("WiFi"); drawWifiStatus(); break;
			case PageId::wifiJoin: drawHeader("Connect"); drawWifiJoin(); break;
			case PageId::battery: drawHeader("Battery"); drawBattery(); break;
			default: break;
			}
			break;
		}
		display::show();
	}
}

namespace ui
{
	uint32_t msSinceKey()
	{
		return millis() - lastActivity;
	}

	void begin(bool safeMode)
	{
		safe = safeMode;
		lastActivity = millis();
		dirty = true;
	}

	void loop()
	{
		const uint32_t now = millis();
		KeyEvent e;
		while (buttons::next(e))
		{
			if (!e.repeat)
			{
				LOGF("Key: %s", buttons::name(e.key));
			}
			lastActivity = now;
			if (!display::awake())
			{
				// The press that wakes the screen does nothing else.
				display::setAwake(true);
				goHome();
				discardKeys();
				break;
			}
			onKey(e);
		}

		if (!display::present() || !display::awake())
		{
			return;
		}

		// Sleep after the timeout (saves the OLED), back to the overview so waking is predictable.
		// Unsaved time-of-use edits are lost, as if BACK had been pressed.
		const uint16_t timeout = settings::get().screenTimeoutSeconds;
		if (timeout && now - lastActivity >= timeout * 1000UL)
		{
			goHome();
			display::setAwake(false);
			return;
		}

		// millis() again, not now: a key handled above may have run the action and shown its result after
		// now was taken, and "now - resultShownAt" would wrap and hide the result at once.
		if (top().kind == Kind::result && millis() - resultShownAt >= RESULT_SHOW_MS)
		{
			pop();
		}

		if (dirty || now - lastDraw >= REDRAW_MS)
		{
			blink = (now / 1000) % 2;
			draw();
			lastDraw = now;
			dirty = false;
		}
	}
}
