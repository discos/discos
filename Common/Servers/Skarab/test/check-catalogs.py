"""Check SKARAB CDBs and optionally compare them to a discos_backend checkout."""
import argparse
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[4]
NS = "{urn:schemas-cosylab-com:SkarabSetup:1.0}"
NAMES = {"SKARAB_{}".format(i) for i in range(1, 35)}


def check_catalog(path, beams):
    xml = ET.parse(path / "DataBlock/Skarab/Skarab.xml").getroot()
    backend = ET.parse(path / "BACKENDS/Skarab/Skarab.xml").getroot()
    inputs = 2 * beams
    if backend.get("Configuration") not in NAMES or int(backend.get("BoardsNumber")) < inputs:
        raise ValueError("{} invalid default or board capacity".format(path))
    if xml.tag != NS + "SkarabSetup" or len(xml) != len(NAMES):
        raise ValueError("{} expected 34 configurations".format(path))
    modes = {}
    for row in xml.findall(NS + "Configuration"):
        name = row.findtext(NS + "configurationID")
        if name not in NAMES or name in modes:
            raise ValueError("{} invalid or duplicate mode {}".format(path, name))
        number = int(name.split("_")[1])
        stokes = number in (2, 4) or (number >= 11 and number % 2 == 1)
        fields = {
            "sections": [inputs],
            "beams": [beams],
            "section_boards": range(inputs),
            "polarizations": (["S", "S"] if stokes else ["L", "R"]) * beams,
            "feed": [i // 2 for i in range(inputs)],
            "IF": [0, 1] * beams,
        }
        for field, expected in fields.items():
            if row.findtext(NS + field, "").split() != list(map(str, expected)):
                raise ValueError("{} {} invalid {}".format(path, name, field))
        modes[name] = (float(row.findtext(NS + "bandWidth")), 3 if stokes else 0,
                       int(row.findtext(NS + "bins")))
    if set(modes) != NAMES:
        raise ValueError("{} incomplete catalog".format(path))
    return modes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frontend", type=Path, help="path to discos_backend (requires PyYAML)")
    args = parser.parse_args()
    if args.frontend:
        source = args.frontend.resolve() / "backend"
        sys.path.insert(0, str(source))
        from skarab_mode_catalog import load_station_config

    reference = None
    for station, code, beams in (("SRT", "srt", 7), ("Medicina", "med", 1)):
        if args.frontend:
            config = load_station_config(str(source / "config/stations" / (code + "_station.yml")))
            if len(config["skarab_ips"]) != beams:
                raise ValueError("{} unexpected FPGA count".format(station))
            reference = {name: (row[2], row[4], row[6])
                         for name, row in config["valid_configurations"].items()}
        for tree in ("CDB", "Configuration/CDB"):
            path = ROOT / station / tree / "alma"
            modes = check_catalog(path, beams)
            if reference is None:
                reference = modes
            for name in sorted(set(reference) | set(modes)):
                if modes.get(name) != reference.get(name):
                    raise ValueError("{} {} got {}, expected {}".format(
                        path, name, modes.get(name), reference.get(name)))
            print("{} OK, {} modes, {} inputs".format(path.relative_to(ROOT), len(modes), 2 * beams))


if __name__ == "__main__":
    main()
