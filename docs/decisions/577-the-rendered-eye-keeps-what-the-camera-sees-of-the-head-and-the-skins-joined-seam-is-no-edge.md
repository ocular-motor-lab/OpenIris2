# D577: The rendered eye works the head out once, and the skin's joined seam is no edge

2026-12-01. The PI: "could the eye rendered be accelerated? why it cannot do faster framerates? Is not
that complex of a render, no?" They were right that the scene is simple (the `simple` model draws it in
0.23 ms): the ray tracer spent its time on what never changes.

**Found.** A profile of one frame (one core, 640 × 480, goggles, `samples` 4): about 40 % in the lids
and the skin, which cover 60 % of the picture and are the same skin every frame (the lid sphere's
`asin`, `atan2`, `sin` and `pow` for every pixel, even those that end in the eye, and two octaves of
noise per skin pixel); about 25 % in libm in all; 35 to 40 % in the edge pass, a third of it on the seam
where the face's plane cuts the lids' sphere, an edge by the ids and none in the picture; the eye's ray
tree about 11 %. Everything the camera sees of the head (the face or the sphere, where on the margins'
parameter, the skin's albedo and its light) is fixed to the head, the camera and the lights. Only the
lids' margins move, and they enter by two numbers.

**Decided.**
- The scene's head-fixed part is a type of its own, `Head`, and what a ray meets of it a `HeadHit`.
  A frame asks a per-pixel table of them (`HeadMap`, kept per equal head and region, the newest few
  within 256 MB) whether this frame's margins leave a pixel open and how dark they make the skin;
  the table is made on the first frame and again when the head changes. Bit for bit what working it
  out every frame gave, so the first pass changes no byte.
- The face's plane and the lids' sphere are one skin: a seam where they join (the plane cuts the
  sphere: `kJoin`) is no edge, a silhouette (the sphere in front of the plane, seen from the side) is
  one. It changes the pictures: those pixels are no longer averaged over `samples` × `samples` rays,
  as no other skin pixel is.
- A pixel whose whole 3 × 3 neighborhood is in the lids' opening traces its extra rays straight into
  the eye, skipping the lids: a margin can't pass between nine open pixels' centers. Same bytes on every
  frame measured.
- Exactly the same results, faster: the lid margins' shape once per point (it was worked out four
  times), the crease and the margin's edge only where they are not exactly 1, the blur and the lashes'
  coverage by rows and spans, the edge test with a fast path.

**Result** (640 × 480, goggles, `samples` 4, a Mac shared with other work, least of alternating runs
against the renderer of the commit before): one core 88 ms of CPU per frame became 33 to 40, all cores
34 ms became 15; with `samples` 2, 69 became 23. The pictures: 0.05 % of the pixels differ over 110
frames in 24 scenarios, mostly by one gray level, 284 pixels by 2 to 4 (fur, wide pixels); 1, 3 and all threads
give the same bytes. A head that changes every frame pays what it did before: no gain, no loss.

**Not done, and why.** A GPU path (the renderer is multiplatform and byte-for-byte repeatable);
`float` or NEON (scalar `float` gains little on arm64, vectors across rays would be a rewrite); the
default `samples` (the PI's quality choice; 2 × 2 is reported in the spec); the first pass's sample as
one of the `samples` × `samples` (for an even number the pixel's center is not one of them, so it
would move every edge sample); a threshold on the radiance step across the seam (it needs a number
and gave larger changes in fur and wide pixels); skipping the Purkinje paths P2 to P4 far from their
predicted images (needs a bound on the spots' size: not proved).

Changes RENDERED-EYE-SPEC 8 and 11.1.
