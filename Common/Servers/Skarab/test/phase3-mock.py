"""Local SKARAB, Tsys and DIMED simulators. No ACS or hardware required."""
import argparse
import math
import re
import socketserver
import threading
import time
from pathlib import Path
from xml.etree import ElementTree


class DMed:
    def __init__(self):
        # Half-dB units. Deliberately different from the solar/default presets.
        self.counts = [6, 9, 13, 35]

    def reply(self, request):
        if request == "? 8":
            fields = [8, 8, 5, 10, 2300] + self.counts + [0, 1, 0]
            return "ack\n" + ",".join(map(str, fields)) + "\n"
        parts = request.split()
        if len(parts) == 4 and parts[:2] == ["A", "8"] and parts[2] in ("0", "2"):
            count = 2 * float(parts[3])
            if count.is_integer() and 0 <= count <= 63:
                self.counts[int(parts[2])] = int(count)
                return "ack\n"
        return "nak\n"


class Frontend:
    greeting = "!version,ok,1.6.3\r\n"

    def __init__(self, station):
        catalog = Path(__file__).resolve().parents[4] / station / "CDB/alma/DataBlock/Skarab/Skarab.xml"
        self.modes = {}
        for row in ElementTree.parse(catalog).getroot():
            fields = {e.tag.split('}')[-1]: e.text for e in row}
            self.modes[fields["configurationID"]] = (float(fields["bandWidth"]), int(fields["bins"]))
        self.all_feeds = list(range(7 if station == "SRT" else 1))
        self.feeds = self.all_feeds
        self.mode = self.state = "unconfigured"
        self.enabled = False
        self.receiver = None
        self.tsys = []
        self.recording = False
        self.bands = {}
        for line in (Path(__file__).parent.parent / "include/ReceiverBands.inc").read_text().splitlines():
            match = re.fullmatch(r'\s*\{(true|false), "([A-Z0-9]+)", (.*)\},', line)
            if match and (match[1] == "true") == (station == "Medicina"):
                lo, hi, fmin, fmax = map(float, match[3].split(","))
                self.bands[match[2]] = (max(lo, fmin), min(hi, fmax))

    def reply(self, request, elapsed=0.0):
        cmd, *args = request[1:].split(",")
        result = []
        if cmd == "version":
            return self.greeting
        if cmd == "get-configuration":
            result = [self.mode]
        elif cmd in ("get-section", "get-enabled-feeds"):
            if args:
                return "!" + cmd + ",fail,unexpected arguments\r\n"
            if self.mode == "unconfigured" or self.state == "configuration-required":
                reason = "unconfigured" if self.mode == "unconfigured" else self.state
                return "!" + cmd + ",fail," + reason + "\r\n"
            if cmd == "get-section":
                result = [self.mode, self.receiver, *(format(x, ".15g") for x in
                          (self.start, self.bw, self.rate)), self.bins, self.pol, self.origin, "valid"]
            else:
                result = [int(self.enabled), len(self.feeds)] + self.feeds
        elif cmd == "status":
            result = [time.time_ns() // 100, self.state, int(self.enabled)]
        elif cmd == "time":
            result = [time.time_ns() // 100]
        elif cmd == "mock-tsys" and args in (["ok"], ["off"], ["zero"], ["on"], ["flat"]):
            # One explicit Scheduler cycle. The mock cannot observe the real diode.
            self.tsys = [(stage, args[0]) for stage in ("off", "zero", "on")]
        elif cmd == "set-receiver":
            if len(args) != 1 or args[0] not in self.bands or self.enabled:
                return "!set-receiver,fail,invalid receiver or active session\r\n"
            if self.receiver != args[0]:
                self.receiver = args[0]
                if self.mode != "unconfigured" and self.bw != 1400:
                    self.state = "configuration-required"
        elif cmd == "set-configuration" and args[0] in self.modes and not self.enabled:
            if not self.receiver:
                return "!set-configuration,fail,select a receiver first\r\n"
            bw, bins = self.modes[args[0]]
            start = 0 if bw == 1400 else (sum(self.bands[self.receiver]) - bw) / 2
            if start < 0:
                return "!set-configuration,fail,negative IF start\r\n"
            self.mode = args[0]
            self.bw, self.bins, self.start = bw, bins, start
            profile = int(self.mode.split("_")[1])
            self.pol = 3 if profile in (2, 4) or (profile >= 11 and profile % 2) else 0
            self.origin = "auto"
            self.rate = 2800 if self.bw == 1400 else self.bw
            self.state = "calibration-required"
            self.count = 2000 if self.bw == 1400 else 24
        elif cmd == "set-section" and len(args) == 7 and not self.enabled:
            if (float(args[2]), int(args[6])) != self.modes[self.mode]:
                return "!set-section,fail,unexpected mode change\r\n"
            self.start = float(args[1])
            self.origin = "manual"
            self.pol = int(args[4])
            self.state = "calibration-required"
            self.count = 24
        elif cmd == "get-ddcoffset":
            result = [-0.000125]
        elif cmd == "set-integration":
            self.count = int(float(args[0]) / 1000 * self.bw * 1e6 / self.bins)
        elif cmd == "get-integration":
            result = [self.count, self.count * self.bins / (self.bw * 1e6)]
        elif cmd == "freeze-calibration":
            self.state = "ready"
        elif cmd == "set-enable" and self.state == "ready":
            if len(args) != 2 or (not (args == ["7", "7"] and len(self.all_feeds) == 7) and
                                  not all(x.isdigit() and int(x) in self.all_feeds for x in args)):
                return "!set-enable,fail,invalid feeds\r\n"
            self.feeds = self.all_feeds if args == ["7", "7"] else list(dict.fromkeys(map(int, args)))
            self.enabled = True
        elif cmd == "end-schedule":
            self.enabled = False
            self.feeds = self.all_feeds
        elif cmd == "get-calibration-data" and len(args) == 1 and int(args[0]) in self.feeds:
            peak = 80 * math.exp(-0.5 * ((elapsed - 15) / 3) ** 2)
            result = [time.time_ns() // 100] + [1000 + 100 * int(args[0]) + 10 * i + peak for i in (0, 1)]
        elif cmd in ("get-rms", "get-tpi"):
            stage, fault = ("off", "ok")
            if cmd == "get-tpi" and self.tsys:
                stage, fault = self.tsys.pop(0)
                if stage == fault:
                    self.tsys.clear()
                    return "!get-tpi,fail,injected " + stage + " failure\r\n"
            base = 100 if cmd == "get-rms" else 1000
            marked = stage == "on" and fault != "flat"
            result = [base + feed * 10 + i + (50 + feed * 2 + i if marked else 0)
                      for feed in self.feeds for i in (0, 1)]
        elif cmd == "start" and self.enabled and not self.recording:
            self.recording = True
        elif cmd == "stop":
            self.recording = False
        elif cmd == "set-filename" and len(args) == 1:
            self.filename = args[0]
        else:
            return "!" + cmd + ",fail,unsupported by phase 3 mock\r\n"
        return ",".join(["!" + cmd, "ok"] + list(map(str, result))) + "\r\n"


class Handler(socketserver.StreamRequestHandler):
    def handle(self):
        target = self.server.target
        if isinstance(target, Frontend):
            self.wfile.write(target.greeting.encode())
        start = time.monotonic()
        for line in self.rfile:
            request = line.decode().strip()
            with self.server.lock:
                if isinstance(target, Frontend):
                    response = target.reply(request, time.monotonic() - start)
                    print("TCP", self.client_address[1], request, "->", response.strip(), flush=True)
                else:
                    response = target.reply(request)
                    print(request, "->", response.strip(), flush=True)
            self.wfile.write(response.encode())
            if isinstance(target, DMed):
                return


def serve(target, port):
    server = socketserver.ThreadingTCPServer(("127.0.0.1", port), Handler)
    server.target = target
    server.lock = threading.Lock()
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print(type(target).__name__, server.server_address, flush=True)
    return server


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("station", choices=("Medicina", "SRT"))
    parser.add_argument("--port", type=int, default=18003)
    args = parser.parse_args()
    serve(Frontend(args.station), args.port)
    if args.station == "Medicina":
        serve(DMed(), 15003)
    try:
        threading.Event().wait()
    except KeyboardInterrupt:
        pass
