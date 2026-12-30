#include "Bus.h"

#include <unordered_map>

#include "config.h"
#include "Log.h"

namespace
{
	constexpr uint8_t FN_READ_HOLDING = 0x03;
	constexpr uint8_t FN_READ_INPUT = 0x04;
	constexpr uint8_t FN_WRITE_MULTIPLE = 0x10;
	constexpr uint16_t MAX_READ = 125;		// Modbus limit for 0x03 (the V1.23 document gives no lower one)
	constexpr uint16_t MAX_WRITE = 123;		// Modbus limit for 0x10
	constexpr size_t MAX_CACHED = 1024;		// Registers; ~20KB at most

	struct Cached
	{
		uint16_t value;
		uint32_t at;
	};

	ModbusRtu rtu;

	ModbusResult transport(const uint8_t* request, size_t length, uint8_t* reply, size_t& replyLength)
	{
		return rtu.transact(request, length, reply, replyLength);
	}
	std::unordered_map<uint16_t, Cached> cache;
	bus::Stats counters;

	bool fresh(const Cached& c, uint32_t now)
	{
		return now - c.at < REGISTER_CACHE_SECONDS * 1000UL;
	}

	// Answer from the cache only if every register in the range is there and fresh.
	bool fromCache(uint16_t start, uint16_t count, uint16_t* values)
	{
		if (REGISTER_CACHE_SECONDS == 0)
		{
			return false;
		}
		const uint32_t now = millis();
		for (uint16_t i = 0; i < count; i++)
		{
			const auto it = cache.find(static_cast<uint16_t>(start + i));
			if (it == cache.end() || !fresh(it->second, now))
			{
				return false;
			}
			values[i] = it->second.value;
		}
		return true;
	}

	void store(uint16_t start, uint16_t count, const uint16_t* values)
	{
		if (REGISTER_CACHE_SECONDS == 0)
		{
			return;
		}
		const uint32_t now = millis();
		if (cache.size() + count > MAX_CACHED)
		{
			// Drop stale entries first; if still too big, start again.
			for (auto it = cache.begin(); it != cache.end();)
			{
				it = fresh(it->second, now) ? std::next(it) : cache.erase(it);
			}
			if (cache.size() + count > MAX_CACHED)
			{
				cache.clear();
			}
		}
		for (uint16_t i = 0; i < count; i++)
		{
			cache[static_cast<uint16_t>(start + i)] = { values[i], now };
		}
	}

	void forget(uint16_t start, uint16_t count)
	{
		for (uint16_t i = 0; i < count; i++)
		{
			cache.erase(static_cast<uint16_t>(start + i));
		}
	}

	bool searching = false;
	uint16_t healthRegister = HEALTH_CHECK_REGISTER;	// One every inverter of the chosen model has
	uint8_t consecutiveFailures = 0;
	uint32_t pausedUntil = 0;		// 0 = not paused
	bool testing = false;			// The single request after a pause

