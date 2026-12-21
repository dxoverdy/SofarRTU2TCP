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

Inverter settings (time of use) are read into a working copy when their menu opens, edited
there, then written back as one block and read back to prove they stuck.
*/
#include "Ui.h"

#include <WiFi.h>

#include "config.h"
#include "Bus.h"
#include "Buttons.h"
#include "CtRelay.h"
#include "Display.h"
#include "EthBridge.h"
#include "Inverter.h"
#include "Log.h"
#include "ModbusTcp.h"
#include "Net.h"
#include "Settings.h"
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
	//   * alive   R inverter answering on RS485   W WiFi   E Ethernet link
	//   G gateway (answering Modbus TCP ourselves) / N forwarding to the inverter's own server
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
		snprintf(flags, sizeof(flags), "%c%c%c%c%c%c", blink ? '*' : ' ', inverter::online() ? 'R' : ' ',
				 net::wifiConnected() ? 'W' : ' ', bridge::linkUp() ? 'E' : ' ',
				 st == modbustcp::State::forwarded ? 'N' : st == modbustcp::State::gateway ? 'G' : ' ',
				 clients ? static_cast<char>('0' + (clients > 9 ? 9 : clients)) : ' ');
		g().setCursor(display::WIDTH - 6 * 6, 0);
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
	enum class PageId : uint8_t { none, wifiStatus, wifiJoin };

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
	const char* const PAGE_TITLES[] = { "Overview", "Network", "System" };
	constexpr uint8_t PAGE_COUNT = 3;

	// PROVISIONAL figures (registers and scaling from the old Sofar2mqtt - see Inverter.h).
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
		drawRow(0, inverter::runStateName(s.runState), right);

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
		drawRow(2, "TCP 502", modbustcp::state() == modbustcp::State::gateway ? right : modbustcp::stateName());
		const IPAddress client = bridge::clientIp();
		drawRow(3, "Inverter", !bridge::started() ? "no Ethernet" : static_cast<uint32_t>(client) ? client.toString().c_str()
												 : bridge::linkUp() ? "link up" : "no link");
		drawRow(4, "Modbus TCP", modbustcp::stateName());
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
		drawRow(3, "CT relay", ctrelay::on() ? "on" : "off");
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

	void relayValue(uint8_t, char* out, size_t size)
	{
		snprintf(out, size, "%s", ctrelay::on() ? "On" : "Off");
	}

	void relayEdited()
	{
		settings::get().ctRelay = editor.fields[0].value != 0;
		settings::save();
		ctrelay::apply();
		pop();
	}

	void openRelay(uint8_t)
	{
		newEditor("CT relay", relayEdited);
		addField("Relay", FieldKind::choice, settings::get().ctRelay ? 1 : 0, 0, 1, 1, true, ':', ON_OFF);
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
	// Connections: Ethernet bridge, inverter cloud, Modbus TCP mode, TCP writes
	// ==========================================================================================
	const char* const MTCP_MODES[] = { "Auto", "RS485 only", "Inverter's", "Off" };	// ModbusTcpMode order
	const char* const WRITES[] = { "Read-only", "Allowed" };
	enum ConnIndex : uint8_t { CONN_ETHERNET, CONN_CLOUD, CONN_MODBUS, CONN_WRITES };

	void connValue(uint8_t which, char* out, size_t size)
	{
		const Settings& s = settings::get();
		switch (which)
		{
		case CONN_ETHERNET: snprintf(out, size, "%s", s.ethernet ? "On" : "Off"); break;
		case CONN_CLOUD: snprintf(out, size, "%s", !s.ethernet ? "(no LAN)" : s.cloud ? "On" : "Off"); break;
		case CONN_MODBUS: snprintf(out, size, "%s", MTCP_MODES[s.modbusTcpMode]); break;
		case CONN_WRITES: snprintf(out, size, "%s", WRITES[s.modbusTcpWrites ? 1 : 0]); break;
		default: out[0] = '\0'; break;
		}
	}

	uint8_t connChoice = 0;

	void connRestartNow()
	{
		showBusy("Restart", "Restarting...");
		delay(300);
		ESP.restart();
	}

	void cloudOffConfirmed()
	{
		settings::get().cloud = false;
		settings::save();
		LOGF("Connections: inverter cloud turned off from the panel");
		popTo(Kind::menu);
	}

	void connEdited()
	{
		Settings& s = settings::get();
		const int32_t v = editor.fields[0].value;
		if (connChoice == CONN_CLOUD && v == 0 && s.cloud)
		{
			// A SMILE-B3 stops answering RS485 about 7 minutes after losing the internet
			// (tested 2026-12-18), which takes the panel and the RS485 gateway down with it.
			askConfirm("WARNING", cloudOffConfirmed, "A SMILE-B3 stops its", "RS485 ~7min after it", "loses the internet:", "SET: off anyway");
			return;
		}
		bool needsRestart = false;
		switch (connChoice)
		{
		case CONN_ETHERNET: needsRestart = s.ethernet != (v != 0); s.ethernet = v != 0; break;
		case CONN_CLOUD: s.cloud = v != 0; break;
		case CONN_MODBUS: needsRestart = s.modbusTcpMode != v; s.modbusTcpMode = static_cast<uint8_t>(v); break;
		case CONN_WRITES: s.modbusTcpWrites = v != 0; break;
		default: break;
		}
		settings::save();
		LOGF("Connections changed from the panel");
		pop();
		if (needsRestart)
		{
			askConfirm("Connections", connRestartNow, "Saved. It takes effect", "after a restart.", "Restart now?", "SET yes  BACK later");
		}
	}

	void openConn(uint8_t which)
	{
		const Settings& s = settings::get();
		connChoice = which;
		static const char* const TITLES[] = { "Ethernet bridge", "Inverter cloud", "Modbus TCP", "TCP writes" };
		newEditor(TITLES[which], connEdited);
		switch (which)
		{
		case CONN_ETHERNET: addField("Bridge", FieldKind::choice, s.ethernet, 0, 1, 1, true, ':', ON_OFF); break;
		case CONN_CLOUD: addField("Internet", FieldKind::choice, s.cloud, 0, 1, 1, true, ':', ON_OFF); break;
		case CONN_MODBUS: addField("Serve", FieldKind::choice, s.modbusTcpMode, 0, 3, 1, true, ':', MTCP_MODES); break;
		case CONN_WRITES: addField("Writes", FieldKind::choice, s.modbusTcpWrites, 0, 1, 1, true, ':', WRITES); break;
		default: return;
		}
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

	// ==========================================================================================
	// Menu tables
	// ==========================================================================================

	const Item MAIN_ITEMS[] = {
		{ "Connections", openSub, 1, nullptr },
		{ "WiFi", openSub, 2, nullptr },
		{ "SofarRTU2TCP", openSub, 0, nullptr },
	};
	const Menu MAIN_MENU = { "Menu", MAIN_ITEMS, sizeof(MAIN_ITEMS) / sizeof(MAIN_ITEMS[0]), nullptr, nullptr };

	const Item DEVICE_ITEMS[] = {
		{ "CT relay", openRelay, 0, relayValue },
		{ "Screen off", openScreen, 0, screenValue },
		{ "Restart device", openRestart, 0, nullptr },
	};
	const Menu DEVICE_MENU = { "SofarRTU2TCP", DEVICE_ITEMS, sizeof(DEVICE_ITEMS) / sizeof(DEVICE_ITEMS[0]), nullptr, nullptr };

	const Item CONN_ITEMS[] = {
		{ "Ethernet bridge", openConn, CONN_ETHERNET, connValue },
		{ "Inverter cloud", openConn, CONN_CLOUD, connValue },
		{ "Modbus TCP", openConn, CONN_MODBUS, connValue },
		{ "TCP writes", openConn, CONN_WRITES, connValue },
	};
	const Menu CONN_MENU = { "Connections", CONN_ITEMS, sizeof(CONN_ITEMS) / sizeof(CONN_ITEMS[0]), nullptr, nullptr };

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
		static const Menu* const SUBS[] = { &DEVICE_MENU, &CONN_MENU, &WIFI_MENU };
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
			if (e.key == Key::up) adjustFocused(+1, e.heldMs);
			else if (e.key == Key::down) adjustFocused(-1, e.heldMs);
			else if (e.key == Key::left) editor.focus = (editor.focus + editor.count - 1) % editor.count;
			else if (e.key == Key::right) editor.focus = (editor.focus + 1) % editor.count;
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
			else if (f.index == 1) drawNetwork();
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

		if (top().kind == Kind::result && now - resultShownAt >= RESULT_SHOW_MS)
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
