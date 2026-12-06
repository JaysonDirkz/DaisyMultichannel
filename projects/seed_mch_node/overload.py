"""Kies wat de audio van de Daisy doet als de patch te zwaar is (een blok rekent langer dan het duurt). Los van DaisyVizz.

    python overload.py 0   gewoon overbelast: rafelig, en de editor/MIDI liggen stil zolang het duurt (standaard na het opstarten)
    python overload.py 1   het volgende blok overslaan, stilte: hakkelen; editor en MIDI blijven werken
    python overload.py 2   het volgende blok overslaan, het vorige herhalen: gestotter/gezoem; editor en MIDI blijven werken
    python overload.py 3   halve snelheid (octaaf lager, half tempo) tot het weer past; werkt tot ~200% belasting

Stuurt 0x00 "DXC-OVL<n>" 0x00 naar de USB-poort (zie BootCheck en AudioCallback in main.cpp). De editor moet dicht zijn.
Na een herstart staat de Daisy weer op 0.
"""
import sys

from bootloader import send

NAMES = ["gewoon overbelast", "stilte", "herhalen", "halve snelheid"]

if __name__ == "__main__":
    if len(sys.argv) != 2 or sys.argv[1] not in ("0", "1", "2", "3"):
        print(__doc__)
        sys.exit(1)
    n = int(sys.argv[1])
    sys.exit(0 if send(b"\x00DXC-OVL%d\x00" % n, f"overbelasting: {n} ({NAMES[n]})", "overload.py") else 1)
