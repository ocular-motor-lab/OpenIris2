#!/usr/bin/env python3
"""Make populations/berkeley-eye-models.json from the Berkeley eye models' parameter table.

    python3 scripts/berkeley_populations.py PATH/BerkeleyWideFieldEyeModels.xlsx          # print the numbers
    python3 scripts/berkeley_populations.py PATH/BerkeleyWideFieldEyeModels.xlsx --write  # and write the file

The table is the supplement of Hastings, Tiruveedhula & Roorda, "Wide-field optical eye models for emmetropic and myopic eyes"
(J Vis 2024): the anatomical parameters of three representative eyes (ideal and typical emmetropic, -2.75 D myopic) and of 28
emmetropic and 20 myopic individual right eyes, each reverse-engineered from measured wavefront aberrations. The authors permit its
use for research and ask that publications using it cite the paper. The table is not in this repository.

What an entry takes from it (docs/eye-population.md, "The Berkeley populations"):
  - the means: the representative eye's (typical emmetropic; -2.75 D myopic): the cornea's radius (the mean of its two meridians), the
    lens's depth (cornea + aqueous), thickness and two radii, the lens's uniform index (below);
  - the spreads: the sample SD of the same numbers over the individual eyes, and of the axial length for the globe's radius;
  - the pupil's depth: the stop imaged through the cornea (paraxially), less the limbus's plane for the human's iris width;
  - the lens's two indices: the cortex's from the model's surface index (1.371, d line), the uniform one from the paraxial power the
    model's lens must have for the eye to focus on its retina (0 D; -2.75 D for the myopic eye);
and everything the table does not hold (the globe's size, the iris's width, the eyes' distance, the centers' vertical-to-horizontal ratio, alpha, the pupil's
range) from the `human` entry, in millimeters, so the same eye parts keep their size.
"""
import json
import math
import statistics
import sys
from pathlib import Path

N_CORNEA, N_AQUEOUS, N_VITREOUS = 1.376, 1.336, 1.336  # the models' media at the d line
N_LENS_SURFACE = 1.371  # the lens's surface index at the d line (the models' GRIN: Navarro)
ROOT = Path(__file__).resolve().parent.parent
DATABASE = ROOT / "populations" / "berkeley-eye-models.json"
HUMAN_DATABASE = ROOT / "populations" / "eye-models.json"


def read_table(path):
    import openpyxl

    sheet = openpyxl.load_workbook(path, data_only=True).worksheets[0]
    rows = {}
    title = None
    for r in sheet.iter_rows(min_row=11, values_only=True):
        if isinstance(r[0], str) and r[0] not in (".", "") and r[1] in (None, "."):
            title = r[0]
            continue
        if isinstance(r[0], str) and len(r[0]) <= 4 and r[0][0] in "em" and isinstance(r[1], (int, float)):
            rows[r[0]] = r  # an individual eye: e01..e28, m01..m20
        elif r[0] is None and isinstance(r[1], (int, float)) and title:
            rows[title] = r  # a representative eye
    return rows


def eye(row):
    """The numbers one row holds, in millimeters (columns of the table: docs/eye-population.md)."""
    return {
        "cornea_radius": 0.5 * (row[1] + row[3]),
        "posterior_radius": 0.5 * (row[5] + row[7]),
        "cornea_thickness": row[9],
        "aqueous": row[15],
        "lens_front": row[16],
        "lens_back": -row[18],
        "lens_thickness": row[20],
        "vitreous": row[25],
    }


def derived(e):
    e["lens_depth"] = e["cornea_thickness"] + e["aqueous"]
    e["axial_length"] = e["lens_depth"] + e["lens_thickness"] + e["vitreous"]
    return e


# ---- paraxial optics: a ray is (height, index x slope) ----

def refract(n1, n2, radius):
    return ((1, 0), (-(n2 - n1) / radius, 1))


def travel(distance, n):
    return ((1, distance / n), (0, 1))


def then(a, b):  # a first
    return tuple(tuple(sum(b[i][k] * a[k][j] for k in range(2)) for j in range(2)) for i in range(2))


def chain(*steps):
    m = ((1, 0), (0, 1))
    for s in steps:
        m = then(m, s)
    return m


def entrance_pupil_depth(e):
    """How far behind the apex the stop (at the lens's front) appears, seen through the cornea."""
    (a, b), (c, d) = chain(travel(e["aqueous"], N_AQUEOUS), refract(N_AQUEOUS, N_CORNEA, -e["posterior_radius"]),
                           travel(e["cornea_thickness"], N_CORNEA), refract(N_CORNEA, 1.0, -e["cornea_radius"]))
    return b / d  # the image of the axial point: where the ray leaving it appears to cross the axis


def focus_error(e, n_lens, vergence):
    """The height, at the retina's vertex, of a ray from an object of the given vergence (1/mm) that entered at height 1."""
    m = chain(refract(1.0, N_CORNEA, e["cornea_radius"]), travel(e["cornea_thickness"], N_CORNEA),
              refract(N_CORNEA, N_AQUEOUS, e["posterior_radius"]), travel(e["aqueous"], N_AQUEOUS),
              refract(N_AQUEOUS, n_lens, e["lens_front"]), travel(e["lens_thickness"], n_lens),
              refract(n_lens, N_VITREOUS, -e["lens_back"]), travel(e["vitreous"], N_VITREOUS))
    return m[0][0] + m[0][1] * vergence


def equivalent_lens_index(e, diopters=0.0):
    lo, hi = 1.30, 1.60
    v = -diopters * 1e-3  # a myopic eye focuses light from its far point: diverging, in 1/mm
    for _ in range(80):
        mid = 0.5 * (lo + hi)
        if (focus_error(e, mid, v) > 0) == (focus_error(e, lo, v) > 0):
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


