# References

The papers OpenIris 2's decisions rest on. **The PDFs are in `~/Developer/OpenIris2-references/`, not in git** (they are
copyrighted; that folder's README says how it is named). This page is the index: what each paper settles, and the numbers
taken from it. [eye-population.md](eye-population.md) has the full bibliography of the eye's numbers (section *References*);
a paper is listed here when a decision rests on it or when we hold its PDF.

| Status | Meaning |
|---|---|
| **in folder** | the PDF is in `OpenIris2-references`, read |
| **to get** | cited by one of the above or by [eye-population.md](eye-population.md); not collected |

## Collected

### Santos-Villalobos HJ, Barstow DR, Karakaya M, Boehnen CB, Chaum E. *ORNL Biometric Eye Model for Iris Recognition.* IEEE, 2012 (©2012 IEEE, ISBN 978-1-4673-1228-8; probably BTAS 2012, pp. 176–182)

**In folder:** `santos-villalobos-2012-ornl-biometric-eye-model.pdf`. **Read 2026-11-24** (the whole paper, 7 pages).

What it is: an anatomically based, ray-traced model of the visible eye (cornea, aqueous humor, limbus, iris, sclera) for iris
recognition off-axis, with its parameters in one table (Table 1, left eye). **What it settles for us:**

- **The sclera's sphere is a number in a published model: 11.5 mm** (Table 1: *"iris radius, sclera radius, and limbus length (mm): 6.35, 11.5, and 0.6"*).
  Our eye model's globe, the sphere about the rest center through the limbus, comes to 11.44 mm for the typical adult
  (docs/eye-population.md), so this is independent support for taking **R to be the sclera's radius, without the cornea**
  (the PI, 2026-11-24).
- **The iris is a flat disk behind the limbus plane, not in it.** By Table 1 the aqueous humor is 3.16 mm deep (ACD) behind a cornea 0.536 mm thick, so (our reading) the
  iris plane is about **3.7 mm** behind the anterior apex, and the iris has a radius of **6.35 mm**, wider than the visible limbus' half-width (5.9 mm for our
  11.8 mm white to white). The limbus plane (the cornea's edge) is about 2.6 mm behind the apex, so the iris plane is **about 1 mm behind** it.
  What a camera sees as the pupil is the cornea's image of the pupil, in front of the real one (Le Grand: 3.05 mm behind the apex against 3.6 mm): about 0.4 mm
  behind the limbus plane. Hence the model's pupil offset from the limbus plane (PLUGINS-SPEC 8.5.4).
- **The limbus is a band, not a line**: 0.6 mm wide, opaque at the sclera and transparent at the cornea, so at an angle it hides the outer iris (*the limbus
  effect*). Our `limbus` is its center line; the width is not modelled. Relevant to the iris edge torsion and the iris width in the image read.
- **Anterior cornea** Rx = 7.63 mm horizontal, Ry = 7.40 mm vertical, aspheric (Qx = −0.465, Qy = −0.481), from Navarro et al.; the posterior surface (R = 6.4 mm) from
  Liou and Brennan. Our cornea is one sphere of radius 7.8 mm (Le Grand) or 7.79 (human, 0.66 R_axial): the same to a few tenths of a millimeter, but not toric or aspheric.
- **Indices for near infrared**: cornea 1.37, aqueous humor 1.33 (1.377 and 1.339 at 550 nm). Ours: 1.3771 and 1.3374 (the renderer, Le Grand's).

Not in it: the center of rotation, the lens, kappa, the eyes' distance. Its bibliography lists the sources it took the cornea and anterior chamber from
(below).

## To get (cited by the paper above, relevant to our decisions)

| Paper | May settle for us |
|---|---|
| Navarro R, González L, Hernández JL. Optics of the average normal cornea from general and canonical representations of its surface topography. *JOSA A* 2006;23(2):219–232 | the anterior cornea's shape and its asphericity: today a sphere |
| Liou H-L, Brennan NA. Anatomically accurate, finite model eye for optical modeling. *JOSA A* 1997;14(8):1684–1695 | a schematic eye's posterior cornea, anterior chamber and lens, for the lens and P4 (`optics`) |
| Escudero-Sanz I, Navarro R. Off-axis aberrations of a wide-angle schematic eye model. *JOSA A* 1999;16(8):1881–1891 | the same family of schematic eyes |
| Vurgese S, Panda-Jonas S, Jonas JB. Scleral thickness in human eyes. *PLoS ONE* 2012;7(1):e29692 | the sclera: its thickness, for whether the globe's sphere is the outer or the inner surface |
| Hashemi H, Mehravaran S, Rezvan F. Changes in corneal thickness, curvature, and anterior chamber depth during the menstrual cycle. *Can J Ophthalmol* 2010;45(1):67–70 | the spread of the cornea's thickness, curvature and anterior chamber depth: the pupil offset's width |
| Aguirre GK. The entrance pupil of the human eye. *Sci Rep* 2019 ([PMC6597540](https://pmc.ncbi.nlm.nih.gov/articles/PMC6597540/)) | how far the entrance pupil is from the apex, and how it moves (the pupil offset) |
| Ohlendorf A, Schaeffel F, Wahl S. Positions of the horizontal and vertical centre of rotation in eyes with different refractive errors. *Ophthalmic Physiol Opt* 2022;42:376 ([PMC9303901](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC9303901/)) | the two centers of rotation and the reach ratio (docs/eye-population.md, section 2) |

The ones with a PMC link are open access. Everything else the eye's numbers rest on is in [eye-population.md](eye-population.md)'s bibliography.
