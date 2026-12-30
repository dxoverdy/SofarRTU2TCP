/*
config.h - user-tunable settings for SofarRTU2TCP.

Credentials live in secrets.h (copy secrets.h.example).  GPIOs live in pins.h.
*/
#pragma once

#include <stdint.h>

// Firmware version, shown on the display and in the boot log.
#define FW_VERSION "v1.0.0"

// Default device name: hostname and mDNS name (<name>.local) for OTA and the web panel.  It can be
// changed on the panel (WiFi -> Name) or the web panel; WiFi -> Clear puts it back to this.
#define DEVICE_NAME "SofarRTU2TCP"

// Product name in the log banner (NetLog.cpp, shared with AlphaRTU2TCP).
#define PRODUCT_NAME "SofarRTU2TCP"

// ---------------------------------------------------------------------------------------------
// Inverter (RS485 / Modbus RTU)
// ---------------------------------------------------------------------------------------------

// Modbus slave address.  0x01 is the Sofar default (and what the old Sofar2mqtt used).
#define INVERTER_SLAVE_ID 0x01

// A register every supported inverter answers, read to find the inverter (and the baud rate) and
// as the circuit breaker's health check.  0x0200 = running state on the ME3000SP (every Sofar
// document and every project agrees - docs/REGISTERS.md).  Read-only.
constexpr uint16_t HEALTH_CHECK_REGISTER = 0x0200;

// Fixed baud rate, or 0 to try the common rates on boot until the inverter answers.
// Sofar's documents give 9600 only (tried first).
constexpr uint32_t INVERTER_BAUD_RATE = 0;

// Sofar's own function codes whose replies carry a byte count, so the RS485 layer can size them:
// 0x42 passive-mode command, 0x49 heartbeat (docs/REGISTERS.md).  Used by the shared ModbusRtu.cpp.
#define RTU_BYTE_COUNTED_VENDOR_FUNCTIONS , 0x42, 0x49

// Minimum gap between Modbus commands.  0 = no pacing.  If you see sporadic NO-RSP, try 300.
constexpr uint32_t RS485_MIN_COMMAND_INTERVAL_MS = 0;

// How long to wait for each byte of a reply.
constexpr uint32_t RS485_BYTE_TIMEOUT_MS = 400;
// Function 04 (settings, information) on the surveyed ME3000SP: replies took 0.2-1.1 s (survey
// 2026-12-30), so these reads wait longer.  Only the first 16 registers of a 04 reply are real and
// a start off a 16-register boundary gets no reply or the wrong block, so the box reads 04 as
// whole 16-register blocks and cuts out what was asked for (Bus.cpp, docs/ME3000SP-SURVEY.md).
constexpr uint32_t RS485_INPUT_REPLY_TIMEOUT_MS = 1600;
constexpr uint16_t RS485_INPUT_BLOCK = 16;
// Try again this many times when the inverter doesn't reply (or the reply is garbled), before a
// Modbus TCP client or the panel is told it failed.  Overnight on a SMILE-B3, about 1 in 1,300
// requests went unanswered and the next one worked (AlphaRTU2TCP).  Modbus exceptions are never retried.
constexpr uint8_t RS485_RETRIES = 1;
// Circuit breaker: after this many failed requests in a row, stop asking the inverter for
// RS485_PAUSE_MS (requests fail at once), then try one.  Everything runs in one loop, so without
// this a silent inverter holds every client and the front panel up for ~1s per request.
constexpr uint8_t RS485_FAILURES_BEFORE_PAUSE = 3;
constexpr uint32_t RS485_PAUSE_MS = 5000;

// Register values are reused for this long, shared by the front panel and every Modbus TCP
// client, so the RS485 link isn't asked the same thing repeatedly.  0 = no caching.
constexpr uint32_t REGISTER_CACHE_SECONDS = 10;

