# D17. A view's region is four corners in the camera image

- **Date:** 2026-11-08
- **Who:** the PI

A view's region is four corners in the camera image (outer pixel edges, ordered from the image's top-left, clockwise); an upright rectangle needs no copy, any other quadrilateral is resampled by the stage that reads it, at its own resolution and with its own flip. Measures are mapped back to camera coordinates and the corners are recorded.
