# The other-eyes plugin (`other_eyes`)

Profiles of realistic rendered eyes of other species: a rhesus macaque, a common marmoset, a domestic cat, a ferret, a mouse and a rat
([docs/spec/SPECIES-SPEC.md](../../docs/spec/SPECIES-SPEC.md), the PI's decisions in its section 10). **Off until someone turns it on** in Settings, Plugins.

It has **no code that draws**: the core's ray tracer draws every species, from the kind of eye the profile selects
(the subject's population, `subject.population`, an eye population of [populations/species.json](../../populations/species.json), which stays in the core's folder:
`EyeSurfaces::from_population`, `src/core/eye_model/eye_surfaces.cpp`). The plugin registers nothing; it brings the six profiles in `profiles/`. (The id is `other_eyes`, not
`other-eyes`: a plugin's id is an identifier, and its generated C++ names are made from it.)

## What a profile is

The core's *Realistic synthetic eyes, one camera per eye* with:

- **the species' population**, its **kappa**, and the **geometric middle of its pupil's range** (the human's 4 mm is the middle of 2 and 8);
- **the goggles' rig at the eye's scale** `s` = the globe's radius over Le Grand's: the camera 70 `s` mm away, the same lens and pixels, so the image is the
  human's image of a smaller or larger eye and every threshold in pixels of the core's profile holds. A real rodent rig is closer and magnified: this is a deliberate
  simplification, one rule for the whole scene, not fitted to images;
- **each camera facing its pupil**: the optic axis is kappa from the line of sight, so the camera sits kappa to the side, as a real rig is beside a mouse's head. No `both eyes` rig.

`make_profiles.py` writes them from the file's numbers (nothing is typed per species); run it again when `species.json` changes. A test in `ctest`
([tests/test_make_profiles.py](tests/test_make_profiles.py)) runs it into a scratch folder (`--out`) and checks that it writes the committed profiles.

## What is drawn, and what is not

**The species' globe:** its size, the cornea's radius and place, the limbus, the entrance pupil and the iris's plane, and the orbit's direction (the lids and the face open
along it). **The human's, scaled:** the iris's pattern, the lids' shape, the lashes' shape, the posterior cornea, the light. **A look, chosen and not measured** ([looks.json](looks.json), six numbers per species: the sclera's brightness, the iris's brightness and contrast, the lashes' number and length): a darker, flatter iris and no lashes for the rodents, a coarse iris and few upper lashes for the cat, and so on. Not done: fur, a slit pupil's shape, the iris pattern per species. **The species' lens** is drawn from its `optics` (radii, thickness, indices), so P3 and P4 are where the entry puts them: most of those numbers are stand-ins (the ferret's and rat's radii, the mouse's and cat's back radius), and a ball lens's gradient is a uniform index here.
So the outside of the eye is the species'; **the inside is only as good as the entry's `optics`** (the pupil seen through the cornea is right to the first order).
The ferret and the rat are **mostly stand-ins** (their descriptions say which), and **every species' orbit direction is from skull measures in the horizontal** (Heesy's orbital convergence, the species' minus the human's: [docs/eye-populations/README.md](../../docs/eye-populations/README.md), the orbit's orientation) **and a stand-in in the vertical** (0).