	ModbusResult send(const uint8_t* request, size_t length, uint8_t* reply, size_t& replyLength, uint8_t* exceptionCode)
	{
		if (!searching && pausedUntil)
		{
			if (static_cast<int32_t>(millis() - pausedUntil) < 0)
			{
				counters.skipped++;
				replyLength = 0;
				return ModbusResult::noResponse;
			}
			testing = true;			// Pause over: one plain attempt decides
		}
		counters.transactions++;
		ModbusResult r = transport(request, length, reply, replyLength);
		const uint8_t retries = (searching || testing) ? 0 : RS485_RETRIES;
		for (uint8_t attempt = 0; attempt < retries && r != ModbusResult::ok && r != ModbusResult::exception &&
								  r != ModbusResult::invalid; attempt++)
		{
			const ModbusResult first = r;
			r = transport(request, length, reply, replyLength);
			if (r == ModbusResult::ok || r == ModbusResult::exception)
			{
				counters.retriesThatWorked++;
				LOGF("RS485: %s, retry OK", modbusResultName(first));
			}
		}
		if (r == ModbusResult::exception && exceptionCode)
		{
			*exceptionCode = replyLength >= 2 ? reply[1] : 0;
		}
		if (r == ModbusResult::ok || r == ModbusResult::exception)
		{
			if (pausedUntil)
			{
				LOGF("RS485: inverter answering again");
			}
			consecutiveFailures = 0;
			pausedUntil = 0;
			testing = false;
		}
		else if (r != ModbusResult::invalid)
		{
			counters.failures++;
			bool pause = !searching && (testing || ++consecutiveFailures >= RS485_FAILURES_BEFORE_PAUSE);
			if (pause)		// Also after a failed test request: it may have asked for a register the inverter lacks
			{
				// Is the inverter really silent, or just not answering these particular registers?
				// (A B3 ignores reads of registers it doesn't have.)  Ask for one every model has.
				const uint8_t health[] = { 0x03, static_cast<uint8_t>(healthRegister >> 8), static_cast<uint8_t>(healthRegister & 0xFF), 0x00, 0x01 };
				uint8_t healthReply[ModbusRtu::MAX_PDU];	// A late reply to an earlier read can be this big
				size_t healthLength = 0;
				counters.transactions++;
				const ModbusResult h = transport(health, sizeof(health), healthReply, healthLength);
				if (h == ModbusResult::ok || h == ModbusResult::exception)
				{
					if (pausedUntil)
					{
						LOGF("RS485: inverter answering again");
					}
					consecutiveFailures = 0;
					pausedUntil = 0;
					testing = false;
					pause = false;
				}
			}
			if (pause)
			{
				if (!pausedUntil)
				{
					LOGF("RS485: inverter not answering - pausing requests for %lus at a time",
						 static_cast<unsigned long>(RS485_PAUSE_MS / 1000));
				}
				pausedUntil = (millis() + RS485_PAUSE_MS) | 1;
				testing = false;
			}
		}
		return r;
	}
}

namespace bus
{
	void begin(uint32_t baudRate) { rtu.begin(baudRate, INVERTER_SLAVE_ID); }
	void setHealthRegister(uint16_t reg) { healthRegister = reg; }
	uint16_t healthCheckRegister() { return healthRegister; }
	void setSearching(bool on) { searching = on; if (on) { pausedUntil = 0; consecutiveFailures = 0; testing = false; } }
	bool paused() { return pausedUntil != 0 && static_cast<int32_t>(millis() - pausedUntil) < 0; }
	void setBaudRate(uint32_t baudRate) { rtu.setBaudRate(baudRate); clearCache(); }
	uint32_t baudRate() { return rtu.baudRate(); }

	ModbusResult readWith(uint8_t function, uint16_t start, uint16_t count, uint16_t* values, uint8_t* exceptionCode)
	{
		const uint8_t request[] = { function, static_cast<uint8_t>(start >> 8), static_cast<uint8_t>(start & 0xFF),
									static_cast<uint8_t>(count >> 8), static_cast<uint8_t>(count & 0xFF) };
		uint8_t reply[ModbusRtu::MAX_PDU];
		size_t replyLength = 0;
		const ModbusResult r = send(request, sizeof(request), reply, replyLength, exceptionCode);
		if (r != ModbusResult::ok)
		{
			return r;
		}
		// fn, byteCount, data: anything else is a malformed reply.
		if (reply[0] != function || replyLength < 2 || reply[1] != count * 2 || replyLength != 2u + reply[1])
		{
			counters.failures++;
			return ModbusResult::badCrc;
		}
		for (uint16_t i = 0; i < count; i++)
		{
			values[i] = static_cast<uint16_t>((reply[2 + i * 2] << 8) | reply[3 + i * 2]);
		}
		return ModbusResult::ok;
	}

	ModbusResult read(uint16_t start, uint16_t count, uint16_t* values, bool allowCache, uint8_t* exceptionCode)
	{
		if (count == 0 || count > MAX_READ)
		{
			return ModbusResult::invalid;
		}
		if (allowCache && fromCache(start, count, values))
		{
			counters.cacheHits++;
			return ModbusResult::ok;
		}
		const ModbusResult r = readWith(FN_READ_HOLDING, start, count, values, exceptionCode);
		if (r == ModbusResult::ok)
		{
			store(start, count, values);
		}
		return r;
	}

