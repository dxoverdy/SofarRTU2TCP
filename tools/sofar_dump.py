#!/usr/bin/env python3
"""
sofar_dump.py - READ-ONLY survey of a Sofar ME3000SP through the box's Modbus TCP (port 502).

Sends only function 03 (read holding) and 04 (read input) requests - nothing that can change the
inverter.  One request at a time, with a pause between them, so it's gentle on the inverter's
RS485 (an ESPHome project saw an ME3000SP's RS485 hang after days of constant polling).

What it reads (docs/REGISTERS.md):
    03  0x0200-0x0255   the readings (running state ... PV1/PV2)
    03  0x1200-0x120F   the work-mode block (the surveyed ME3000SP has it; 0x1210-0x1215 are write-only)
    03  0x2000-0x200F   product code, serial, versions (if it answers these with 03)
    04  0x1000-0x10BC   settings: grid/safety, remote on/off, battery parameters
    04  0x2000-0x200F   product code, serial, versions (if 04 is how)

Usage:
    python3 tools/sofar_dump.py <box address> [out.csv]
    python3 tools/sofar_dump.py SofarRTU2TCP.local survey-2027-01-05.csv

Prints a table (register, raw, signed, scaled guess, Sofar's name) and saves every value to the
CSV.  Unanswered ranges are reported with the Modbus exception (or timeout), which is itself
useful: it says which blocks the inverter has.
"""
import csv
import socket
import struct
import sys
import time

PAUSE_S = 0.5        # Between requests
CHUNK = 32           # Registers per request for 03
CHUNK_04 = 16        # For 04: an ME3000SP answers 04 properly only from a 16-register boundary and
                     # only for 16 registers, and slowly (docs/ME3000SP-SURVEY.md).  The box (from
                     # 2026-12-30) splits 04 reads itself; reading in aligned 16s works with older ones too.
TIMEOUT_S = 12       # A 04 block can take ~1.6 s, twice, plus the box's health check
UNIT = 1

# (function, first, last, what)
RANGES = [
    (3, 0x0200, 0x0255, "readings"),
    (3, 0x1200, 0x120F, "work-mode block"),
    (3, 0x2000, 0x200F, "information (03)"),
    (4, 0x1000, 0x10BC, "settings"),
    (4, 0x2000, 0x200F, "information (04)"),
]

# Name, scale, signed - from Sofar's documents and real ME3000SPs (docs/REGISTERS.md)
KNOWN = {
    (3, 0x0200): ("Running state", 1, False), (3, 0x0201): ("Fault list 1", 1, False),
    (3, 0x0202): ("Fault list 2", 1, False), (3, 0x0203): ("Fault list 3", 1, False),
    (3, 0x0204): ("Fault list 4", 1, False), (3, 0x0205): ("Fault list 5", 1, False),
    (3, 0x0206): ("Grid voltage V", 0.1, False), (3, 0x0207): ("Grid current A", 0.01, True),
    (3, 0x020C): ("Grid frequency Hz", 0.01, False),
    (3, 0x020D): ("Battery power W (+chg)", 10, True), (3, 0x020E): ("Battery voltage V (0.01? docs 0.1)", 0.01, False),
    (3, 0x020F): ("Battery current A (+chg)", 0.01, True), (3, 0x0210): ("SOC %", 1, False),
    (3, 0x0211): ("Battery temp C", 1, True), (3, 0x0212): ("Grid power W (+export)", 10, True),
    (3, 0x0213): ("Load power W", 10, False), (3, 0x0214): ("Inverter power W (+out)", 10, True),
    (3, 0x0215): ("Solar power W", 10, False), (3, 0x0216): ("EPS voltage V", 0.1, False),
    (3, 0x0217): ("EPS power W", 10, False), (3, 0x0218): ("Solar today kWh", 0.01, False),
    (3, 0x0219): ("Export today kWh", 0.01, False), (3, 0x021A): ("Import today kWh", 0.01, False),
    (3, 0x021B): ("Load today kWh", 0.01, False), (3, 0x021C): ("Solar total kWh (hi)", 1, False),
    (3, 0x021D): ("Solar total kWh (lo)", 1, False), (3, 0x021E): ("Export total kWh (hi)", 1, False),
    (3, 0x021F): ("Export total kWh (lo)", 1, False), (3, 0x0220): ("Import total kWh (hi)", 1, False),
    (3, 0x0221): ("Import total kWh (lo)", 1, False), (3, 0x0222): ("Load total kWh (hi)", 1, False),
    (3, 0x0223): ("Load total kWh (lo)", 1, False), (3, 0x0224): ("Battery charged today kWh (V1.20+)", 0.01, False),
    (3, 0x0225): ("Battery discharged today kWh (V1.20+)", 0.01, False),
    (3, 0x0226): ("Battery charged total kWh (hi)", 1, False), (3, 0x0227): ("Battery charged total kWh (lo)", 1, False),
    (3, 0x0228): ("Battery discharged total kWh (hi)", 1, False), (3, 0x0229): ("Battery discharged total kWh (lo)", 1, False),
    (3, 0x022A): ("Countdown s", 1, False), (3, 0x022B): ("Inverter alarm bits", 1, False),
    (3, 0x022C): ("Battery cycles", 1, False), (3, 0x022D): ("Bus voltage V", 0.1, False),
    (3, 0x022E): ("LLC bus voltage V", 0.1, False), (3, 0x022F): ("Buck current A", 0.01, False),
    (3, 0x0230): ("Grid R voltage V", 0.1, False), (3, 0x0231): ("Grid R current A", 0.01, False),
    (3, 0x0236): ("Solar CT current A (old sketch)", 0.01, False), (3, 0x0237): ("Battery health %", 1, False),
    (3, 0x0238): ("Inverter temp C", 1, True), (3, 0x0239): ("Heat sink temp C", 1, True),
    (3, 0x023A): ("Country code", 1, False), (3, 0x023B): ("DC current component mA", 1, True),
    (3, 0x023C): ("DC voltage component V", 0.1, True), (3, 0x0242): ("Comms board message", 1, False),
    (3, 0x0243): ("Generation time today min", 1, False), (3, 0x0244): ("Generation time total h (hi)", 1, False),
    (3, 0x0245): ("Generation time total h (lo)", 1, False),
    (3, 0x1200): ("Work mode 0 auto 1 TOU 2 timed 3 passive", 1, False),
    (3, 0x1201): ("Timed charge start HHMM", 1, False), (3, 0x1202): ("Timed charge end HHMM", 1, False),
    (3, 0x1203): ("Timed discharge start HHMM", 1, False), (3, 0x1204): ("Timed discharge end HHMM", 1, False),
    (3, 0x1205): ("Timed charge W", 1, False), (3, 0x1206): ("Timed discharge W", 1, False),
    (3, 0x1207): ("TOU rule number", 1, False), (3, 0x1208): ("TOU charge start", 1, False),
    (3, 0x1209): ("TOU charge end", 1, False), (3, 0x120A): ("TOU stop SOC %", 1, False),
    (3, 0x120B): ("TOU charge W", 1, False), (3, 0x120C): ("TOU start date", 1, False),
    (3, 0x120D): ("TOU end date", 1, False), (3, 0x120E): ("TOU weekdays", 1, False),
    (3, 0x120F): ("TOU rule enabled", 1, False),
    (4, 0x1040): ("Remote on/off enable", 1, False), (4, 0x1041): ("Active output %", 0.1, False),
    (4, 0x1042): ("Remote switch 55 on / 66 off", 1, False),
    (4, 0x10B0): ("Battery type", 1, False), (4, 0x10B1): ("Battery capacity Ah", 1, False),
    (4, 0x10B3): ("Max charge voltage V", 0.1, False), (4, 0x10B4): ("Max charge current A", 0.01, False),
    (4, 0x10B5): ("Over-voltage protection V", 0.1, False), (4, 0x10B6): ("Min discharge voltage V", 0.1, False),
    (4, 0x10B7): ("Max discharge current A", 0.01, False), (4, 0x10B8): ("Under-voltage protection V", 0.1, False),
    (4, 0x10B9): ("Depth of discharge %", 1, False), (4, 0x10BA): ("Grid depth of discharge %", 1, False),
}


