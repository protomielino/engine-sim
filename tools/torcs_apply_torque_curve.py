#!/usr/bin/env python3
"""Sostituisce la sezione Engine/data points di una vettura TORCS con una
curva di coppia estratta da engine-sim (CSV di es-audio-dyno-map).

La modifica e' chirurgica: viene riscritta solo la sottosezione
<section name="data points">...</section> dentro <section name="Engine">,
preservando tutto il resto del file byte per byte (commenti e formattazione
inclusi). L'indentazione viene rilevata dal file di destinazione.

Uso:
  torcs_apply_torque_curve.py <curve.csv> <car.xml> [<car2.xml> ...]
      [--rpm-step 1000] [--rpm-max 10000] [--min-torque 50] [--dry-run]

Regole:
  - il CSV deve avere colonne rpm,torque_filtered_Nm (o torque_Nm);
  - vengono usati solo i punti con coppia > 0 (il limitatore engine-sim produce
    valori negativi oltre il cut);
  - oltre l'ultimo punto valido si estrapola con la pendenza degli ultimi
    4 punti, clampando a --min-torque Nm (mai valori negativi in TORCS);
  - il punto rpm=0 dell'XML originale (spesso 100 Nm di coppia di spunto)
    viene preservato.
"""

import argparse
import csv
import re
import sys


def load_curve(path):
    rpm, tq = [], []
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            t = row.get("torque_filtered_Nm") or row.get("torque_Nm")
            r = row.get("rpm")
            if t is None or r is None:
                continue
            r = float(r)
            t = float(t)
            if t > 0.0:
                rpm.append(r)
                tq.append(t)
    if len(rpm) < 2:
        raise SystemExit(f"curva {path}: meno di 2 punti positivi")
    return rpm, tq


def make_interpolator(xs, ys, min_torque):
    xs = list(xs)
    ys = list(ys)
    # pendenza locale sugli ultimi 4 punti per l'estrapolazione in alto
    k = min(4, len(xs))
    slope = (ys[-1] - ys[-k]) / (xs[-1] - xs[-k]) if xs[-1] != xs[-k] else 0.0

    def value(x):
        if x <= xs[0]:
            return ys[0]
        if x <= xs[-1]:
            for i in range(len(xs) - 1):
                if xs[i] <= x <= xs[i + 1]:
                    a = (x - xs[i]) / (xs[i + 1] - xs[i])
                    return ys[i] * (1 - a) + ys[i + 1] * a
        # oltre l'ultimo punto valido: estrapolazione lineare con clamp
        return max(min_torque, ys[-1] + slope * (x - xs[-1]))

    return value


def find_data_points_span(text):
    """Ritorna (line_start, section_end_after_>) della sezione data points
    dentro Engine, contando l'annidamento dei <section>."""
    m = re.search(r'<section\s+name="data points"\s*>', text)
    if not m:
        raise SystemExit("sezione data points non trovata")
    line_start = text.rfind("\n", 0, m.start()) + 1
    depth = 1
    pos = m.end()
    tag_re = re.compile(r"<section\b|</section>")
    while depth > 0:
        tm = tag_re.search(text, pos)
        if not tm:
            raise SystemExit("chiusura sezione data points non trovata")
        if tm.group(0).startswith("</"):
            depth -= 1
            close_end = tm.end()
            if depth == 0:
                return line_start, close_end
            pos = tm.end()
        else:
            depth += 1
            pos = tm.end()
    raise SystemExit("bilanciamento section fallito")


def original_zero_torque(text):
    """Cerca il Tq del punto rpm=0 nella sezione data points originale."""
    ls, end = find_data_points_span(text)
    block = text[ls:end]
    for pm in re.finditer(r'<section\s+name="\d+"\s*>(.*?)</section>', block, re.S):
        body = pm.group(1)
        rm = re.search(r'name="rpm"[^>]*\bval="([-\d.]+)"', body)
        tm = re.search(r'name="Tq"[^>]*\bval="([-\d.]+)"', body)
        if rm and tm and abs(float(rm.group(1))) < 1e-9:
            return float(tm.group(1))
    return None


def build_block(indent, points):
    out = [f'{indent}<section name="data points">']
    child = indent + "\t"
    attr = indent + "\t\t"
    for i, (rpm, tq) in enumerate(points, 1):
        out.append(f'{child}<section name="{i}">')
        out.append(f'{attr}<attnum name="rpm" unit="rpm" val="{rpm:g}"/>')
        out.append(
            f'{attr}<attnum name="Tq" unit="N.m" min="0.0" '
            f'max="{tq:.1f}" val="{tq:.1f}"/>'
        )
        out.append(f"{child}</section>")
    out.append(f"{indent}</section>")
    return "\n".join(out)


def process(path, curve_rpm, curve_tq, rpm_step, rpm_max, min_torque, dry_run):
    with open(path, encoding="utf-8") as f:
        text = f.read()

    zero_tq = original_zero_torque(text)
    interp = make_interpolator(curve_rpm, curve_tq, min_torque)

    target_rpms = list(range(0, rpm_max + 1, rpm_step))
    points = []
    for r in target_rpms:
        if r == 0 and zero_tq is not None:
            tq = zero_tq  # conserva la coppia di spunto originale
        elif r < curve_rpm[0]:
            tq = curve_tq[0]
        else:
            tq = interp(float(r))
        points.append((r, max(0.0, tq)))

    ls, end = find_data_points_span(text)
    # indentazione della riga di apertura
    line = text[ls:text.find("<section", ls)]
    indent = line if line.strip() == "" else "\t\t"

    new_block = build_block(indent, points)
    new_text = text[:ls] + new_block + text[end:]

    if dry_run:
        print(f"[dry-run] {path}: {len(points)} punti")
        for r, t in points:
            print(f"   {r:5d} rpm -> {t:7.1f} Nm")
        return

    with open(path, "w", encoding="utf-8") as f:
        f.write(new_text)
    print(f"aggiornato {path}: {len(points)} punti rpm 0..{rpm_max}")
    for r, t in points:
        print(f"   {r:5d} rpm -> {t:7.1f} Nm")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("curve")
    ap.add_argument("xmls", nargs="+")
    ap.add_argument("--rpm-step", type=int, default=1000)
    ap.add_argument("--rpm-max", type=int, default=10000)
    ap.add_argument("--min-torque", type=float, default=50.0)
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()

    rpm, tq = load_curve(args.curve)
    for x in args.xmls:
        process(x, rpm, tq, args.rpm_step, args.rpm_max,
                args.min_torque, args.dry_run)


if __name__ == "__main__":
    main()
