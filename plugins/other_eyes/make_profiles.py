#!/usr/bin/env python3
"""Writes the other-eyes plugin's profiles (profiles/realistic_<species>.json) from populations/species.json and the core's realistic profile.

    python3 plugins/other_eyes/make_profiles.py [--out FOLDER]

One profile per species: the core's "Realistic synthetic eyes, one camera per eye" with the species' population selected, its kappa and the geometric
middle of its pupil's range, and the goggles' rig at the eye's scale (the camera 70 s mm away, its LED and the camera's pixels the same, so the image is the
human's image of a smaller or larger eye and every threshold in pixels of the core's profile holds), each camera facing its eye's pupil (kappa to the side).
The rig is the profile's (PLUGINS-SPEC 8.15), written as the rig's values: each camera's pose, rig.camera<N>.x, y, z, yaw and pitch, and the one light by
each eye, rig.lights, from the geometry of the renderer's goggles (a camera on the eye's temporal side at 10 degrees below, aimed at the entrance pupil);
the rendered eyes draw what the rig says, at Start.
Nothing here is typed by hand per species: it is the file's numbers (SPECIES-SPEC 4). Run it again when species.json changes.
A test (plugins/other_eyes/tests/test_make_profiles.py, in ctest) runs it into a scratch folder with --out and compares what it wrote with the committed profiles.
"""
import argparse
import json
import math
import pathlib

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
LE_GRAND_R = 12.3347  # the renderer's Le Grand globe radius (populations/eye-models.json): the scale s = R / this

IPD_MM = 63.0  # the rig's eyes (kTypicalEyeDistanceMm): the cameras' places are from the point between them
CAMERA_BELOW_DEG = 10.0  # the goggles' camera, below the eye
LED_OFFSET_DEG = 14.0  # the goggles' LED, below and temporal of the camera, as the eye sees them
LED_DISTANCE = 0.6  # of the camera's distance
BEAM_DEG = 37  # a light's beam: the half-intensity half-angle, as every light has by default

TITLES = {
    "rhesus-macaque": "rhesus macaque", "common-marmoset": "common marmoset", "domestic-cat": "domestic cat",
    "ferret": "ferret", "mouse": "mouse", "rat": "rat",
}


# The rig's frame, in these two functions only (D516, SPEC 9.2): x forward, y to the subject's right, z down, in mm. The angles are the subject's own:
# an azimuth or a yaw + to the right, an elevation or a pitch + up (so up is -z). They are the core's direction_of_angles and angles_of_direction.
def direction_of_angles(azimuth_deg, elevation_deg):
    a, e = math.radians(azimuth_deg), math.radians(elevation_deg)
    return (math.cos(e) * math.cos(a), math.cos(e) * math.sin(a), -math.sin(e))


def angles_of_direction(d):
    """The azimuth and elevation (degrees) of the unit vector `d`: the inverse of direction_of_angles."""
    return math.degrees(math.atan2(d[1], d[0])), math.degrees(math.asin(max(-1.0, min(1.0, -d[2]))))


def camera_rig(side, azimuth_deg, distance, entrance_pupil_x):
    """A goggles camera as the rig has it: from the point between the eyes, `distance` mm from the eye (at `side`, its y) along (azimuth, -10 deg),
    aimed at the eye's entrance pupil, its image level (roll 0), through a mirror."""
    d = direction_of_angles(azimuth_deg, -CAMERA_BELOW_DEG)
    pos = (distance * d[0], side + distance * d[1], distance * d[2])
    f = (entrance_pupil_x - pos[0], side - pos[1], -pos[2])
    n = math.sqrt(sum(v * v for v in f))
    yaw, pitch = angles_of_direction(tuple(v / n for v in f))
    return {"x": pos[0], "y": pos[1], "z": pos[2], "yaw": yaw, "pitch": pitch}


