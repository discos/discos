"""Hardware-free regression tests. Run with python3 -B test/test-phase4.py."""
from contextlib import redirect_stdout
import io
from pathlib import Path
import runpy
import socket
import tempfile
import unittest

root = Path(__file__).parent
mock = runpy.run_path(str(root / "phase3-mock.py"))
checks = runpy.run_path(str(root / "check-phase4.py"))


class Phase4(unittest.TestCase):
    def setUp(self):
        self.target = mock["Frontend"]("SRT")
        self.request("set-receiver,KKG")
        self.request("set-configuration,SKARAB_1")

    def request(self, cmd):
        reply = self.target.reply("?" + cmd).strip().split(",")
        self.assertEqual(reply[:2], ["!" + cmd.split(",")[0], "ok"])
        return reply[2:]

    def test_receivers(self):
        self.target = mock["Frontend"]("Medicina")
        for code, start in (("KKC", 742), ("CCC", 492), ("CCCL", 167), ("CCC", 492),
                            ("CHC", 492), ("CHCL", 167), ("CHC", 492), ("XXP", 492)):
            self.request("set-receiver," + code)
            self.request("set-configuration,SKARAB_34")
            self.assertEqual(self.target.start, start)
            if code in ("CCCL", "CHCL"):
                section = self.request("get-section")
                self.assertIn(",fail,", self.target.reply("?set-configuration,SKARAB_5"))
                self.assertEqual(self.request("get-section"), section)
            self.request("set-configuration,SKARAB_1")
            self.assertEqual(self.target.start, 0)
        self.assertIn(",fail,", self.target.reply("?set-receiver,KKG"))

    def test_nodding(self):
        default = ["0", "7"] + list(map(str, range(7)))
        self.assertEqual(self.request("get-enabled-feeds"), default)
        self.request("freeze-calibration")
        for pair, feeds in (("6,2", [6, 2]), ("2,6", [2, 6]), ("6,0", [6, 0]),
                            ("0,0", [0]), ("5,5", [5]), ("7,7", list(range(7)))):
            self.request("set-enable," + pair)
            self.assertEqual(self.request("get-enabled-feeds"), ["1", str(len(feeds))] + list(map(str, feeds)))
            powers = [1000 + 10*f + i for f in feeds for i in [0, 1]]
            self.assertEqual(list(map(int, self.request("get-tpi,0,0"))), powers)
            self.assertEqual(list(map(int, self.request("get-rms"))), [x-900 for x in powers])
            self.request("start")
            self.request("stop")
        self.request("end-schedule")
        self.assertEqual(self.request("get-enabled-feeds"), default)
        self.assertEqual(len(self.request("get-tpi,0,0")), 14)

    def test_readback(self):
        self.assertEqual(self.request("get-section"),
                         ["SKARAB_1", "KKG", "0", "1400", "2800", "2048", "0", "auto", "valid"])
        self.request("set-configuration,SKARAB_33")
        self.assertEqual(self.request("get-section"),
                         ["SKARAB_33", "KKG", "742", "16", "16", "32768", "3", "auto", "valid"])
        self.request("set-section,0,400.125375,16,0,2,16,32768")
        self.assertEqual(self.request("get-section"),
                         ["SKARAB_33", "KKG", "400.125375", "16", "16", "32768", "2", "manual", "valid"])
        self.request("set-receiver,CCB")
        for cmd in ("get-section", "get-enabled-feeds"):
            self.assertIn(",fail,configuration-required", self.target.reply("?" + cmd))
        self.target = mock["Frontend"]("Medicina")
        for cmd in ("get-section", "get-enabled-feeds"):
            self.assertIn(",fail,unconfigured", self.target.reply("?" + cmd))
        self.request("set-receiver,XXP")
        self.request("set-configuration,SKARAB_34")
        self.assertEqual(self.request("get-enabled-feeds"), ["0", "1", "0"])
        self.request("freeze-calibration")
        self.assertIn(",fail,", self.target.reply("?set-enable,7,7"))
        self.request("set-enable,0,0")
        self.assertEqual(self.request("get-enabled-feeds"), ["1", "1", "0"])

    def test_mark(self):
        self.request("freeze-calibration")
        self.request("set-enable,6,2")
        self.request("mock-tsys,ok")
        off, zero, on = [list(map(int, self.request("get-tpi,0,0"))) for _ in range(3)]
        self.assertEqual(off, zero)  # DISCOS validates this reply, then publishes zeros
        expected = checks["expected_tsys"]([6, 6, 2, 2], [0, 1, 0, 1], [31, 63, 108, 220], 1)
        self.assertEqual([x/(y-x)*m for x, y, m in zip(off, on, [31, 63, 108, 220])],
                         [x[0] for x in expected])
        for stage, name in enumerate(("off", "zero", "on")):
            self.request("mock-tsys," + name)
            for _ in range(stage):
                self.request("get-tpi,0,0")
            self.assertIn(",fail,", self.target.reply("?get-tpi,0,0"))
            self.assertFalse(self.target.tsys)
        self.request("mock-tsys,flat")
        for _ in range(3):
            self.assertEqual(list(map(int, self.request("get-tpi,0,0"))), off)

    def test_fits_metadata(self):
        sections = [dict(type="stokes", frequency=95., bandWidth=160.)]
        inputs = [dict(feed=0, ifChain=i, polarization=p, section=0, frequency=8100.,
                       localOscillator=8000., bandWidth=150.) for i, p in enumerate(("LCP", "RCP"))]
        layout = (sections, inputs, 95., 160., [0], True, False, (100, 250))
        checks["check_layout"](*layout)
        inputs[1]["bandWidth"] = 160.
        with self.assertRaises(ValueError):
            checks["check_layout"](*layout)
        times = [61000 + i * 39 / 86400000 for i in range(5)]
        checks["check_cadence"](times, 39)
        del times[2]
        with self.assertRaises(ValueError):
            checks["check_cadence"](times, 39)

    def test_ct_tcp(self):
        output = io.StringIO()
        with tempfile.TemporaryDirectory() as temp, redirect_stdout(output):
            log, data = Path(temp)/"mock.log", Path(temp)/"ct.dat"
            server = mock["serve"](self.target, 0)
            rows = []
            try:
                for axis in ("lat", "lon"):
                    with socket.create_connection(server.server_address, timeout=2) as sock, sock.makefile("rb") as f:
                        self.assertEqual(f.readline().decode(), self.target.greeting)
                        for i in range(4):
                            sock.sendall(b"?get-calibration-data,6\r\n")
                            power = float(f.readline().split(b",")[4])
                            rows.append(f"#fivpt#{axis} {i} 0 0 {power*0.75:.2f}")
            finally:
                server.shutdown()
                server.server_close()
            log.write_text(output.getvalue())
            data.write_text("\n".join(rows))
            checks["check_ct"](log, data, 6, 1, .75)
            for chain, ratio in [(0, .75), (1, 1)]:
                with self.assertRaises(ValueError):
                    checks["check_ct"](log, data, 6, chain, ratio)


if __name__ == "__main__":
    unittest.main()
