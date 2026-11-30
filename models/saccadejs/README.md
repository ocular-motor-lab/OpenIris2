# SaccadeJS eye network

Webcam gaze in the `webcam.eyes.saccadejs` stage (the [webcam plugin](../../plugins/webcam/README.md)) uses the eye network
of [SaccadeJS](https://saccade.jspsych.org) by Josh de Leeuw and contributors, licensed under the MIT
License (copy in `LICENSE-MIT.txt`). It runs with ONNX Runtime (it needs an operation OpenCV's DNN
module doesn't have). The file is unchanged: its SHA-256 identifies it, and recordings name it.

| File | Release | SHA-256 | Input | Outputs |
| --- | --- | --- | --- | --- |
| `eye_embedding.onnx` | eye-embedding 1.0.0 (2026-09-09) | `5a1a111e37f97bd50fcffccbf6498bf377700d27cd4e3ea5bc5d237541a3c73a` | `eye_image` [1, 36, 144, 1] float32, 0–255 | `embedding` [1, 128]; `cal_weight` [1, 1], 0–1 |

`releases.json` is SaccadeJS's list of published releases (from `packages/core/models/` of
[jspsych/saccadejs](https://github.com/jspsych/saccadejs)): the stage looks up the file's SHA-256
in it to name the release it matches.

## What the network expects (preprocessing contract 1)

The input must be prepared exactly as the network was trained, or it gives numbers that look fine
and mean nothing:

1. An upright box from MediaPipe face mesh points: left at point 226, right at 446, top at the
   higher of 27 and 257, bottom at the lower of 23 and 253, each padded by 1% of the image
   (width for left and right, height for top and bottom), truncated to whole pixels.
2. Grayscale (BT.601), resized to 144 × 36 with OpenCV's bilinear interpolation.
3. Contrast equalized with CLAHE: clip limit 2.0, 8 × 8 tiles.

From SaccadeJS's `packages/core/src/crop.ts`. Its published version: the [model
page](https://saccade.jspsych.org/models/).

## Where OpenIris 2 looks for it

In the `saccadejs` folder of the first models folder that has it, through the one lookup every
plugin uses ([PLUGINS-SPEC 17.6](../../docs/spec/PLUGINS-SPEC.md#176-models-next-to-the-program-or-the-plugin)):
`$OPENIRIS_MODELS`, the copy installed with the program, `models` next to each plugins folder,
`./models`, then this folder of the source tree. The stage's setting `model_file` names another
file instead.
