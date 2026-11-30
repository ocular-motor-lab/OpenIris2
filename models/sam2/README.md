# SAM 2.1 for the iris in videos

The [sam plugin](../../plugins/sam/README.md)'s stage `sam.iris.segment` runs Meta's
[Segment Anything 2.1](https://github.com/facebookresearch/sam2), small model (Hiera-S), licensed
under the Apache License 2.0 (copy in `LICENSE-Apache-2.0.txt`), with ONNX Runtime. Its image path
is exported to ONNX in two files:

| File | What | Input | Output |
| --- | --- | --- | --- |
| `sam2.1_hiera_small.encoder.onnx` | image encoder (about 138 MB) | 1024×1024 RGB in 0–255, already resized (normalization inside) | image embedding and the two high-resolution feature maps |
| `sam2.1_hiera_small.decoder.onnx` | prompt and mask decoder (about 17 MB) | the encoder's outputs, points with labels (a box as two points), a previous mask | one mask's logits, 256×256 |

**They aren't in the repository** (too large): make them with
[`plugins/sam/export_onnx.py`](../../plugins/sam/export_onnx.py) from Meta's checkpoint, as its
header says, and put them here, or in a `sam2` folder of `$OPENIRIS_MODELS`.

## The files used so far

From `sam2.1_hiera_small.pt` (Meta's, from `huggingface.co/facebook/sam2.1-hiera-small`, SHA-256
`6d1aa6f30de5c92224f8172114de081d104bbd23dd9dc5c58996f0cad5dc4d38`), exported with torch 2.15,
sam2 1.x (GitHub, November 2026) and opset 17:

| File | SHA-256 |
| --- | --- |
| `sam2.1_hiera_small.encoder.onnx` | `e02ea3e96a2de0450b1e1890fb404d039285a5a1663b173f2b749d9f37834680` |
| `sam2.1_hiera_small.decoder.onnx` | `07f6fa2733456afec2e544e23d5017bddea86ba25aafefbd720a36356b92764b` |

Another export may give other bytes (and SHA-256s) with the same numbers; every recording notes the
SHA-256 of the files that made it ([PLUGINS-SPEC 16.2](../../docs/spec/PLUGINS-SPEC.md#162-model-files-are-data)).

## Where OpenIris 2 looks for them

In the `sam2` folder of the first models folder that has them, through the one lookup every plugin
uses ([PLUGINS-SPEC 17.6](../../docs/spec/PLUGINS-SPEC.md#176-models-next-to-the-program-or-the-plugin)):
`$OPENIRIS_MODELS`, the copy installed with the program, `models` next to each plugins folder,
`./models`, then this folder of the source tree. Or set the stage's `encoder_file` and
`decoder_file`.
