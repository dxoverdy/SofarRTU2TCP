#include "Settings.h"

#include <Preferences.h>
#include <string.h>

#include "config.h"
#include "Log.h"

namespace
{
	Settings current;
	Preferences prefs;
	const char* NAMESPACE = "s2t";

	template <typename T>
	T clampValue(T value, T low, T high)
	{
		return value < low ? low : (value > high ? high : value);
	}

	void validate(Settings& s)
	{
		if (timezones::find(s.timeZone) < 0)
		{
			strlcpy(s.timeZone, timezones::find(CLOCK_TIMEZONE) < 0 ? timezones::name(0) : CLOCK_TIMEZONE, sizeof(s.timeZone));
		}
		if (!settings::validDeviceName(s.deviceName))
		{
			strlcpy(s.deviceName, DEVICE_NAME, sizeof(s.deviceName));
		}
		if (s.modbusTcpMode > static_cast<uint8_t>(ModbusTcpMode::off))
		{
			s.modbusTcpMode = static_cast<uint8_t>(MODBUS_TCP_MODE);
		}
		if (s.screenTimeoutSeconds != 0)
		{
			s.screenTimeoutSeconds = clampValue<uint16_t>(s.screenTimeoutSeconds, 10, 3600);
		}
	}
}

namespace settings
{
	void begin()
	{
		prefs.begin(NAMESPACE, false);
		const Settings defaults;
		current.screenTimeoutSeconds = prefs.getUShort("scrTo", defaults.screenTimeoutSeconds);
		if (prefs.isKey("tz")) prefs.getString("tz", current.timeZone, sizeof(current.timeZone));
		current.ctRelay = prefs.getBool("ctRelay", defaults.ctRelay);
		if (prefs.isKey("name")) prefs.getString("name", current.deviceName, sizeof(current.deviceName));
		if (prefs.isKey("ssid")) prefs.getString("ssid", current.wifiSsid, sizeof(current.wifiSsid));
		if (prefs.isKey("wpass")) prefs.getString("wpass", current.wifiPassword, sizeof(current.wifiPassword));
		current.ethernet = prefs.getBool("eth", defaults.ethernet);
		current.cloud = prefs.getBool("cloud", defaults.cloud);
		current.modbusTcpMode = prefs.getUChar("mtcpMode", defaults.modbusTcpMode);
		current.modbusTcpWrites = prefs.getBool("mtcpWr", defaults.modbusTcpWrites);
		validate(current);
		LOGF("Settings: screen %us, time zone %s, CT relay %s", current.screenTimeoutSeconds, current.timeZone, current.ctRelay ? "on" : "off");
		LOGF("Device name %s, WiFi %s", current.deviceName, current.wifiSsid[0] ? current.wifiSsid : "(built-in network)");
		LOGF("Connections: Ethernet %s, cloud %s, Modbus TCP mode %u, writes %s", current.ethernet ? "on" : "off",
			 current.cloud ? "on" : "off", current.modbusTcpMode, current.modbusTcpWrites ? "allowed" : "off");
	}

	Settings& get()
	{
		return current;
	}

	bool validDeviceName(const char* name)
	{
		// A hostname: letters, digits and '-', not starting or ending with '-', 1-31 characters.
		const size_t n = strlen(name);
		if (n == 0 || n >= sizeof(Settings::deviceName) || name[0] == '-' || name[n - 1] == '-') return false;
		for (size_t i = 0; i < n; i++)
		{
			const char c = name[i];
			if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return false;
		}
		return true;
	}

	void save()
	{
		validate(current);
		// Preferences only writes to flash when a value actually changes.
		prefs.putUShort("scrTo", current.screenTimeoutSeconds);
		prefs.putString("tz", current.timeZone);
		prefs.putBool("ctRelay", current.ctRelay);
		prefs.putString("name", current.deviceName);
		prefs.putString("ssid", current.wifiSsid);
		prefs.putString("wpass", current.wifiPassword);
		prefs.putBool("eth", current.ethernet);
		prefs.putBool("cloud", current.cloud);
		prefs.putUChar("mtcpMode", current.modbusTcpMode);
		prefs.putBool("mtcpWr", current.modbusTcpWrites);
		LOGF("Settings saved");
	}
}
