#include "ModbusTcp.h"

#include <WiFi.h>

#include "config.h"
#include "Bus.h"
#include "Control.h"
#include "Inverter.h"
#include "Log.h"
#include "Settings.h"

namespace
{
	// Modbus TCP frame: 7 byte MBAP header (transaction id, protocol id, length, unit id) + PDU.
	constexpr size_t MBAP_HEADER = 7;
	constexpr size_t MAX_PDU = 253;
	constexpr size_t MAX_ADU = MBAP_HEADER + MAX_PDU;
	constexpr uint32_t CLIENT_IDLE_TIMEOUT_MS = 120000;

	constexpr uint8_t FN_READ_HOLDING = 0x03;
	constexpr uint8_t FN_READ_INPUT = 0x04;
	constexpr uint8_t FN_WRITE_SINGLE = 0x06;
	constexpr uint8_t FN_WRITE_MULTIPLE = 0x10;

	constexpr uint8_t EX_ILLEGAL_FUNCTION = 0x01;
	constexpr uint8_t EX_ILLEGAL_DATA_ADDRESS = 0x02;
	constexpr uint8_t EX_ILLEGAL_DATA_VALUE = 0x03;
	constexpr uint8_t EX_GATEWAY_PATH_UNAVAILABLE = 0x0A;
	constexpr uint8_t EX_GATEWAY_TARGET_NO_RESPONSE = 0x0B;

	struct ClientSlot
	{
		NetworkClient socket;
		uint8_t buffer[MAX_ADU];
		size_t length = 0;
		uint32_t lastActivity = 0;
		bool inUse = false;
	};

	NetworkServer server(MODBUS_TCP_PORT);
	ClientSlot clients[MODBUS_TCP_MAX_CLIENTS];
	modbustcp::State current = modbustcp::State::off;
	bool serverRunning = false;

	uint16_t be16(const uint8_t* p) { return static_cast<uint16_t>((p[0] << 8) | p[1]); }

	void startServer()
	{
		if (!serverRunning)
		{
			server.begin();
			server.setNoDelay(true);
			serverRunning = true;
			LOGF("Modbus TCP: gateway listening on port %u", MODBUS_TCP_PORT);
		}
		current = modbustcp::State::gateway;
	}

	void sendPdu(ClientSlot& c, const uint8_t* header, const uint8_t* pdu, size_t pduLength)
	{
		uint8_t out[MAX_ADU];
		memcpy(out, header, 4);										// transaction + protocol id echoed
		const uint16_t length = static_cast<uint16_t>(pduLength + 1);	// unit id + PDU
		out[4] = static_cast<uint8_t>(length >> 8);
		out[5] = static_cast<uint8_t>(length & 0xFF);
		out[6] = header[6];											// unit id echoed
		memcpy(&out[MBAP_HEADER], pdu, pduLength);
		c.socket.write(out, MBAP_HEADER + pduLength);
	}

	void sendException(ClientSlot& c, const uint8_t* header, uint8_t function, uint8_t code)
	{
		const uint8_t pdu[] = { static_cast<uint8_t>(function | 0x80), code };
		sendPdu(c, header, pdu, sizeof(pdu));
	}

	// Turn a bus result into either the success PDU (already built) or the right exception.
	void reply(ClientSlot& c, const uint8_t* header, uint8_t function, ModbusResult r, uint8_t exceptionCode,
			   const uint8_t* pdu, size_t pduLength)
	{
		switch (r)
		{
		case ModbusResult::ok: sendPdu(c, header, pdu, pduLength); break;
		case ModbusResult::exception: sendException(c, header, function, exceptionCode); break;
		case ModbusResult::invalid: sendException(c, header, function, EX_ILLEGAL_DATA_VALUE); break;
		default: sendException(c, header, function, EX_GATEWAY_TARGET_NO_RESPONSE); break;
		}
	}

