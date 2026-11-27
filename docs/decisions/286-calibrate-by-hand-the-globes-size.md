# D286. Calibrate by hand: the globe's size is its radius, the cornea's center following

- **Date:** 2026-11-25
- **Who:** the PI
- **Spec:** [PLUGINS-SPEC 8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand)

**Calibrate by hand: the globe's size is its radius, the cornea's center following** ([8.8.1](../spec/PLUGINS-SPEC.md#881-the-eye-model-placed-by-hand); the PI: *"in the calibrate by hand option something is pinning the globe size, I don't know why I can't change it"*): the globe's width field and its edge drag set the *pixel size* at the eye, and with the iris's width in the image set (the circle about the pupil, 163 px in the PI's frame) that did nothing: the placement keeps the iris looking that wide (`keep_iris`: its true width is what shows that many pixels through the eye placed), so an eye moved nearer or farther is drawn with the same iris and the globe round it with the same width, the cornea's shape tying the two (a pixel size 15 % nearer or farther drew the globe 297.113 px both times; a globe radius 6 % bigger or smaller, 7 % wider or narrower, the iris still 158 px). The width field and the edge now set **the globe's radius** (`EyeShape::with_globe_radius`: the cornea's radius stays, its center follows, `sqrt(R² - (iris/2)²) - sqrt(rc² - (iris/2)²)` as for a kind of eye, and the pupil stays as far behind the limbus's plane as it was), the iris's width in the image and the eye's distance as they are; the tooltip says so. What it gives up: the edge no longer moves the eye in depth (the pixel size is where the iris's width and the rig's distances put it).

Revises [D408](408-the-globes-size-typed-as-its.md) in what the globe's width sets: the globe's radius, not the pixel size at the pupil.
