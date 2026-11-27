# D480. A glint has a size range, regions are seen whole, and the first is the one with the most light

- **Date:** 2026-11-17
- **Who:** Claude, in the DPI work on the rendered goggles
- **Spec:** [DPI-SPEC 7](../spec/DPI-SPEC.md#7-differences-from-ryans-plugin), [DPI-SPEC 5](../spec/DPI-SPEC.md#5-settings)

On a camera that sees the lids (the rendered goggles), `glints.p1` took the lit skin below the lower lid for P1, and `dpi.p4` then took the real P1, half on the pupil's edge, for P4 (commit 9d4f951, 2026-11-17). Four rules for P1 came with the fix:

- **A size range:** `pipeline.glints.p1.min_diameter` and `max_diameter` (5 to 40 px), per eye, one range on the Eyes tab (*P1 size*; *Glint size* since the merge into `glints.blob`, [D290](290-one-glint-detector-p1-is-the.md)). Ryan's has only the smallest. The light saturates the skin below the lower lid and patches of the sclera, the largest bright regions near the pupil, so a bright region or a measured spot wider than the largest isn't P1. The default largest (40 px) was P1's window; set it for the camera: on the rendered goggles P1 is about 10 px across and lit skin and sclera up to 30, so 20 px finds P1 on every frame (40 px misses some, no limit nearly all).
- **Regions seen whole:** bright blocks one block apart join (a lash across the lit skin doesn't cut it into pieces as small as P1), and the bright blocks beyond the search circle count (a region it cuts isn't judged by its part inside); only regions reaching into the circle can be P1.
- **The region with the most light:** P1 is the region with the most light above the threshold, not the most bright blocks (`pick` = `largest`): P1 saturates, where a lit fleck of skin or iris barely passes the threshold; on the rendered goggles a fleck by the lower lid had more blocks than P1 and a fifth of its light. Ryan's rule, the centroid of everything bright (`pick` = `all`), stays a choice: any other reflection above the threshold (a saturated P4, a second light) pulls it away from P1.
- **Measured on its own pixels:** in the measuring square, only those of its region's blocks and of the blocks touching them (its rim, where blocks fall below the threshold but pixels don't), not everything bright in the square, which assumes P1 is alone there. The square itself went on 2026-11-26 ([D292](292-no-measuring-radii-a-glint-and.md)).

Tests: synthetic scenes for each rule, and the rendered goggles (20 frames, both eyes, P1 size 5 to 20 px): P1 within 0.55 px, P4 within 0.1 px; with no limit on P1's largest size, P1 was on the lit skin or sclera on all 20.

Related: [D479](479-p1-looks-where-the-light-puts-it.md), [D481](481-p4-must-lie-inside-the-pupil.md), [D173](173-first-glint-nearest-bright-spot.md) (the core's glint stage, the same day).
