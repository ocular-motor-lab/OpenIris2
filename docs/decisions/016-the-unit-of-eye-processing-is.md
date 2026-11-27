# D16. The unit of eye processing is a view (one eye in one camera)

- **Date:** 2026-11-08
- **Who:** the PI

The unit of eye processing is a view (one eye in one camera); several cameras per eye give several views. A stage declares its scope: one view (the default), all views of an eye, or the frame set. Frame-set stages (face detection, the webcam case) come first and can define the views.
