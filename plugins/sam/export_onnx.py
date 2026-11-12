"""Makes the sam plugin's model files: SAM 2.1 small's image path exported to ONNX.

  models/sam2/sam2.1_hiera_small.encoder.onnx  (about 138 MB)
      image (1 x 3 x 1024 x 1024 float, RGB 0-255, already resized) -> image_embed (1 x 256 x 64 x 64),
      high_res_feats_0 (1 x 32 x 256 x 256), high_res_feats_1 (1 x 64 x 128 x 128). SAM 2.1's
      normalization (ImageNet mean and standard deviation) is in the graph, and the "no memory"
      embedding it adds to a still image. Its windowing is rewritten with 4-dimensional tensors (the
      same numbers, checked): CoreML has no 6-dimensional reshape, and ONNX Runtime otherwise ran
      each window step on the CPU, the encoder in 27 pieces at half the speed.
  models/sam2/sam2.1_hiera_small.decoder.onnx  (about 17 MB)
      the encoder's three outputs; point_coords (1 x N x 2, the 1024 x 1024 input's pixels), point_labels
      (1 x N: 1 on the object, 0 not, 2 and 3 a box's corners, -1 padding: the caller adds the padding
      point, as SAM 2's predictor does); mask_input (1 x 1 x 256 x 256, a previous mask's logits) and
      has_mask_input (1: 0 or 1) -> low_res_masks (1 x 1 x 256 x 256 logits), iou, object_score. One
      mask (multimask_output false, with SAM 2.1's choice by stability).

Needs Python with torch, onnx and Meta's sam2 package, and the checkpoint:

  pip install torch onnx "git+https://github.com/facebookresearch/sam2.git"
  curl -L -o sam2.1_hiera_small.pt https://huggingface.co/facebook/sam2.1-hiera-small/resolve/main/sam2.1_hiera_small.pt
  python export_onnx.py sam2.1_hiera_small.pt ../../models/sam2

The checkpoint used for the files described in models/sam2/README.md has SHA-256
6d1aa6f30de5c92224f8172114de081d104bbd23dd9dc5c58996f0cad5dc4d38 (Meta's, Apache 2.0).
"""
import os
import sys

import torch
from torch import nn


def window_partition_4d(x, window_size):
    """SAM 2's window_partition with tensors of at most 4 dimensions (the same numbers): CoreML takes
    no 6-dimensional reshape, and ONNX Runtime ran each of the encoder's windowings on the CPU."""
    B, H, W, C = x.shape
    pad_h = (window_size - H % window_size) % window_size
    pad_w = (window_size - W % window_size) % window_size
    if pad_h > 0 or pad_w > 0:
        x = torch.nn.functional.pad(x, (0, 0, 0, pad_w, 0, pad_h))
    Hp, Wp = H + pad_h, W + pad_w
    x = x.reshape(B * (Hp // window_size), window_size, Wp // window_size, window_size * C)
    x = x.permute(0, 2, 1, 3).reshape(-1, window_size, window_size, C)
    return x, (Hp, Wp)


def window_unpartition_4d(windows, window_size, pad_hw, hw):
    """SAM 2's window_unpartition with tensors of at most 4 dimensions."""
    Hp, Wp = pad_hw
    H, W = hw
    C = windows.shape[-1]
    B = windows.shape[0] // (Hp * Wp // window_size // window_size)
    x = windows.reshape(B * (Hp // window_size), Wp // window_size, window_size, window_size * C)
    x = x.permute(0, 2, 1, 3).reshape(B, Hp, Wp, C)
    if Hp > H or Wp > W:
        x = x[:, :H, :W, :]
    return x


class Encoder(nn.Module):
    def __init__(self, m):
        super().__init__()
        self.m = m
        self.register_buffer("mean", torch.tensor([0.485, 0.456, 0.406]).view(1, 3, 1, 1) * 255)
        self.register_buffer("std", torch.tensor([0.229, 0.224, 0.225]).view(1, 3, 1, 1) * 255)

    def forward(self, image):
        x = (image - self.mean) / self.std
        out = self.m.forward_image(x)
        _, feats, _, sizes = self.m._prepare_backbone_features(out)
        if self.m.directly_add_no_mem_embed:
            feats[-1] = feats[-1] + self.m.no_mem_embed
        maps = [f.permute(1, 2, 0).reshape(1, -1, h, w) for f, (h, w) in zip(feats, sizes)]
        return maps[2], maps[0], maps[1]


class Decoder(nn.Module):
    def __init__(self, m):
        super().__init__()
        self.m = m
        self.pe = m.sam_prompt_encoder

    def forward(self, image_embed, high_res_feats_0, high_res_feats_1, point_coords, point_labels, mask_input,
                has_mask_input):
        sparse = self.pe._embed_points(point_coords, point_labels, pad=False)
        dense = has_mask_input.view(1, 1, 1, 1) * self.pe._embed_masks(mask_input) + \
            (1 - has_mask_input.view(1, 1, 1, 1)) * self.pe.no_mask_embed.weight.reshape(1, -1, 1, 1)
        masks, iou, _, obj = self.m.sam_mask_decoder(
            image_embeddings=image_embed, image_pe=self.pe.get_dense_pe(), sparse_prompt_embeddings=sparse,
            dense_prompt_embeddings=dense, multimask_output=False, repeat_image=False,
            high_res_features=[high_res_feats_0, high_res_feats_1])
        return masks, iou, obj


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: export_onnx.py CHECKPOINT OUT_DIR")
    ckpt, out_dir = sys.argv[1:3]
    from sam2.build_sam import build_sam2
    from sam2.modeling.backbones import hieradet
    model = build_sam2("configs/sam2.1/sam2.1_hiera_s.yaml", ckpt, device="cpu").eval()
    os.makedirs(out_dir, exist_ok=True)
    enc, dec = Encoder(model).eval(), Decoder(model).eval()
    img = torch.rand(1, 3, 1024, 1024) * 255
    with torch.no_grad():
        before = enc(img)
        # The encoder's windowing in 4 dimensions (CoreML), checked to give the same numbers.
        hieradet.window_partition, hieradet.window_unpartition = window_partition_4d, window_unpartition_4d
        feats = enc(img)
        diff = max(float((a - b).abs().max()) for a, b in zip(before, feats))
        if diff > 1e-4:
            sys.exit(f"the 4-dimensional windowing changed the encoder's output (by {diff})")
        torch.onnx.export(enc, (img,), os.path.join(out_dir, "sam2.1_hiera_small.encoder.onnx"), input_names=["image"],
                          output_names=["image_embed", "high_res_feats_0", "high_res_feats_1"], opset_version=17,
                          dynamo=False)
        pts = torch.tensor([[[400.0, 400.0], [600.0, 600.0], [500.0, 500.0], [0.0, 0.0]]])
        lab = torch.tensor([[2.0, 3.0, 1.0, -1.0]])
        mask = torch.zeros(1, 1, 256, 256)
        has = torch.tensor([0.0])
        torch.onnx.export(dec, (*feats, pts, lab, mask, has), os.path.join(out_dir, "sam2.1_hiera_small.decoder.onnx"),
                          input_names=["image_embed", "high_res_feats_0", "high_res_feats_1", "point_coords",
                                       "point_labels", "mask_input", "has_mask_input"],
                          output_names=["low_res_masks", "iou", "object_score"],
                          dynamic_axes={"point_coords": {1: "points"}, "point_labels": {1: "points"}},
                          opset_version=17, dynamo=False)
    print("exported to", out_dir)


if __name__ == "__main__":
    main()