	// The box's own control registers (Control.h), answered here without the inverter.
	// Returns true if the request was for them (and has been answered).
	bool handleControl(ClientSlot& c, const uint8_t* header, const uint8_t* pdu, size_t pduLength)
	{
		const uint8_t function = pdu[0];
		if (pduLength < 5) return false;
		const uint16_t start = be16(&pdu[1]);
		uint16_t count = function == FN_WRITE_SINGLE ? 1 : be16(&pdu[3]);
		if (!control::isControlRegister(start)) return false;
		if (count < 1 || count > 125 || !control::isControlRegister(static_cast<uint16_t>(start + count - 1)))
		{
			sendException(c, header, function, EX_ILLEGAL_DATA_ADDRESS);
			return true;
		}
		if (function == FN_READ_HOLDING)
		{
			uint8_t out[2 + 250];
			size_t n = 0;
			out[n++] = FN_READ_HOLDING;
			out[n++] = static_cast<uint8_t>(count * 2);
			for (uint16_t i = 0; i < count; i++)
			{
				const uint16_t v = control::readRegister(static_cast<uint16_t>(start + i));
				out[n++] = static_cast<uint8_t>(v >> 8);
				out[n++] = static_cast<uint8_t>(v & 0xFF);
			}
			sendPdu(c, header, out, n);
			return true;
		}
		if (function != FN_WRITE_SINGLE && function != FN_WRITE_MULTIPLE)
		{
			sendException(c, header, function, EX_ILLEGAL_FUNCTION);
			return true;
		}
		if (!MODBUS_TCP_ALLOW_CONTROL)
		{
			sendException(c, header, function, EX_ILLEGAL_FUNCTION);
			return true;
		}
		uint16_t values[123];
		if (function == FN_WRITE_SINGLE)
		{
			if (pduLength != 5) { sendException(c, header, function, EX_ILLEGAL_DATA_VALUE); return true; }
			values[0] = be16(&pdu[3]);
		}
		else
		{
			const uint8_t byteCount = pduLength >= 6 ? pdu[5] : 0;
			if (count > 123 || byteCount != count * 2 || pduLength != 6u + byteCount)
			{
				sendException(c, header, function, EX_ILLEGAL_DATA_VALUE);
				return true;
			}
			for (uint16_t i = 0; i < count; i++) values[i] = be16(&pdu[6 + i * 2]);
		}
		// Check every value first, so a bad one changes nothing.
		for (uint16_t i = 0; i < count; i++)
		{
			const uint8_t ex = control::writeRegister(static_cast<uint16_t>(start + i), values[i], false);
			if (ex)
			{
				sendException(c, header, function, ex);
				return true;
			}
		}
		for (uint16_t i = 0; i < count; i++)
		{
			control::writeRegister(static_cast<uint16_t>(start + i), values[i], true);
		}
		LOGF("Modbus TCP: control registers 0x%04X+%u written", start, count);
		sendPdu(c, header, pdu, 5);		// 06 echoes the request; 16 answers fn, start, quantity
		return true;
	}

	void handleRequest(ClientSlot& c, const uint8_t* adu, size_t pduLength)
	{
		const uint8_t* header = adu;
		const uint8_t* pdu = adu + MBAP_HEADER;
		const uint8_t function = pdu[0];
		uint8_t exceptionCode = 0;

		if (handleControl(c, header, pdu, pduLength))
		{
			return;
		}
		const bool write = function == FN_WRITE_SINGLE || function == FN_WRITE_MULTIPLE;
		if ((function != FN_READ_HOLDING && function != FN_READ_INPUT && !write) || (write && !settings::get().modbusTcpWrites))
		{
			sendException(c, header, function, EX_ILLEGAL_FUNCTION);
			return;
		}
		if (write && pduLength >= 5)
		{
			// Only Sofar's work-mode block is ever passed on (config.h): never grid, safety,
			// battery, remote on/off, calibration or factory settings.
			const uint16_t start = be16(&pdu[1]);
			const uint16_t count = function == FN_WRITE_SINGLE ? 1 : be16(&pdu[3]);
			const uint32_t last = static_cast<uint32_t>(start) + (count ? count - 1 : 0);
			if (start < MODBUS_TCP_WRITABLE_FIRST || last > MODBUS_TCP_WRITABLE_LAST)
			{
				LOGF("Modbus TCP: refused a write to 0x%04X+%u (outside 0x%04X-0x%04X)", start, count,
					 MODBUS_TCP_WRITABLE_FIRST, MODBUS_TCP_WRITABLE_LAST);
				sendException(c, header, function, EX_ILLEGAL_DATA_ADDRESS);
				return;
			}
			LOGF("Modbus TCP: passing on a write to 0x%04X+%u", start, count);
		}
		if (!inverter::online())
		{
			sendException(c, header, function, EX_GATEWAY_PATH_UNAVAILABLE);
			return;
		}

		switch (function)
		{
		case FN_READ_HOLDING:
		case FN_READ_INPUT:
		{
			if (pduLength != 5) { sendException(c, header, function, EX_ILLEGAL_DATA_VALUE); return; }
			const uint16_t start = be16(&pdu[1]);
			const uint16_t count = be16(&pdu[3]);
			uint16_t values[125];
			const bool countOk = count >= 1 && count <= 125;
			const ModbusResult r = !countOk ? ModbusResult::invalid
								 : function == FN_READ_INPUT ? bus::readInput(start, count, values, &exceptionCode)
															 : bus::read(start, count, values, true, &exceptionCode);
			uint8_t out[2 + 250];
			size_t n = 0;
			if (r == ModbusResult::ok)
			{
				out[n++] = function;
				out[n++] = static_cast<uint8_t>(count * 2);
				for (uint16_t i = 0; i < count; i++)
				{
					out[n++] = static_cast<uint8_t>(values[i] >> 8);
					out[n++] = static_cast<uint8_t>(values[i] & 0xFF);
				}
			}
			reply(c, header, function, r, exceptionCode, out, n);
			break;
		}
		case FN_WRITE_SINGLE:
		{
			if (pduLength != 5) { sendException(c, header, function, EX_ILLEGAL_DATA_VALUE); return; }
			const ModbusResult r = bus::writeSingle(be16(&pdu[1]), be16(&pdu[3]), &exceptionCode);
			reply(c, header, function, r, exceptionCode, pdu, 5);		// Success echoes the request
			break;
		}
		case FN_WRITE_MULTIPLE:
		{
			const uint16_t start = be16(&pdu[1]);
			const uint16_t count = pduLength >= 6 ? be16(&pdu[3]) : 0;
			const uint8_t byteCount = pduLength >= 6 ? pdu[5] : 0;
			if (count < 1 || count > 123 || byteCount != count * 2 || pduLength != 6u + byteCount)
			{
				sendException(c, header, function, EX_ILLEGAL_DATA_VALUE);
				return;
			}
			uint16_t values[123];
			for (uint16_t i = 0; i < count; i++)
			{
				values[i] = be16(&pdu[6 + i * 2]);
			}
			const ModbusResult r = bus::writeMultiple(start, values, count, &exceptionCode);
			reply(c, header, function, r, exceptionCode, pdu, 5);		// fn, start, quantity
			break;
		}
		}
		inverter::flashLed();
	}