def light(side, azimuth_deg, distance):
    """The LED of the eye at `side` (its y), in the rig's frame, to a tenth of a mm, aimed at that eye with the default beam: its yaw and pitch as a
    camera's (yaw + to the subject's right, pitch + up, 180 and 0 facing the subject)."""
    d = direction_of_angles(azimuth_deg, -CAMERA_BELOW_DEG - LED_OFFSET_DEG)
    x, y, z = (round(v, 1) for v in (distance * d[0], side + distance * d[1], distance * d[2]))
    f = (0.0 - x, side - y, 0.0 - z)
    n = math.sqrt(sum(v * v for v in f))
    yaw, pitch = angles_of_direction(tuple(v / n for v in f))
    return (x, y, z, yaw, pitch, BEAM_DEG)


LIGHT_DEFAULTS = {"x": 40.0, "y": 0.0, "z": 0.0, "yaw": 180.0, "pitch": 0.0, "beam": 37.0}  # a light's declared defaults (rig.light<N>.*)


def number_text(v):
    """As the rig writes a light: six significant digits, the shortest text of the number (-0 as 0)."""
    return f"{v:g}" if v != 0 else "0"


def main():
    arguments = argparse.ArgumentParser(description="Writes the other-eyes plugin's profiles.")
    arguments.add_argument("--out", type=pathlib.Path, default=HERE / "profiles", help="the folder to write them to (default: this plugin's profiles/)")
    out_folder = arguments.parse_args().out
    species = json.load(open(ROOT / "populations" / "species.json"))["populations"]
    base = json.load(open(ROOT / "src" / "core" / "profiles" / "realistic_one_camera_per_eye.json"))
    looks = json.load(open(HERE / "looks.json"))["species"]
    out_folder.mkdir(exist_ok=True)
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
            settings["source.cameras.rendered." + key] = look[key]
        for key in ("upper_lid", "lower_lid"):  # the lids' margins' heights, where a picture shows them (otherwise the human's defaults)
            if key in look:
                settings["source.cameras.rendered." + key] = look[key]
        settings.update({
            "subject.population": name,
            "source.cameras.rendered.kappa": kappa,
            "source.cameras.rendered.pupil_diameter": round(pupil, 3),
            "source.cameras.rendered.led_radius": round(1.5 * s, 4),
        })
        entrance_pupil_x = R * (math.sqrt(1.0 - e["iris_radius"]["mean"] ** 2) - e["pupil_offset"]["mean"])  # the cornea meets the globe at the limbus
        lights = []
        # camera 0 sees the left eye, camera 1 the right; each faces its pupil: the temporal side's azimuth is the pupil's direction. The left eye is at
        # -y and its temporal side is the left, an azimuth -: `temporal` (-1 left, +1 right) is the sign of both
        for cam, temporal in ((0, -1.0), (1, 1.0)):
            side = temporal * 0.5 * IPD_MM
            pose = camera_rig(side, temporal * kappa, round(70.0 * s, 4), entrance_pupil_x)
            for key, value in pose.items():
                settings[f"rig.camera{cam}.{key}"] = value
            lights.append(light(side, temporal * (kappa + LED_OFFSET_DEG), LED_DISTANCE * round(70.0 * s, 4)))
        settings["rig.lights"] = len(lights)
        for n, l in enumerate(lights, 1):
            for key, v in zip(("x", "y", "z", "yaw", "pitch", "beam"), l):
                if v != LIGHT_DEFAULTS[key]:
                    settings[f"rig.light{n}.{key}"] = json.loads(number_text(v))  # as the rig writes a number: 2, not 2.0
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
        profile = {"openiris2_profile": 6, "name": f"Realistic synthetic eyes, {TITLES[name]}", "description": description,
                   "source": base["source"], "pipeline": base["pipeline"], "calibration": base["calibration"],
                   "settings": dict(sorted(settings.items()))}
        out = out_folder / f"realistic_{name.replace('-', '_')}.json"
        out.write_text(json.dumps(profile, indent=2) + "\n")
        print(out, f"s={s:.3f} kappa={kappa:g} pupil={pupil:.2f} mm")


if __name__ == "__main__":
    main()