	ModbusResult readInput(uint16_t start, uint16_t count, uint16_t* values, uint8_t* exceptionCode)
	{
		if (count == 0 || count > MAX_READ || static_cast<uint32_t>(start) + count > 0x10000UL)
		{
			return ModbusResult::invalid;
		}
		// The ME3000SP answers 04 properly only from a 16-register boundary and only for 16
		// registers, and slowly (config.h).  So read each block the request touches from its
		// boundary, and copy out the part asked for.  Any block failing fails the whole read.
		const uint32_t savedTimeout = rtu.replyTimeout();
		rtu.setReplyTimeout(RS485_INPUT_REPLY_TIMEOUT_MS);
		ModbusResult r = ModbusResult::ok;
		const uint32_t end = static_cast<uint32_t>(start) + count;
		uint32_t reg = start;
		while (reg < end)
		{
			const uint32_t base = reg - (reg % RS485_INPUT_BLOCK);
			const uint32_t blockEnd = min(base + RS485_INPUT_BLOCK, end);
			uint16_t block[RS485_INPUT_BLOCK];
			r = readWith(FN_READ_INPUT, static_cast<uint16_t>(base), static_cast<uint16_t>(blockEnd - base), block,
						 exceptionCode);
			if (r != ModbusResult::ok)
			{
				break;
			}
			for (; reg < blockEnd; reg++)
			{
				values[reg - start] = block[reg - base];
			}
		}
		rtu.setReplyTimeout(savedTimeout);
		return r;
	}

	ModbusResult command(const uint8_t* request, size_t length, uint8_t* reply, size_t& replyLength, bool changesState,
						 uint8_t* exceptionCode)
	{
		replyLength = 0;
		if (length == 0 || length > ModbusRtu::MAX_PDU)
		{
			return ModbusResult::invalid;
		}
		if (changesState)
		{
			clearCache();
		}
		return send(request, length, reply, replyLength, exceptionCode);
	}

	// Sent to the inverter as function 16 with one register, never function 06.  Inherited from
	// AlphaRTU2TCP (a SMILE-B3 doesn't answer function 06 at all).  TO CONFIRM for Sofar in the
	// register survey: which write functions an ME3000SP accepts.  The gateway still replies to a
	// client's function 06 as function 06.
	ModbusResult writeSingle(uint16_t reg, uint16_t value, uint8_t* exceptionCode)
	{
		return writeMultiple(reg, &value, 1, exceptionCode);
	}

	ModbusResult writeMultiple(uint16_t start, const uint16_t* values, uint16_t count, uint8_t* exceptionCode)
	{
		if (count == 0 || count > MAX_WRITE)
		{
			return ModbusResult::invalid;
		}
		uint8_t request[6 + MAX_WRITE * 2];
		size_t n = 0;
		request[n++] = FN_WRITE_MULTIPLE;
		request[n++] = static_cast<uint8_t>(start >> 8);
		request[n++] = static_cast<uint8_t>(start & 0xFF);
		request[n++] = static_cast<uint8_t>(count >> 8);
		request[n++] = static_cast<uint8_t>(count & 0xFF);
		request[n++] = static_cast<uint8_t>(count * 2);
		for (uint16_t i = 0; i < count; i++)
		{
			request[n++] = static_cast<uint8_t>(values[i] >> 8);
			request[n++] = static_cast<uint8_t>(values[i] & 0xFF);
		}
		uint8_t reply[ModbusRtu::MAX_PDU];
		size_t replyLength = 0;
		// The inverter may clamp or reject values, so re-read rather than caching what we wrote.
		forget(start, count);
		return send(request, n, reply, replyLength, exceptionCode);
	}

	ModbusResult readInt16(uint16_t reg, int32_t& out)
	{
		uint16_t v;
		const ModbusResult r = read(reg, 1, &v);
		if (r == ModbusResult::ok) out = static_cast<int16_t>(v);
		return r;
	}

	ModbusResult readUInt16(uint16_t reg, int32_t& out)
	{
		uint16_t v;
		const ModbusResult r = read(reg, 1, &v);
		if (r == ModbusResult::ok) out = v;
		return r;
	}

	ModbusResult readInt32(uint16_t reg, int32_t& out)
	{
		uint16_t v[2];
		const ModbusResult r = read(reg, 2, v);
		if (r == ModbusResult::ok) out = static_cast<int32_t>((static_cast<uint32_t>(v[0]) << 16) | v[1]);
		return r;
	}

	void clearCache() { cache.clear(); }
	const Stats& stats() { return counters; }
	size_t cachedRegisters() { return cache.size(); }
}