// ---------------------------------------------------------------------------------------------
// Modbus TCP on port 502 of the box's WiFi address
// ---------------------------------------------------------------------------------------------
// Off: nothing on port 502 (the panel and web panel still work).
constexpr bool ENABLE_MODBUS_TCP = true;
constexpr uint16_t MODBUS_TCP_PORT = 502;
// Anything on your network can use port 502.  Writes (functions 6 and 16) passed through to the
// inverter change its settings.  Off by default (panel: Connections > TCP writes), and even when
// on, only registers in this range are passed on: Sofar's work-mode block (0x1200 work mode,
// 0x1201-0x1206 timed charge/discharge, 0x1207-0x120F time of use, 0x1211-0x1215 passive mode).
// Everything else - grid/safety (0x1000-0x10A4), battery (0x10B0-0x10BC), remote on/off
// (0x1040-0x1042), calibration, factory - is refused whatever the setting.  Whether an ME3000SP
// has the 0x1200 block at all is for the register survey (docs/REGISTERS.md).
// Functions other than 03/04/06/16 (Sofar's 0x13 settings writes, 0x30 factory reset, 0x42...)
// are never passed through.
constexpr bool MODBUS_TCP_ALLOW_WRITES = false;
constexpr uint16_t MODBUS_TCP_WRITABLE_FIRST = 0x1200;
constexpr uint16_t MODBUS_TCP_WRITABLE_LAST = 0x1215;
// The box's own control registers (src/Control.h: mode, manual override, the four periods), at
// 0xA000 upwards - an address range Sofar doesn't use.  Writable by any client when true, which
// is how Home Assistant drives the battery.  They only act when Battery control is on.
constexpr bool MODBUS_TCP_ALLOW_CONTROL = true;
constexpr uint8_t MODBUS_TCP_MAX_CLIENTS = 4;

// ---------------------------------------------------------------------------------------------
// Battery control (src/Control.h): passive-mode commands and the built-in schedule.
// Off until turned on (panel: Battery > Control, or Modbus TCP 0xA000).  Needs the inverter in
// Passive mode on its own screen: Settings > 12. Work Mode Set > 4. Set Passive Mode.
// ---------------------------------------------------------------------------------------------
// The ME3000SP's limit for charge/discharge commands (Sofar's passive-mode document: 0-3000 W).
constexpr uint16_t CONTROL_MAX_WATTS = 3000;
// The hybrids' (HYD 3000-6000 ES): Colin McGerty's Sofar2mqtt used 6000 W for its hybrid build.
// settings::maxWatts() picks one by the inverter model.
constexpr uint16_t CONTROL_MAX_WATTS_HYBRID = 6000;
// Heartbeat (function 0x49) interval.  Sofar: "the slave loses the heartbeat signal for 1 minute
// and then goes into standby mode ... send a heartbeat every 1 to 10 seconds".
constexpr uint32_t CONTROL_HEARTBEAT_MS = 10000;
// How often the schedule is worked out (and the inverter checked against it).
constexpr uint32_t CONTROL_DECIDE_MS = 10000;
// If the inverter's running state hasn't matched the command for this long (and its own
// start-up countdown, 0x022A, is at 0), the command is sent again.  The old Node-RED flow
// re-sent every 10s when the state was wrong; this is gentler.
constexpr uint32_t CONTROL_VERIFY_MS = 90000;
// A command the inverter refused (or didn't answer) is retried after this long - and after
// CONTROL_RETRIES_BEFORE_SLOW refusals in a row (e.g. it isn't in Passive mode), every
// CONTROL_SLOW_RETRY_MS instead, so the log isn't flooded.
constexpr uint32_t CONTROL_RETRY_MS = 30000;
constexpr uint8_t CONTROL_RETRIES_BEFORE_SLOW = 4;
constexpr uint32_t CONTROL_SLOW_RETRY_MS = 300000;
// After a charge period reaches its target the battery is held (standby, house on the grid) until
// the window ends; charging only resumes if the charge falls this many % below the target.
// Likewise a discharge period stops at its floor and resumes this many % above it.
constexpr uint8_t CONTROL_SOC_HYSTERESIS = 3;
// The guard on Auto (Control.h): what counts as the battery charging/discharging or the grid
// exporting/importing, and the shortest time between its switches (Sofar: going from standby to
// working ramps up slowly and restarts a countdown, so don't flap).
constexpr int32_t CONTROL_GUARD_WATTS = 100;
constexpr uint32_t CONTROL_GUARD_DWELL_MS = 60000;