class Box:
    def __init__(self, host):
        self.sock = socket.create_connection((host, 502), timeout=TIMEOUT_S)
        self.tid = 0

    def read(self, function, start, count):
        """Returns a list of values, or a string saying why not."""
        assert function in (3, 4), "read-only: functions 03 and 04 only"
        self.tid = (self.tid + 1) & 0xFFFF
        pdu = struct.pack(">BHH", function, start, count)
        self.sock.sendall(struct.pack(">HHHB", self.tid, 0, len(pdu) + 1, UNIT) + pdu)
        try:
            head = self._recv(7)
            tid, _, length, _ = struct.unpack(">HHHB", head)
            body = self._recv(length - 1)
        except socket.timeout:
            return "timeout"
        if tid != self.tid:
            return "out-of-step reply"
        if body[0] & 0x80:
            return "exception %d" % body[1]
        n = body[1] // 2
        return list(struct.unpack(">%dH" % n, body[2:2 + 2 * n]))

    def _recv(self, n):
        data = b""
        while len(data) < n:
            chunk = self.sock.recv(n - len(data))
            if not chunk:
                raise socket.timeout()
            data += chunk
        return data


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    host = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else "sofar-dump-%s.csv" % time.strftime("%Y%m%d-%H%M%S")
    box = Box(host)
    rows = []
    for function, first, last, what in RANGES:
        print("\n%02d 0x%04X-0x%04X  %s" % (function, first, last, what))
        reg = first
        while reg <= last:
            size = CHUNK_04 if function == 4 else CHUNK
            count = min(size - (reg % size if function == 4 else 0), last - reg + 1)
            values = box.read(function, reg, count)
            time.sleep(PAUSE_S)
            if isinstance(values, str):
                print("  0x%04X+%d: %s" % (reg, count, values))
                rows.append([function, "0x%04X" % reg, "", "", "", values])
                reg += count
                continue
            for i, v in enumerate(values):
                r = reg + i
                name, scale, signed = KNOWN.get((function, r), ("", 1, False))
                sv = v - 0x10000 if v >= 0x8000 else v
                guess = (sv if signed else v) * scale
                text = "".join(chr(b) if 32 <= b < 127 else "." for b in (v >> 8, v & 0xFF))
                rows.append([function, "0x%04X" % r, v, sv, round(guess, 3), name])
                if v or name:
                    print("  0x%04X  %5d  %6d  %10s  %-2s  %s" % (r, v, sv, round(guess, 3) if name else "", text, name))
            reg += count
    with open(out, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["function", "register", "raw", "signed", "scaled", "name / result"])
        w.writerows(rows)
    print("\nSaved %d rows to %s" % (len(rows), out))


if __name__ == "__main__":
    main()
