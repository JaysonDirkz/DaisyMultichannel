"""Maakt patches.h voor de benchmark: testpatches, gecompileerd met de echte compiler van de editor, als frames (bytes).

    python gen_patches.py            haalt de PONG van de Daisy op COM6 (editor dicht), bewaart hem in pong.json
    python gen_patches.py --cached   gebruikt pong.json
"""
import json, os, sys, time, queue

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "../../../DaisyVizz/editor"))
from compiler import Graph, Device, TMP_GET, TMP_PUT, ZS  # noqa: E402

N_ADD, N_PHASOR, N_LADDER = 100, 100, 24


def get_pong():
    path = os.path.join(HERE, "pong.json")
    if "--cached" in sys.argv:
        p = json.load(open(path))
        p["supported"] = set(p["supported"])
        p["dsp_size"] = {int(k): v for k, v in p.get("dsp_size", {}).items()}   # JSON maakt van de sleutels tekst
        return p
    from link import SerialLink
    link = SerialLink("COM6")
    link.ping()
    end = time.time() + 3
    while time.time() < end:
        try:
            ev = link.events.get(timeout=0.05)
        except queue.Empty:
            continue
        if ev[0] == "pong":
            link.close()
            p = ev[1]
            json.dump(dict(p, supported=sorted(p["supported"])), open(path, "w"))
            return p
    link.close()
    raise SystemExit("geen PONG")


def chain(kind, n, args):
    g = Graph()
    prev = g.add_node("adc", [0], (0, 0))
    for i in range(n):
        b = g.add_node(kind, list(args), (0, 40 * (i + 1)))
        g.connect(prev, b, 0)
        prev = b
    g.connect(prev, g.add_node("dac", [0], (0, 40 * (n + 1))), 0)
    return g


def echo(n, time):
    """Een lus door een delay: adc -> + -> delay(time) -> n x '*' -> terug naar +; de delay naar de dac (optie C: per blok)."""
    g = Graph()
    a = g.add_node("adc", [0], (0, 0))
    p = g.add_node("+", [], (0, 40))
    d = g.add_node("delay", [time], (0, 80))
    g.connect(a, p, 0)
    g.connect(p, d, 0)
    prev = d
    for i in range(n):
        m = g.add_node("*", [0.99], (100, 40 * (i + 1)))
        g.connect(prev, m, 0)
        prev = m
    g.connect(prev, p, 1)
    g.connect(d, g.add_node("dac", [0], (0, 120)), 0)
    return g


def fb(n, block):
    """Een lus zonder delay: adc -> + -> n x '*' -> terug naar +; + naar de dac. block: de terugweg is een draad met blokvertraging
    (optie B: per blok), anders een gewone vertraagde draad (een sample; een eiland)."""
    g = Graph()
    a = g.add_node("adc", [0], (0, 0))
    p = g.add_node("+", [], (0, 40))
    g.connect(a, p, 0)
    prev = p
    for i in range(n):
        m = g.add_node("*", [0.99], (100, 40 * (i + 1)))
        g.connect(prev, m, 0)
        prev = m
    g.connect(prev, p, 1)
    if block:
        g.toggle_block_delay((prev, p, 1))
    g.connect(p, g.add_node("dac", [0], (0, 120)), 0)
    return g


def ks(time):
    """Karplus-achtig: delay(time), dan (x + z(x)) * 0.497 terug naar de ingang."""
    g = Graph()
    a = g.add_node("adc", [0], (0, 0))
    p = g.add_node("+", [], (0, 40))
    d = g.add_node("delay", [time], (0, 80))
    z = g.add_node("z", [], (100, 80))
    s2 = g.add_node("+", [], (100, 120))
    m = g.add_node("*", [0.497], (100, 160))
    g.connect(a, p, 0); g.connect(p, d, 0)
    g.connect(d, z, 0); g.connect(d, s2, 0); g.connect(z, s2, 1); g.connect(s2, m, 0); g.connect(m, p, 1)
    g.connect(d, g.add_node("dac", [0], (0, 120)), 0)
    return g


def main():
    pong = get_pong()
    patches = [
        ("add100", chain("+", N_ADD, [0.001])),
        ("phasor100", chain("phasor", N_PHASOR, [])),
        ("ladder24", chain("dsy.ladder", N_LADDER, [])),
        ("echo20", echo(20, 4800)),
        ("ks", ks(109)),
        ("fb20blk", fb(20, True)),
        ("fb20", fb(20, False)),
    ]
    pj = os.path.join(HERE, "../patch.json")
    if os.path.exists(pj):
        patches.append(("patch_json", Graph.from_dict(json.load(open(pj, encoding="utf-8")))))
    out = ["// gegenereerd door gen_patches.py: frames voor graph.feed(), per patch", "#pragma once", "#include <stdint.h>", ""]
    table = []
    # elke patch twee keer: met blokken, en als een groot eiland (_isl: de compiler zonder tmp-ops, alles per sample)
    patches = [(n + sfx, g, isl) for n, g in patches for sfx, isl in (("", False), ("_isl", True))]
    for name, g, isl in patches:
        dev = Device(); dev.configure(pong)
        if isl:
            dev.supported -= {TMP_GET["id"], TMP_PUT["id"], ZS["id"]}
        c = dev.compile(g)
        data = b"".join(dev.frames(c))
        out.append(f"static const uint8_t k_{name}[] = {{")
        for i in range(0, len(data), 24):
            out.append("  " + ", ".join(str(x) for x in data[i:i + 24]) + ",")
        out.append("};")
        table.append(f'  {{"{name}", k_{name}, sizeof k_{name}, {len(c.offsets)}}},')
        print(f"{name}: {len(data)} bytes, {len(c.offsets)} instructies, programma {len(c.program)} bytes")
    out += ["", "struct BenchPatch { const char* name; const uint8_t* data; uint32_t len; uint32_t ninstr; };",
            "static const BenchPatch kPatches[] = {"] + table + ["};", ""]
    open(os.path.join(HERE, "patches.h"), "w").write("\n".join(out))


if __name__ == "__main__":
    main()
