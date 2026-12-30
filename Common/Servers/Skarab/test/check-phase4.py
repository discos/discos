"""Read-only checks on simulated SKARAB results. See phase4.md."""
import argparse
import math
from pathlib import Path
import re


def expected_tsys(feeds, chains, marks, scale):
    if not (len(feeds) == len(chains) == len(marks) and feeds):
        raise ValueError("Incomplete receiver calibration")
    values = []
    for feed, chain, mark in zip(feeds, chains, marks):
        off = 1000 + 10 * feed + chain
        delta = 50 + 2 * feed + chain
        if not math.isfinite(mark) or not math.isfinite(scale) or mark <= 0 or scale <= 0:
            raise ValueError("Invalid receiver calibration")
        ratio = mark * scale / delta
        values.append((off * ratio, ratio))
    return values


def check_tsys():
    from Acspy.Clients.SimpleClient import PySimpleClient
    from contextlib import ExitStack
    client = PySimpleClient()
    with ExitStack() as stack:
        def acquire(name):
            obj = client.getComponent(name)
            stack.callback(client.releaseComponent, name)
            return obj
        backend = acquire("BACKENDS/Skarab")
        boss = acquire("RECEIVERS/Boss")
        count, freq, bw, feeds, chains = backend.getInputs()
        marks, sky, widths, on, scale = boss.getCalibrationMark(freq, bw, feeds, chains)
        measured, completion = backend._get_systemTemperature().get_sync()
        if (completion.type or completion.code or on or len(measured) != count or len(feeds) != count
                or len(widths) != count or not all(math.isfinite(x) and x > 0 for x in widths)):
            raise ValueError("Check Tsys completion, RF bandwidth, vectors and calibration diode")
        for i, (tsys, ratio) in enumerate(expected_tsys(feeds, chains, marks, scale)):
            print("feed", feeds[i], "IF", chains[i], "K/count", ratio,
                  "expected K", tsys, "ACS K", measured[i], "RF MHz", sky[i], widths[i])
            if not math.isclose(tsys, measured[i], rel_tol=1e-6):
                raise ValueError("Unexpected Tsys on input {}".format(i))


def check_ct(log, data, feed, chain, ratio):
    if not math.isfinite(ratio) or ratio <= 0:
        raise ValueError("Invalid K/count")
    sessions = {}
    for line in log.read_text().splitlines():
        if "?get-calibration-data," not in line:
            continue
        match = re.fullmatch(r"TCP (\d+) \?get-calibration-data,(\d+) -> "
                             r"!get-calibration-data,ok,(\d+),([^,]+),([^,]+)", line)
        if not match or int(match[2]) != feed:
            raise ValueError("Unexpected mock sample " + line)
        sessions.setdefault(match[1], []).append((int(match[3]), float(match[4 + chain])))
    axes = {"lat": [], "lon": []}
    for line in data.read_text().splitlines():
        match = re.search(r"#fivpt#(lat|lon)\s+(\d+)\s+\S+\s+\S+\s+(\S+)\s*$", line)
        if match:
            axes[match[1]].append((int(match[2]), float(match[3])))
    if len(sessions) != 2:
        raise ValueError("Use the mock log segment of exactly one cross scan")
    for (axis, rows), samples in zip(axes.items(), sessions.values()):
        if len(samples) != len(rows) or len(rows) < 3:
            raise ValueError("Sample count mismatch on " + axis)
        errors = []
        for i, ((stamp, power), (index, kelvin)) in enumerate(zip(samples, rows)):
            if i and (stamp <= samples[i-1][0] or index != rows[i-1][0] + 1):
                raise ValueError("Sample order mismatch on " + axis)
            error = abs(power * ratio - kelvin)
            if not math.isfinite(error) or error > 0.00501:
                raise ValueError(f"{axis} row {i} error {error} K")
            errors.append(error)
        print(axis, len(rows), "samples, maximum error", max(errors), "K")


def check_cadence(times, period):
    if len(times) < 2 or not math.isfinite(period) or period <= 0:
        raise ValueError("Missing or invalid integration")
    for left, right in zip(times, times[1:]):
        if not math.isclose((right-left) * 86400000, period, abs_tol=0.1):
            raise ValueError("Unexpected NO_DATA timestamp interval")


def check_layout(sections, inputs, start, width, feeds, stokes, xxp, if_range):
    low, high = max(start, if_range[0]), min(start + width, if_range[1])
    if not high > low:
        raise ValueError("No useful receiver bandwidth")
    if len(sections) != len(feeds) * (1 if stokes else 2) or len(inputs) != 2 * len(feeds):
        raise ValueError("Unexpected layout")
    for row in sections:
        if (row["type"].strip().lower() != ("stokes" if stokes else "spectra")
                or row["frequency"] != start or row["bandWidth"] != width):
            raise ValueError("Unexpected digital section")
    for i, row in enumerate(inputs):
        if (row["feed"] != feeds[i//2] or row["ifChain"] != i % 2
                or row["section"] != (i//2 if stokes else i)
                or row["polarization"].strip() != ("RCP" if bool(i % 2) != xxp else "LCP")):
            raise ValueError("RF input mapping mismatch")
        first = row["frequency"] - row["localOscillator"]
        if (not math.isclose(first, low, abs_tol=1e-6) or
                not math.isclose(row["bandWidth"], high - low, abs_tol=1e-6)):
            raise ValueError("RF input does not match the useful receiver bandwidth")


def check_fits(path, start, width, feeds, stokes, xxp, if_range, integration):
    from astropy.io import fits
    with fits.open(path) as hdus:
        sections = hdus["SECTION TABLE"].data
        inputs = hdus["RF INPUTS"].data
        data = hdus["DATA TABLE"].data
        if any(re.fullmatch(r"ch\d+", x.lower()) for x in data.names):
            raise ValueError("Expected NO_DATA with metadata rows")
        period = hdus["SECTION TABLE"].header["Integration"]
        if integration is not None and period != integration:
            raise ValueError("Unexpected integration in section header")
        if len(data) != len(hdus["ANTENNA TEMP TABLE"].data):
            raise ValueError("Inconsistent row counts")
        check_cadence(data["time"], period)
        check_layout(sections, inputs, start, width, feeds, stokes, xxp, if_range)
        print(len(sections), "sections,", len(inputs), "RF inputs,", len(data), "rows,", period, "ms")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    sub.add_parser("tsys")
    ct = sub.add_parser("ct")
    ct.add_argument("log", type=Path)
    ct.add_argument("data", type=Path)
    ct.add_argument("feed", type=int)
    ct.add_argument("chain", type=int, choices=[0, 1])
    ct.add_argument("ratio", type=float)
    fits = sub.add_parser("fits")
    fits.add_argument("path", type=Path)
    fits.add_argument("start", type=float)
    fits.add_argument("width", type=float)
    fits.add_argument("feeds", type=int, nargs="+")
    fits.add_argument("--if-range", nargs=2, type=float, required=True, metavar=("LOW", "HIGH"))
    fits.add_argument("--integration", type=int, help="expected ACS integration in ms")
    fits.add_argument("--stokes", action="store_true")
    fits.add_argument("--xxp", action="store_true")
    options = vars(parser.parse_args())
    {"tsys": check_tsys, "ct": check_ct, "fits": check_fits}[options.pop("action")](**options)
    print("OK")