	void serviceClient(ClientSlot& c, uint32_t now)
	{
		if (!c.socket.connected() || now - c.lastActivity >= CLIENT_IDLE_TIMEOUT_MS)
		{
			c.socket.stop();
			c.inUse = false;
			return;
		}
		while (c.socket.available() && c.length < sizeof(c.buffer))
		{
			const int got = c.socket.read(c.buffer + c.length, sizeof(c.buffer) - c.length);
			if (got <= 0) break;
			c.length += got;
			c.lastActivity = now;
		}
		if (c.length < MBAP_HEADER)
		{
			return;
		}
		const uint16_t protocol = be16(&c.buffer[2]);
		const uint16_t length = be16(&c.buffer[4]);		// unit id + PDU
		if (protocol != 0 || length < 2 || length > MAX_PDU + 1)
		{
			LOGF("Modbus TCP: malformed header, closing connection");
			c.socket.stop();
			c.inUse = false;
			return;
		}
		const size_t frameLength = 6 + length;
		if (c.length < frameLength)
		{
			return;
		}
		// One request per client per pass of the main loop keeps the panel and OTA responsive.
		handleRequest(c, c.buffer, length - 1);
		memmove(c.buffer, c.buffer + frameLength, c.length - frameLength);
		c.length -= frameLength;
	}

	void acceptClients(uint32_t now)
	{
		NetworkClient incoming = server.accept();
		if (!incoming)
		{
			return;
		}
		for (ClientSlot& c : clients)
		{
			if (!c.inUse)
			{
				c.socket = incoming;
				c.socket.setNoDelay(true);
				c.length = 0;
				c.lastActivity = now;
				c.inUse = true;
				LOGF("Modbus TCP: client %s connected", incoming.remoteIP().toString().c_str());
				return;
			}
		}
		LOGF("Modbus TCP: refusing client, %u already connected", MODBUS_TCP_MAX_CLIENTS);
		incoming.stop();
	}

}

namespace modbustcp
{
	void begin()
	{
		if (ENABLE_MODBUS_TCP)
		{
			startServer();	// Listening before WiFi is up is fine
		}
	}

	void loop()
	{
		const uint32_t now = millis();
		if (!serverRunning || WiFi.status() != WL_CONNECTED)
		{
			return;
		}
		acceptClients(now);
		for (ClientSlot& c : clients)
		{
			if (c.inUse)
			{
				serviceClient(c, now);
			}
		}
	}

	State state() { return current; }

	const char* stateName()
	{
		switch (current)
		{
		case State::gateway: return "gateway";
		default: return "off";
		}
	}

	uint8_t clientCount()
	{
		uint8_t n = 0;
		for (const ClientSlot& c : clients)
		{
			n += c.inUse ? 1 : 0;
		}
		return n;
	}
}