def spread(values):
    return statistics.mean(values), statistics.stdev(values)


def at_extremes(values):
    low, high = min(values), max(values)
    tol = 0.003 * (high - low) + 1e-9
    return sum(abs(v - low) <= tol for v in values), sum(abs(v - high) <= tol for v in values)


def human_entry():
    return next(p for p in json.loads(HUMAN_DATABASE.read_text())["populations"] if p["name"] == "human")


def entry(name, description, typical, cohort, diopters, human):
    h = human
    r_h = h["radius"]["mean_mm"]
    mm_h = lambda part: part["mean"] * r_h  # human's parts, in mm
    w = mm_h(h["iris_radius"])  # the iris's half width, borrowed
    rc_h = mm_h(h["cornea_radius"])
    # The globe's radius follows the cornea's, as for the human: the apex stays as far from the eyeball's center B as the human's.
    c1_h = math.sqrt(r_h**2 - w**2) - math.sqrt(rc_h**2 - w**2)
    apex = c1_h + rc_h
    rc = typical["cornea_radius"]
    c1 = apex - rc
    radius = math.sqrt((c1 + math.sqrt(rc**2 - w**2)) ** 2 + w**2)
    sagitta = rc - math.sqrt(rc**2 - w**2)  # the limbus's plane, behind the apex

    def frac(mm):
        return mm / radius

    cohort_eyes = [derived(eye(row)) for row in cohort]
    stat = {k: spread([e[k] for e in cohort_eyes]) for k in cohort_eyes[0]}
    pupil_depth = [entrance_pupil_depth(e) - (e["cornea_radius"] - math.sqrt(e["cornea_radius"] ** 2 - w**2)) for e in cohort_eyes]
    offset_mean = entrance_pupil_depth(typical) - sagitta
    n_eq = equivalent_lens_index(typical, diopters)
    cornea_sd_mm = stat["cornea_radius"][1]
    out = {
        "name": name,
        "description": description,
        "radius": {"mean_mm": radius, "sd_rel": stat["axial_length"][1] / stat["axial_length"][0]},
        "vertical_to_horizontal_ratio": h["vertical_to_horizontal_ratio"],
        "pupil_min": {"mean": frac(mm_h(h["pupil_min"])), "sd": 0.0},
        "pupil_max": {"mean": frac(mm_h(h["pupil_max"])), "sd": 0.0},
        "cornea_offset": {"sd": frac(h["cornea_offset"]["sd"] * r_h)},
        "cornea_radius": {"mean": frac(rc), "sd": frac(cornea_sd_mm)},
        "iris_radius": {"mean": frac(w), "sd": frac(h["iris_radius"]["sd"] * r_h)},
        "pupil_offset": {"mean": frac(offset_mean), "sd": frac(statistics.stdev(pupil_depth))},
        "alpha_deg": h["alpha_deg"],
        "kappa_deg": h["kappa_deg"],  # the human's: no kappa measured here
        "orbit_deg": h["orbit_deg"],
        "eye_distance": {"mean": frac(mm_h(h["eye_distance"])), "sd": frac(h["eye_distance"]["sd"] * r_h)},
        "optics": {
            "lens_depth": {"mean": frac(typical["lens_depth"]), "sd": frac(stat["lens_depth"][1])},
            "lens_thickness": {"mean": frac(typical["lens_thickness"]), "sd": frac(stat["lens_thickness"][1])},
            "lens_front_radius": {"mean": frac(typical["lens_front"]), "sd": frac(stat["lens_front"][1])},
            "lens_back_radius": {"mean": frac(typical["lens_back"]), "sd": frac(stat["lens_back"][1])},
            "lens_index": {"mean": round(n_eq, 4)},
            "cortex_index": {"mean": N_LENS_SURFACE},
        },
    }
    out = json.loads(json.dumps(out), parse_float=lambda s: round(float(s), 6))
    report = {"R_mm": radius, "B_to_apex_mm": apex, "EP_depth_mm": entrance_pupil_depth(typical), "limbus_depth_mm": sagitta,
              "pupil_offset_mm": offset_mean, "lens_index_equivalent": n_eq, "cohort": len(cohort_eyes),
              "stat_mm": {k: (round(m, 3), round(s, 3), at_extremes([e[k] for e in cohort_eyes])) for k, (m, s) in stat.items()},
              "pupil_offset_sd_mm": statistics.stdev(pupil_depth)}
    return out, report


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    rows = read_table(sys.argv[1])
    human = human_entry()
    entries = []
    for name, description, rep, prefix, diopters in (
        ("berkeley-emmetropic", "The Berkeley typical emmetropic eye: its cornea, chamber and lens, with the spreads of its 28 individual eyes",
         "Typical emmetropic eye", "e", 0.0),
        ("berkeley-myopic", "The Berkeley -2.75 D myopic eye: its cornea, chamber and lens, with the spreads of its 20 individual eyes",
         "-2.75 D myopic eye", "m", -2.75),
    ):
        cohort = [rows[k] for k in sorted(rows) if len(k) == 3 and k[0] == prefix]
        e, report = entry(name, description + " (docs/eye-population.md)", derived(eye(rows[rep])), cohort, diopters, human)
        entries.append(e)
        print(name, json.dumps(report, indent=1, default=str))
    if "--write" in sys.argv:
        DATABASE.write_text(json.dumps({"openiris2_eye_models": 3, "populations": entries}, indent=2) + "\n")
        print("wrote", DATABASE)


if __name__ == "__main__":
    main()
