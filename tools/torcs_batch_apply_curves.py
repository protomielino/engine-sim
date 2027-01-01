#!/usr/bin/env python3
"""Applica in batch le curve dyno engine-sim a TUTTE le auto TORCS elencate
in torcs_car_map.txt.

Per ogni riga <car> <engine.mr> <curve_key>:
  - legge docs/dyno-maps/curves/<curve_key>.csv;
  - trova l'XML della vettura nell'albero SORGENTE
    torcs/torcs/data/cars/models/<car>/<car>.xml e in quello RUNTIME
    share/games/torcs/cars/<car>/<car>.xml;
  - riscrive la sola sezione Engine/data points (vedi
    torcs_apply_torque_curve.py), con il massimo giri letto dall'XML
    (revs maxi, arrotondato a 1000);
  - stampa una riga di riepilogo per auto.

Le auto fuori dal dominio dei motori engine-sim disponibili possono essere
messe in SKIP. Uso:
  python3 torcs_batch_apply_curves.py [--dry-run] [--torcs-root PATH]
"""

import argparse
import glob
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import torcs_apply_torque_curve as A  # noqa: E402

DEFAULT_TORCS = "/home/plinio/Documents/projects/torcs-code"
MAP_FILE = os.path.join(ROOT, "torcs_car_map.txt")
CURVE_DIR = os.path.join(ROOT, "docs", "dyno-maps", "curves")

# Vetture la cui curva originale va preservata: regime fuori dal dominio dei
# motori engine-sim mappati (es. F1 fantasy a 18700 rpm col solo V12 stradale).
SKIP = {
    "car1-ow1": "open-wheel F1 fantasy 18700 rpm fuori dominio engine-sim",
}


def read_map():
    rows = []
    with open(MAP_FILE, encoding="utf-8") as f:
        for line in f:
            s = line.strip()
            if not s or s.startswith("#"):
                continue
            parts = s.split()
            if len(parts) < 3 or parts[0] == "default":
                continue
            rows.append((parts[0], parts[2]))
    return rows


def find_xml(torcs_root, car):
    candidates = [
        os.path.join(torcs_root, "torcs", "torcs", "data", "cars", "models", car, car + ".xml"),
        os.path.join(torcs_root, "share", "games", "torcs", "cars", car, car + ".xml"),
    ]
    found = [p for p in candidates if os.path.isfile(p)]
    if found:
        return found
    # fallback: ricerca ricorsiva col nome della cartella auto
    for base in (
        os.path.join(torcs_root, "torcs", "torcs", "data", "cars"),
        os.path.join(torcs_root, "share", "games", "torcs", "cars"),
    ):
        for p in glob.glob(os.path.join(base, "**", car, car + ".xml"), recursive=True):
            if p not in found:
                found.append(p)
    return found


def revs_max_from_text(text):
    m = re.search(r'name="revs maxi"[^>]*\bval="([\d.]+)"', text)
    if not m:
        return 10000
    val = float(m.group(1))
    return max(10000, int(math.ceil(val / 1000.0) * 1000))


def apply_one(xml_path, rpm, tq, dry_run):
    with open(xml_path, encoding="utf-8") as f:
        text = f.read()
    zero = A.original_zero_torque(text)
    ls, end = A.find_data_points_span(text)
    line = text[text.rfind("\n", 0, ls) + 1:text.find("<section", ls)]
    indent = line if line.strip() == "" else "\t\t"
    rpm_max = revs_max_from_text(text)
    interp = A.make_interpolator(rpm, tq, 50.0)
    points = []
    for r in range(0, rpm_max + 1, 1000):
        if r == 0 and zero is not None:
            v = zero
        elif r < rpm[0]:
            v = rpm[0] and tq[0]
        else:
            v = interp(float(r))
        points.append((r, max(0.0, v)))
    block = A.build_block(indent, points)
    new_text = text[:ls] + block + text[end:]
    if not dry_run:
        with open(xml_path, "w", encoding="utf-8") as f:
            f.write(new_text)
    return len(points), rpm_max


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--torcs-root", default=DEFAULT_TORCS)
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    rows = read_map()
    ok = skipped = missing_curve = missing_xml = 0
    for car, key in rows:
        if car in SKIP:
            print(f"SKIP {car:16s} ({SKIP[car]})")
            skipped += 1
            continue
        curve = os.path.join(CURVE_DIR, key + ".csv")
        if not os.path.isfile(curve):
            print(f"NO-CURVE {car:16s} key={key} (manca {os.path.relpath(curve, ROOT)})")
            missing_curve += 1
            continue
        xmls = find_xml(args.torcs_root, car)
        if not xmls:
            print(f"NO-XML  {car:16s}")
            missing_xml += 1
            continue
        rpm, tq = A.load_curve(curve)
        npts = 0
        rmax = 10000
        for xp in xmls:
            npts, rmax = apply_one(xp, rpm, tq, args.dry_run)
        where = "src+run" if len(xmls) >= 2 else os.path.relpath(xmls[0], args.torcs_root)
        print(f"{'DRY ' if args.dry_run else 'OK  '}{car:16s} key={key:8s} "
              f"{npts:2d} pts 0..{rmax}  [{where}]")
        ok += 1

    print(f"\nAuto aggiornate: {ok}, skip: {skipped}, "
          f"curve mancanti: {missing_curve}, xml mancanti: {missing_xml}")


if __name__ == "__main__":
    main()