// ---------------------------------------------------------------------------------------------
// The CT relay (pins.h PIN_CT_RELAY, GPIO4; only with SofarRTU2TCP > CT relay > Fitted = Yes).
// On = pin high = relay clicked (its LED lit): cuts the inverter's CT - e.g. while its load is fed
// from another supply - and the box can put the battery in standby at the same time so it doesn't
// fight that supply.  Off = pin low = relay released: CT connected, normal.  (The old ESP8266
// sketch used D5, i.e. GPIO14 - the MID key here.)  The panel shows "Off: <text>" / "On: <text>"
// (at most 7 characters).
// ---------------------------------------------------------------------------------------------
#define CT_RELAY_LOW_TEXT "CT on"
#define CT_RELAY_HIGH_TEXT "CT cut"

// ---------------------------------------------------------------------------------------------
// Front panel
// ---------------------------------------------------------------------------------------------
constexpr bool ENABLE_BUTTONS = true;

// ---------------------------------------------------------------------------------------------
// Resilience
// ---------------------------------------------------------------------------------------------

// Restart the device every N hours, or 0 to never.  Uses 64-bit uptime so any value works.
constexpr uint32_t FORCE_RESTART_HOURS = 0;

// Restart if WiFi has been down this long (0 = never).  Reconnection is otherwise automatic.
constexpr uint32_t WIFI_DOWN_RESTART_MINUTES = 30;

// If the firmware crashes this many times in a row shortly after boot, start in safe mode:
// WiFi + OTA only, so a bad build can be replaced without a USB cable.
constexpr uint8_t SAFE_MODE_CRASH_THRESHOLD = 3;
// Uptime after which a boot is considered good and the crash counter is cleared.
constexpr uint32_t SAFE_MODE_STABLE_SECONDS = 60;

// ---------------------------------------------------------------------------------------------
// Time zone for the battery schedule: a name from src/TimeZones.cpp.  UTC by default: Economy 7
// meters switch on GMT all year (00:30-07:30 GMT is 01:30-08:30 in summer), so the periods are in
// GMT and never need moving for BST.  The zone is a setting (panel SofarRTU2TCP > Time zone, web
// API POST /api/settings timeZone=Europe/London); in a zone with summer time the periods follow the
// local clock and moving them when the clocks change is up to the user.  The clock comes from NTP
// (the ESP32 keeps time between syncs).  Until it has been set once since boot, the schedule
// can't run and the box asks the inverter for Auto (normal self-use).
// ---------------------------------------------------------------------------------------------
#define CLOCK_TIMEZONE "UTC"
#define CLOCK_NTP_SERVER_1 "pool.ntp.org"
#define CLOCK_NTP_SERVER_2 "time.cloudflare.com"

// ---------------------------------------------------------------------------------------------
// Diagnostics (serial output at 115200 baud, and over the network - see src/NetLog.h)
// ---------------------------------------------------------------------------------------------
// Log readable over WiFi: nc <DEVICE_NAME>.local 23.  Read-only.  The history (start-up messages
// included) is sent first when you connect.
constexpr bool ENABLE_NETWORK_LOG = true;
constexpr uint16_t NETWORK_LOG_PORT = 23;
constexpr size_t NETWORK_LOG_HISTORY_BYTES = 4096;

#define RTU_DEBUG                 // General progress and errors
//#define RTU_DEBUG_LEVEL2        // Verbose tracing
//#define RTU_DEBUG_TX_RX         // Hex dump of every Modbus RTU frame sent and received

// ---------------------------------------------------------------------------------------------
// Web panel (src/WebPanel.h): http://<DEVICE_NAME>.local/ - the live screen with its buttons, plus
// a small JSON API for settings and status.  Login: user WEB_USER, password OTA_PASSWORD from
// secrets.h (define WEB_PASSWORD there to use a different one).  Plain HTTP: home network only.
// ---------------------------------------------------------------------------------------------
constexpr bool ENABLE_WEB_PANEL = true;
constexpr uint16_t WEB_PORT = 80;
#define WEB_USER "admin"
