# D19. Stages declare which pixels they read

- **Date:** 2026-11-08
- **Who:** the PI

Stages declare which pixels they read: luminance (works on any camera) or color ([SPEC 8.1](../spec/SPEC.md#81-pixels-and-color)).

From SPEC 8.1: built on 2026-11-12 (commit 486224d, *"kept only when a step uses color"*): frames are `gray8` or `yuv420`, a step says it reads color as any input (`can_use<out::Color>()`, or `require`), and the engine then tells the source at Start (`FrameSource::set_color`), so the cameras that give color (video files and webcams) fill `yuv420` frames, converted once from what OpenCV decodes (U and V from each 2 x 2 block's mean color, full-range BT.601, the luminance exactly the gray conversion's), and the pool's frames hold 1.5 bytes a pixel. Without such a step nothing changes: gray frames, a gray pool, no conversion. A step that needs color refuses, when the profile loads, a source whose cameras give only luminance. `iris.sam` was the first to use it: SAM gets the view's RGB (only the part of the frame the view covers is converted). On the NOVEL pendular clip, same build, lid clicks still on: blinks 85% / 83% of frames to 85% / 85%, saccades 58% / 52% to 62% / 58%. Recordings and the interface kept the luminance only (still so). Tests: the conversion and the pool's sizes (`test_frame.cpp`); a color video written at test time, as PNG images (lossless) and as MJPEG, whose colors a test step reads within 2 levels of OpenCV's decode, and the same video without the step: gray frames, a gray pool, the same luminance (`test_color.cpp`).
