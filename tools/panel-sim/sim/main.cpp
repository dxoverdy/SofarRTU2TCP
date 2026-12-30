/*
main.cpp - plays a scripted tour of key presses through the real src/Ui.cpp and saves each
screen as a frame (PGM) plus an index line: file, how long to show it (ms), still name, caption.

	panel-sim <output folder>
*/
#include <string>
#include <sys/stat.h>

#include "Sim.h"
#include "Settings.h"
#include "Control.h"
#include "Inverter.h"
#include "Ui.h"

namespace sim
{
	void setStart(uint32_t ms);
}

namespace
{
	std::string outDir;
	FILE* indexFile = nullptr;
	int frameCount = 0;
	std::string busyCaption;
	int busyShowMs = 0;

	void writeFrame(const uint8_t* pixels, const char* caption, int showMs, const char* still)
	{
		char name[32];
		snprintf(name, sizeof(name), "frame%03d.pgm", frameCount++);
		FILE* f = fopen((outDir + "/" + name).c_str(), "wb");
		if (!f) { perror(name); exit(1); }
		fprintf(f, "P5\n%d %d\n255\n", sim::W, sim::H);
		for (int i = 0; i < sim::W * sim::H; i++) fputc(pixels[i] ? 255 : 0, f);
		fclose(f);
		fprintf(indexFile, "%s\t%d\t%s\t%s\n", name, showMs, still ? still : "", caption);
	}

	void tick(uint32_t ms)
	{
		for (uint32_t t = 0; t < ms; t += 10)
		{
			sim::nowMs += 10;
			control::loop();
			ui::loop();
		}
	}

	void press(Key key, uint32_t settleMs = 200)
	{
		sim::pushKey(key, false, 0);
		tick(settleMs);
	}

	[[maybe_unused]] void presses(Key key, int n)
	{
		for (int i = 0; i < n; i++) press(key);
	}

	// Snapshot what the panel is showing now.
	void snap(const char* caption, int showMs = 900, const char* still = nullptr)
	{
		writeFrame(sim::shown, caption, showMs, still);
	}

	// Press a key that starts slow work; keep the "please wait" screen it shows first.
	void pressShowingBusy(Key key, const char* caption)
	{
		busyCaption = caption;
		busyShowMs = 700;
		sim::captureBusy = true;
		press(key);
		sim::captureBusy = false;
	}
}

namespace sim
{
	void onShow()
	{
		if (!captureBusy) return;
		captureBusy = false;
		writeFrame(shown, busyCaption.c_str(), busyShowMs, nullptr);
	}
}

int main(int argc, char** argv)
{
	if (argc < 2) { fprintf(stderr, "usage: %s <output folder>\n", argv[0]); return 2; }
	outDir = argv[1];
	mkdir(outDir.c_str(), 0755);
	indexFile = fopen((outDir + "/index.tsv").c_str(), "w");
	if (!indexFile) { perror("index.tsv"); return 1; }
	setenv("TZ", "UTC0", 1);
	tzset();

	// Up 3 days 4h32m.  Odd on purpose, and ticks are 10ms, so millis() is always odd: Ui.cpp stamps
	// reads with "millis() | 1", and on an even millisecond "millis() - stamp" wraps to ~49.7 days
	// until the next redraw (the clock page then shows a date weeks ahead for half a second).
	sim::nowMs = ((3 * 24 + 4) * 3600 + 32 * 60) * 1000UL + 1;
	sim::setStart(sim::nowMs);
	settings::begin();
	settings::get().relayFitted = true;		// A box with the relay
	inverter::begin();
	control::begin();
	ui::begin(false);
	tick(600);

	// 1. Status pages
	snap("Overview: + charging / + exporting", 2500, "overview");
	press(Key::right); snap("RIGHT: Battery page (control off)", 2000);
	press(Key::right); snap("RIGHT: Network page", 2000, "network");
	press(Key::right); snap("RIGHT: System page", 2000, "system");
	press(Key::right);

	// 2. The menu
	press(Key::set); snap("SET: the menu", 2000, "menu");

	// 3. Battery: control on, a period, the override, limits, status.  In an editor UP/DOWN pick
	//    the field and LEFT/RIGHT change it.
	press(Key::set); snap("Battery: control and the schedule", 2500, "battery");
	press(Key::set); press(Key::right); snap("RIGHT changes it: On", 1200);
	press(Key::set); snap("Reminder: Passive mode first", 2500, "battery-control-on");
	press(Key::set); tick(1500); snap("Control on", 1500);
	presses(Key::down, 2); press(Key::set); snap("Charge times: five periods", 2000, "battery-charge-periods");
	press(Key::set); snap("Charge 1: Economy 7", 2500, "battery-period");
	presses(Key::down, 2); snap("DOWN picks a field", 1200);
	press(Key::back); press(Key::back); press(Key::up); press(Key::set); snap("Override: whatever the schedule", 2200, "battery-now");
	press(Key::back);
	presses(Key::down, 3); press(Key::set); snap("Limits: ceiling, floor, at min", 2500, "battery-limits");
	press(Key::back);
	press(Key::down); press(Key::set); tick(1000); snap("Status: asking, why, reply", 2500, "battery-status");
	press(Key::back); press(Key::back);

	// 4. WiFi (as AlphaRTU2TCP's tour)
	press(Key::down); press(Key::set); snap("WiFi: change networks", 1800, "wifi-menu");
	press(Key::set); snap("Status: in use, IP, name", 1800, "wifi-status");
	press(Key::left);
	press(Key::down); press(Key::set); snap("Name: the device name", 1000);
	presses(Key::left, 4); snap("LEFT/RIGHT move, UP/DOWN change", 1600, "wifi-name");
	press(Key::back);
	press(Key::down); pressShowingBusy(Key::set, "Network: scans");
	snap("Networks, strongest first", 2000, "wifi-networks");
	press(Key::down); press(Key::set); snap("Secured: asks for the password", 1400);
	presses(Key::up, 3); snap("Type it with the keys", 900);
	press(Key::right); presses(Key::up, 5); snap("Type it with the keys", 1200, "wifi-password");
	press(Key::set); snap("SET keeps it", 1000);
	presses(Key::down, 2); press(Key::set); snap("Connect: confirm first", 2000, "wifi-connect");
	press(Key::set); tick(2000); snap("Tries for 25s, else goes back", 1400);
	tick(5000); snap("Joined: now it's saved", 2000, "wifi-joined");
	press(Key::back); press(Key::left);

	// 5. The box's own settings, home
	press(Key::down); press(Key::set); snap("SofarRTU2TCP: the box's settings", 2000, "device");
	press(Key::down); press(Key::set); snap("Inverter: which Sofar", 2000, "device-inverter");
	press(Key::back);
	press(Key::down); press(Key::set); snap("Time zone: UTC never shifts", 2000, "device-timezone");
	press(Key::back);
	press(Key::down); press(Key::set); snap("CT relay: fitted, pin, standby", 2500, "device-relay");
	press(Key::back);
	press(Key::left); press(Key::left);
	press(Key::right); tick(500); snap("Battery page: control on", 2000, "battery-page");
	press(Key::left); tick(500); snap("Home", 2000);

	fclose(indexFile);
	fprintf(stderr, "%d frames in %s\n", frameCount, outDir.c_str());
	return 0;
}
