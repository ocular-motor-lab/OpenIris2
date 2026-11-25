#!/usr/bin/env python3
"""Writes the other-eyes plugin's profiles (profiles/realistic_<species>.json) from populations/species.json and the core's realistic profile.

    python3 plugins/other_eyes/make_profiles.py

One profile per species: the core's "Realistic synthetic eyes, one camera per eye" with the species' population selected, its kappa and the geometric
middle of its pupil's range, and the goggles' rig at the eye's scale (the camera 70 s mm away, its LED and the camera's pixels the same, so the image is the
human's image of a smaller or larger eye and every threshold in pixels of the core's profile holds), each camera facing its eye's pupil (kappa to the side).
Nothing here is typed by hand per species: it is the file's numbers (SPECIES-SPEC 4). Run it again when species.json changes.
"""
import json
import math
import pathlib

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
LE_GRAND_R = 12.3347  # the renderer's Le Grand globe radius (populations/eye-models.json): the scale s = R / this

TITLES = {
    "rhesus-macaque": "rhesus macaque", "common-marmoset": "common marmoset", "domestic-cat": "domestic cat",
    "ferret": "ferret", "mouse": "mouse", "rat": "rat",
}


def main():
    species = json.load(open(ROOT / "populations" / "species.json"))["populations"]
    base = json.load(open(ROOT / "src" / "core" / "profiles" / "realistic_one_camera_per_eye.json"))
    looks = json.load(open(HERE / "looks.json"))["species"]
    (HERE / "profiles").mkdir(exist_ok=True)
    for e in species:
        name = e["name"]
        R = e["radius"]["mean_mm"]
        s = R / LE_GRAND_R
        kappa = e["kappa_deg"]["h"]
        orbit_h = e["orbit_deg"]["h"]
        pmin, pmax = e["pupil_min"]["mean"] * R, e["pupil_max"]["mean"] * R
        pupil = math.sqrt(pmin * pmax)
        stands = e.get("stand_ins", [])
        settings = dict(base["settings"])
        look = looks[name]
        for key in ("sclera_albedo", "iris_albedo", "iris_contrast", "upper_lashes", "lower_lashes", "lash_length", "fur"):
            settings["source.rendered." + key] = look[key]
        for key in ("upper_lid", "lower_lid"):  # the lids' margins' heights, where a picture shows them (otherwise the human's defaults)
            if key in look:
                settings["source.rendered." + key] = look[key]
        settings.update({
            "source.rendered.population": name,
            "source.rendered.kappa": kappa,
            "source.rendered.pupil_diameter": round(pupil, 3),
            "source.rendered.setup": "custom",
            "source.rendered.led_radius": round(1.5 * s, 4),
        })
        # camera 0 sees the left eye, camera 1 the right; each faces its pupil: the temporal side's azimuth is the pupil's direction
        for cam, temporal in ((0, -1.0), (1, 1.0)):
            c = f"source.rendered.camera{cam}."
            settings.update({
                c + "mirror": True, c + "distance": round(70.0 * s, 4), c + "azimuth": temporal * kappa, c + "elevation": -10.0,
                c + "roll": 0.0, c + "focal_length": 8.0, c + "pixel_size": 6.0,
            })
        mostly = "ferret" == name or "rat" == name
        description = (
            f"A physical eye model of the {TITLES[name]} (docs/eye-populations/{name}.md): its globe, cornea, limbus, pupil and kappa from "
            f"populations/species.json, seen through goggles under an infrared LED at the eye's scale ({R:.2f} mm globe, {s:.2f} of Le Grand's), "
            "ray traced, with exact ground truth. A camera on each eye, facing its pupil (kappa " + f"{kappa:g}" + " deg to the side). The iris's pattern, the lids' and the lashes' shape and the light are the human's drawn at the same scale; the lens is the entry's. "
            "THE LOOK IS CHOSEN, NOT MEASURED (plugins/other_eyes/looks.json): the sclera's brightness " + f"{look['sclera_albedo']:g}" + " (the human's 0.74), the iris's " + f"{look['iris_albedo']:g}"
            + " and its texture's contrast " + f"{look['iris_contrast']:g}" + " (the human's 1), " + f"{look['upper_lashes']} upper and {look['lower_lashes']} lower lashes"
            + " (the human's 140 and 40), " + f"{look['lash_length']:g}" + " times as long: " + look["basis"] + " "
            + ("MOSTLY STAND-INS: " if mostly else "Stand-ins (the human's numbers, carried over): ")
            + ", ".join(stands) + f". The lids and the face open {orbit_h:g} deg to the side (the orbit's margin plane from skull measures, minus the human's offset: docs/eye-populations/README.md, the orbit's orientation); their vertical direction (orbit_v) is a stand-in, 0. Torsion from the iris once the 3D eye model is calibrated (Calibrate)."
        )
        profile = {"openiris2_profile": 1, "name": f"Realistic synthetic eyes, {TITLES[name]}", "description": description,
                   "source": base["source"], "pipeline": base["pipeline"], "calibration": base["calibration"],
                   "settings": dict(sorted(settings.items()))}
        out = HERE / "profiles" / f"realistic_{name.replace('-', '_')}.json"
        out.write_text(json.dumps(profile, indent=2) + "\n")
        print(out.relative_to(ROOT), f"s={s:.3f} kappa={kappa:g} pupil={pupil:.2f} mm")


if __name__ == "__main__":
    main()
