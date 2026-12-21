/*
config.h - user-tunable settings for SofarRTU2TCP.

Credentials live in secrets.h (copy secrets.h.example).  GPIOs live in pins.h.
*/
#pragma once

#include <stdint.h>

// Firmware version, shown on the display and in the boot log.
#define FW_VERSION "v0.1.0"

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
// as the circuit breaker's health check.  0x0200 = running state on an ME3000SP (from Sofar2mqtt).
// Read-only.  TO CONFIRM in the register survey.
constexpr uint16_t HEALTH_CHECK_REGISTER = 0x0200;

// Fixed baud rate, or 0 to try the common rates on boot until the inverter answers.
// Sofar ME3000SP: 9600 (Sofar2mqtt).
constexpr uint32_t INVERTER_BAUD_RATE = 0;

// Minimum gap between Modbus commands.  0 = no pacing.  If you see sporadic NO-RSP, try 300.
constexpr uint32_t RS485_MIN_COMMAND_INTERVAL_MS = 0;

// How long to wait for each byte of a reply.
constexpr uint32_t RS485_BYTE_TIMEOUT_MS = 400;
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
// Ethernet bridge (W5500)
// ---------------------------------------------------------------------------------------------
// Shared with AlphaRTU2TCP: a W5500 facing an inverter's LAN port, handing it an address and NATing
// its traffic out over WiFi.  The ME3000SP has no LAN port as far as we know, so it's off.  Its pins
// clash with PIN_CT_RELAY (pins.h).
constexpr bool ENABLE_ETHERNET_BRIDGE = false;
// Private subnet on the inverter side.  Must not overlap your home network.
#define BRIDGE_IP       192, 168, 50, 1
#define BRIDGE_NETMASK  255, 255, 255, 0
// DNS offered to the inverter.  0,0,0,0 = pass on whatever DNS server your router gave us.
#define BRIDGE_DNS      0, 0, 0, 0
#define BRIDGE_FALLBACK_DNS 1, 1, 1, 1
// SPI clock for the W5500.  Lower it if you see Ethernet errors with long wires on a protoboard.
constexpr uint8_t W5500_SPI_MHZ = 16;

// ---------------------------------------------------------------------------------------------
// Modbus TCP on port 502 of the box's WiFi address
// ---------------------------------------------------------------------------------------------
//   automatic    Serve Modbus TCP ourselves (translated to RS485) from boot.  Whenever the inverter
//                gets an Ethernet address, check whether it has its own Modbus TCP server; if it
//                does, stop ours and forward port 502 straight to it (and fall back if it stops).
//   gatewayOnly  Always translate to RS485 (never forward).
//   forwardOnly  Always forward to the inverter's own server (needs the Ethernet bridge).
//   off          Nothing on port 502.
enum class ModbusTcpMode { automatic, gatewayOnly, forwardOnly, off };
constexpr ModbusTcpMode MODBUS_TCP_MODE = ModbusTcpMode::automatic;
constexpr uint16_t MODBUS_TCP_PORT = 502;
// Port of the inverter's own Modbus TCP server, when relaying to it.
constexpr uint16_t MODBUS_TCP_RELAY_PORT = 502;
// Anything on your network can use port 502.  Writes (functions 6 and 16) change inverter
// settings - set false to make the gateway read-only.
// Off until the register survey says which Sofar registers are safe to write.
constexpr bool MODBUS_TCP_ALLOW_WRITES = false;
constexpr uint8_t MODBUS_TCP_MAX_CLIENTS = 4;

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
// Time zone (for the coming Economy 7 schedule): a name from src/TimeZones.cpp.
// ---------------------------------------------------------------------------------------------
#define CLOCK_TIMEZONE "Europe/London"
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
