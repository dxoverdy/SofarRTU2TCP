Evening all, thought some of you might find this one useful, especially if you're still running an old ME3000SP like my dad.

For years he's had one of the old Sofar2mqtt boards on his, an ESP8266 hanging off the 485s port pushing stuff into MQTT, with Node-RED doing the Economy 7 charging. It worked, mostly, but it was fiddly, it needed moving twice a year for the clocks, and if Home Assistant went down the charging went with it. So I've rebuilt the whole thing from scratch on an ESP32 and called it SofarRTU2TCP.

The short version: it turns the inverter's RS485 port into proper Modbus TCP, so Home Assistant (or anything that speaks Modbus) can read every register straight off your network, no cloud, no MQTT. The bit I'm most chuffed with is that it does the battery control itself. Sofar's passive mode uses its own odd command that normal Modbus clients can't send, so the box exposes a handful of plain registers instead and does the translating, meaning charge, discharge, standby and auto are all just Modbus writes. And it's got time of use built in, 5 charge and 5 discharge periods, running on UTC by default so your Economy 7 never needs touching when the clocks change, and it keeps running even if HA is down or the WiFi drops. Charge to your target, then it holds the battery full till the cheap window ends rather than draining it into the house.  If you're in a country where the meter follows the time, choose your timezone.

It's got a little OLED and a 5-way joystick for a front panel (optional, you can do it all from the web page), WiFi setup on the screen, over-the-air updates, a live log, and it's been built to be robust, it caches readings so several things can poll it without hammering the inverter, and it copes with the ME3000SP's quirks (some of its settings registers are properly slow and fussy, which I found out the hard way). The bare minimum is an ESP32 and a £2 RS485 module on a USB charger.

It's tested on an ME3000SP and every register it answers is documented. I've also put in support for the HYD-ES and the newer HYD EP/KTL from what's out there, but I haven't got one to test on, so if you've got a hybrid and fancy giving it a go I'd love to hear how it gets on. There's a Home Assistant package and dashboard in there too, plus wiring diagrams for the 30 and 38 pin ESP32 boards.

It's free for anyone to use and build for themselves.  Credit to Colin McGerty's original Sofar2mqtt for opening the door on all this years ago.

https://github.com/dxoverdy/SofarRTU2TCP

Any questions fire away.
