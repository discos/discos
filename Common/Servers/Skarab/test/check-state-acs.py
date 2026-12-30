"""Read-only check on a configured, stable SKARAB backend. Pass expected feeds in order."""
import argparse
import math
import time


def read(backend, name):
    value, completion = getattr(backend, "_get_" + name)().get_sync()
    if completion.type or completion.code:
        raise RuntimeError("{} completion=({},{})".format(name, completion.type, completion.code))
    return value


def check(backend, expected, xxp=False):
    status = read(backend, "status")
    busy = read(backend, "busy")
    clock = read(backend, "time")
    inputs, frequencies, bandwidths, feeds, ifs = backend.getInputs()
    sections = read(backend, "sectionsNumber")
    mapping = list(read(backend, "inputSection"))
    section_feeds = list(read(backend, "feed"))
    print("status={} busy={} time={} sections={}".format(status, busy, clock, sections))
    print("feeds={} IF={} inputSection={}".format(feeds, ifs, mapping))
    if status & 0x31 or not clock:
        raise RuntimeError("Check clock, command socket and frontend status")
    if (status & 12) == 12 or (status & 12 and not status & 2):
        raise RuntimeError("Inconsistent transfer flags")
    if str(busy) != ("MNG_TRUE" if status & 2 else "MNG_FALSE"):
        raise RuntimeError("busy disagrees with status")
    if inputs != read(backend, "inputsNumber") or inputs not in (2, 4, 14):
        raise RuntimeError("Unexpected ADC input count")
    if any(len(values) != inputs for values in (frequencies, bandwidths, feeds, ifs, mapping)):
        raise RuntimeError("Incomplete input metadata")
    if list(ifs) != [0, 1] * (inputs // 2) or list(feeds[::2]) != list(feeds[1::2]):
        raise RuntimeError("Expected adjacent IF0 and IF1 per feed")
    if expected and list(feeds[::2]) != expected:
        raise RuntimeError("Unexpected feed order")
    pol = list(read(backend, "polarization"))
    if pol == [2] * (inputs // 2):
        expected_sections = inputs // 2
    elif pol == ([1, 0] if xxp else [0, 1]) * (inputs // 2):
        expected_sections = inputs
    else:
        raise RuntimeError("Unexpected polarization layout {}".format(pol))
    if sections != expected_sections or len(section_feeds) != expected_sections:
        raise RuntimeError("sectionsNumber={} expected {} for {} inputs and polarization {}".format(
            sections, expected_sections, inputs, pol))
    for i, section in enumerate(mapping):
        if section != i // (inputs // sections) or section_feeds[section] != feeds[i]:
            raise RuntimeError("Inconsistent input-to-section mapping")
    for name in ("getTpi", "getRms"):
        values = getattr(backend, name)()
        if len(values) != inputs or any(not math.isfinite(x) or x < 0 for x in values):
            raise RuntimeError("{} returned invalid samples".format(name))
        print("{}={}".format(name, values))
    if read(backend, "status") != status:
        raise RuntimeError("Status changed during check. Repeat at a stable transfer phase")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("feeds", type=int, nargs="*")
    parser.add_argument("--repeat", type=int, default=1)
    parser.add_argument("--xxp", action="store_true", help="expect IF0 RCP and IF1 LCP")
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("--repeat must be positive")
    from Acspy.Clients.SimpleClient import PySimpleClient
    client = PySimpleClient()
    name = "BACKENDS/Skarab"
    backend = client.getComponent(name)
    try:
        for index in range(args.repeat):
            if index:
                time.sleep(1)
            check(backend, args.feeds, args.xxp)
    finally:
        client.releaseComponent(name)


if __name__ == "__main__":
    main()
