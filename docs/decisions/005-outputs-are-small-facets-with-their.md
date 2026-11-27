# D5. Outputs are small facets with their own IDs

- **Date:** 2026-11-08
- **Who:** the PI

Outputs are small facets with their own IDs (`oi/pupil/center`, `/size`, `/contour`, `/ellipse`), not one output per thing. Different stages may provide different facets of the same thing; each facet has one producer and its own status. Derived facets (an ellipse from a contour) come only from explicit stages.
