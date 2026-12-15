# The dpi plugin (`dpi`)

Profiles of dual Purkinje imaging, after Ryan Ressmeyer's OpenIrisDPI ([docs/spec/P4-SPEC.md](../../docs/spec/P4-SPEC.md)). **Off until someone turns it on** in Settings, Plugins.

It has **no code**: P4 (`oi.p4.blob`, `oi.eye.center`, `oi/p4`...) and the eye model's reading of them are the core's ([D597](../../docs/decisions/597-p4-is-an-option-of-the-eye-model-its-stages-are-the-cores.md)),
and "DPI" is only the kind of rig. The plugin registers nothing; it brings the three profiles in `profiles/` (PLUGINS-SPEC 22.4), and the tests that run them.

- **Synthetic DPI rig (basic)** and **(realistic):** the basic synthetic eyes with P4 (`source.cameras.synthetic.p4`) and the rendered eyes' `dpi` bench (a camera straight ahead at about
  39 px/mm, one LED), each with the P4 pipeline and the eye model, which reads P1 and P4 as the pipeline has them. They need no camera. The settings are the small eyes' (basic) or Ryan's with the exposure halved (realistic).
- **DPI binocular rig:** one Teledyne camera per eye at 500 Hz with P4; it needs the Spinnaker plugin for the cameras, and the serials are each lab's. Its rig is the geometry that fits the lab's calibration sessions (cameras 29.2° below the eyes on a 378.9 mm arc, 12865 px focal length, one light 58 mm in front of them and 20 mm above): with P4 the camera's tilt matters (7° off adds about 0.7° to the held-out gaze in the scratch fit); the light's height was only moved with the camera's tilt there. In the engine on the lab's three calibration sessions, leaving one target out gives 0.33 to 0.78° (D621).
