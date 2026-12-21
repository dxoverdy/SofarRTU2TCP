/*
ModbusTcp.h - Modbus TCP on port 502, for Home Assistant, evcc, Node-RED and similar.

A gateway: each request is answered over RS485 (Modbus RTU) via the bus (Bus.cpp), so repeat reads
within 10s come from its cache.  Functions 03 and 04 (reads); 06 and 16 (writes, only to
0x1200-0x1215 and only with TCP writes on).  The box's own control registers (0xA000-, Control.h)
are answered here without the inverter.  Anything else gets exception 01 - Sofar's passive-mode
0x42 is never passed through.
*/
#pragma once

#include <stdint.h>

namespace modbustcp
{
	enum class State { off, gateway };

	void begin();
	void loop();
	State state();
	const char* stateName();
	uint8_t clientCount();
}
