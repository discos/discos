"""Local command and DIMED simulators for phase 3. No ACS or hardware required."""
import argparse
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

    def reply(self, request):
        cmd, *args = request[1:].split(",")
        result = []
        if cmd == "version":
            return self.greeting
        if cmd == "get-configuration":
            result = [self.mode]
        elif cmd == "status":
            result = [time.time_ns() // 100, self.state, int(self.enabled)]
        elif cmd == "time":
            result = [time.time_ns() // 100]
        elif cmd == "set-receiver":
            self.state = "configuration-required"
        elif cmd == "set-configuration" and args[0] in self.modes and not self.enabled:
            self.mode = args[0]
            self.bw, self.bins = self.modes[self.mode]
            self.state = "calibration-required"
            self.count = 2000 if self.bw == 1400 else 24
        elif cmd == "set-section" and len(args) == 7 and not self.enabled:
            if (float(args[2]), int(args[6])) != self.modes[self.mode]:
                return "!set-section,fail,unexpected mode change\r\n"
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
            self.feeds = self.all_feeds if args == ["7", "7"] else list(dict.fromkeys(map(int, args)))
            self.enabled = True
        elif cmd == "end-schedule":
            self.enabled = False
            self.feeds = self.all_feeds
        elif cmd in ("get-rms", "get-tpi"):
            base = 100 if cmd == "get-rms" else 1000
            result = [base + feed * 10 + i for feed in self.feeds for i in (0, 1)]
        else:
            return "!" + cmd + ",fail,unsupported by phase 3 mock\r\n"
        return ",".join(["!" + cmd, "ok"] + list(map(str, result))) + "\r\n"


class Handler(socketserver.StreamRequestHandler):
    def handle(self):
        target = self.server.target
        if isinstance(target, Frontend):
            self.wfile.write(target.greeting.encode())
        for line in self.rfile:
            request = line.decode().strip()
            with self.server.lock:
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
