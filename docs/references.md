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

### Hooge ITC, Niehorster DC, Hessels RS, Cleveland D, Nyström M. *The pupil-size artefact (PSA) across time, viewing direction, and different eye trackers.* Behav Res Methods 2021;53:1986–2006 (doi 10.3758/s13428-020-01512-2; open access, CC BY 4.0)

**In folder:** `hooge-2021-pupil-size-artefact.pdf`. **Read 2026-11-25** (the text, 21 pages; the simulation's parameter appendix not read).

What it is: six experiments with an EyeLink 1000 (Plus), a Tobii Pro Spectrum and a self-built tracker on the **pupil-size artefact** (PSA), the gaze deviation a pupil-minus-CR tracker reports when
the pupil changes size and the eye does not turn, with the background going slowly black → white → black (0.125 Hz). **What it settles for us:**

- **It is a pupil-signal problem, not a glint one.** The CR is a reflection from the cornea's front and is not moved by refraction through it, so P1 (and P4) gaze does not have it; pupil-based gaze does.
- **Size.** The horizontal PSA slope at viewing direction 0° is **from −0.055 °/mm (one participant) to −0.674 °/mm (another)**, four participants, left eye, self-built tracker; −0.567 °/mm is another's
  (Fig. 12 caption), each mm of pupil diameter. Earlier reports: Wyatt 2010 mean 0.81°, largest 1.22° (7 participants); Drewes et al. 2014 up to 5° (39 participants), the two eyes of one person differing by 0.1° to 3.0°.
  Over a 2 to 6 mm pupil that is roughly 0.1° to 2.7°, against a tracker's 0.2° to 0.5°.
- **It is stable.** Within an hour, over 11 days and over about a year (7 of 8 participants), and **an eye has its own**: it differs between people and between the two eyes of one person. A *recalibration* shifted the gaze by
  as much as the PSA itself (the participant cannot refixate the grid exactly): so compare PSA curves within one calibration.
- **Two components** (Choe et al. 2016, supported here): an **idiosyncratic** one, the pupil's center moving within the eye as the iris muscles dilate and constrict (the slope at 0°), and a **viewing-direction** one: the slope **falls with the angle between the eye and the camera axis**
  in all four participants over −12° to 12° (eight targets, 3° steps, 80 s each), mirrored when the camera is moved 18° to the other side. The second is why a PSA belongs to a *setup*, not only to an eye.
- **Not refraction.** Their one-dimensional model of the cornea, and Aguirre's 2019 model without its decentration, give a viewing-direction PSA **10 to 40 times smaller** than measured (and Aguirre's in the opposite direction): the cornea's optics are a small part of it. That agrees with our estimate that a
  pupil center off by a few tenths of a mm changes the refraction of the iris edge by a few thousandths of a mm: the shift matters for gaze, not for the refraction model.
- **Compensation that exists** (all by calibrating under varying light, or regressing on pupil size): Merchant et al. 1974 (a table of null vectors by pupil diameter), Cleveland 2003 (a patent: calibrate under varying scene light, build a pupil-shift curve), Wyatt 2010 (up to 45 % of it),
  Drewes et al. 2014 (offline calibration under different lighting, **up to 74 %**; they note that a calibration with pupil size **and** viewing direction as variables could in principle prevent it), Choe et al. 2016 (regress pupil size out during fixation).
  The authors ask for a calibration that gives that mapping in less time.
- **For us:** the eye model's pupil-size term (D284; the second stage does not take the pupil's size) is **per eye, with an interaction with the gaze direction relative to the camera's axis**, and the calibration should **vary the background's luminance** (a setting, with a sweep) so the pupil spans its working range; see the shared notes' `second-stage-design.md`.

## To get (cited by the paper above, relevant to our decisions)

| Paper | May settle for us |
|---|---|
| Navarro R, González L, Hernández JL. Optics of the average normal cornea from general and canonical representations of its surface topography. *JOSA A* 2006;23(2):219–232 | the anterior cornea's shape and its asphericity: today a sphere |
| Liou H-L, Brennan NA. Anatomically accurate, finite model eye for optical modeling. *JOSA A* 1997;14(8):1684–1695 | a schematic eye's posterior cornea, anterior chamber and lens, for the lens and P4 (`optics`) |
| Escudero-Sanz I, Navarro R. Off-axis aberrations of a wide-angle schematic eye model. *JOSA A* 1999;16(8):1881–1891 | the same family of schematic eyes |
| Vurgese S, Panda-Jonas S, Jonas JB. Scleral thickness in human eyes. *PLoS ONE* 2012;7(1):e29692 | the sclera: its thickness, for whether the globe's sphere is the outer or the inner surface |
| Hashemi H, Mehravaran S, Rezvan F. Changes in corneal thickness, curvature, and anterior chamber depth during the menstrual cycle. *Can J Ophthalmol* 2010;45(1):67–70 | the spread of the cornea's thickness, curvature and anterior chamber depth: the pupil offset's width |
| Drewes J, Zhu W, Hu Y, Hu X. Smaller is better: drift in gaze measurements due to pupil dynamics. *PLoS ONE* 2014;9 | the compensation by calibrating under different lighting (up to 74 %), 39 participants: the design our calibration's luminance option follows |
| Choe KW, Blake R, Lee SH. Pupil size dynamics during fixation impact the accuracy and precision of video-based gaze estimation. *Vision Res* 2016;118:48–59 | the two components of the PSA, and regressing pupil size out |
| Wyatt HJ. The human pupil and the use of video-based eyetrackers. *Vision Res* 2010;50:1982–1988; and The form of the human pupil. *Vision Res* 1995;35:2021–2036 | the pupil's shape and decentration with its size; the first measurement of the PSA in a tracker |
| Wildenmann U, Schaeffel F. Variations of pupil centration and their effects on video eye tracking. *Ophthalmic Physiol Opt* 2013;33:634–641 | the pupil's displacement against pupil size, measured with a tracker we can read |
| Aguirre GK. The entrance pupil of the human eye. *Sci Rep* 2019 ([PMC6597540](https://pmc.ncbi.nlm.nih.gov/articles/PMC6597540/)) | how far the entrance pupil is from the apex, and how it moves (the pupil offset) |
| Ohlendorf A, Schaeffel F, Wahl S. Positions of the horizontal and vertical centre of rotation in eyes with different refractive errors. *Ophthalmic Physiol Opt* 2022;42:376 ([PMC9303901](https://www.ncbi.nlm.nih.gov/pmc/articles/PMC9303901/)) | the two centers of rotation and the vertical-to-horizontal ratio (docs/eye-population.md, section 2) |

The ones with a PMC link are open access. Everything else the eye's numbers rest on is in [eye-population.md](eye-population.md)'s bibliography.
