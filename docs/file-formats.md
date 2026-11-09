# File formats

A recording is a folder (spec 15). Everything is written while recording, appended as it goes,
so a crash loses at most the last moments. The JSON sidecar is written when recording starts and
rewritten with a summary when it stops.

```
<name>_<date-time>/
  <name>_samples.tsv     one row per tracked frame set
  <name>_samples.json    sidecar: columns, units, conventions, settings, source, summary
  <name>_events.tsv      events: messages, commands, settings edits
  <name>_frames.tsv      timing of every recorded frame, per camera
  <name>_shapes.bin      pupil radial shapes (optional)
  <name>_cam0.oivid      raw frames of camera 0 (one file per camera)
  <name>_cam1.oivid
```

All binary values are little-endian (every supported platform is).

## Samples: `_samples.tsv`

Tab-separated text with a header row. Missing values are `NaN`. The columns, their units and
descriptions are listed in the sidecar (`columns`), generated from the same definition as the
file, so they always agree. Each column belongs to an output (`output` in the sidecar, e.g.
`oi/pupil/center` for `left_pupil_x`); a profile's record list (`record.outputs`, also in the
sidecar) can leave outputs out, and then their columns are absent. Only outputs the session's
plugins produce have columns (a session without face tracking has no head columns). Timing
columns are always there. Read columns by name, never by position.

- Timing: `frame_number`, `source_position`, `hw_timestamp` (camera clock, s), `host_time` (host
  clock when the frames arrived, s), `latency` (arrival to published, s), `settings_version`.
- Per eye (`left_…`, `right_…`): `status`, `quality`, `pupil_x`, `pupil_y` (area centroid,
  full-sensor pixels, y down), `pupil_area` (px²), `pupil_diameter` (equivalent diameter, px),
  glints, `iris_x`, `iris_y`, `iris_radius`, `eyelid_upper`, `eyelid_lower` (lid y at the pupil's
  column), `eye_opening` (these from face tracking for now), `roi_x0`, `roi_y0` … `roi_x3`,
  `roi_y3` (the eye's region as four corners, the top-left, top-right, bottom-right and
  bottom-left of the eye image, when a face stage gives it; `NaN` otherwise), and columns measured from v3 on
  (torsion, quaternion, gaze vector, gaze on screen), written when a plugin produces them;
  `fick_h`, `fick_v` with a gaze calibration (`NaN` until it has run).
- Head: `head_status`, `head_yaw`, `head_pitch`, `head_roll` (degrees, relative to facing the
  camera), `head_x`, `head_y`, `head_z` (mm, the nose tip from the camera), with face tracking.

Reading:

```matlab
T = readtable('session_samples.tsv', 'FileType', 'text', 'Delimiter', '\t');
```

```python
import pandas as pd
T = pd.read_csv('session_samples.tsv', sep='\t')
```

## Events: `_events.tsv`

`host_time`, `frame_number` (the latest frame number when the event happened), `source` (`ui`,
`remote`, `settings`, `command`, `core`…), `message`. Settings edits appear as
`edit started <path>` and `edit finished <path> = <value>` (spec 13.4).

## Frame timing: `_frames.tsv`

One row per camera per recorded frame: `camera`, `frame_number`, `source_position`,
`hw_timestamp`, `host_time`, `roi_x`, `roi_y`, `width`, `height`. Gaps in `frame_number` are
frames the camera dropped.

## Pupil shapes: `_shapes.bin`

The radial shape r(θ) of the pupil (spec 10.2): radii at N equally spaced angles from the area
centroid, θ from +x toward +y, `NaN` where the edge wasn't seen.

```
header:  8 bytes  "OISHP001"
         uint32   version (1)
records: uint64   frame_number
         uint8    eye (0 left, 1 right)
         uint8    reserved
         uint16   N
         float32  radius[N]   (px)
```

Radius i is at angle θᵢ = 2π i / N. The edge point is (pupil_x + rᵢ cos θᵢ, pupil_y + rᵢ sin θᵢ),
using the sample's pupil centroid.

## Raw frames: `.oivid`

One file per camera. Each frame is compressed on its own with zstd (lossless), so the file can be
written fast enough at 1000 Hz, read from any frame, and read up to the last complete frame after
a crash. Conversion to FFV1/MKV (spec 15.4) comes later.

```
header (64 bytes):
  char[8]  "OIVID001"
  uint32   version (1)
  uint32   camera index
  uint32   maximum width
  uint32   maximum height
  uint32   role (0 eye, 1 scene, 2 retina, 3 other)
  uint32   compression (1 = zstd)
  …        zero padding to 64 bytes

each frame (68-byte header, then the pixels):
  uint32   magic "FRM1" (0x314D5246)
  uint64   frame_number
  float64  hw_timestamp (s)
  float64  host_timestamp (s)
  int64    source_position (-1 if live)
  int32    roi x, roi y, roi width, roi height
  int32    width, height
  uint32   compressed size (bytes)
  uint32   reserved
  bytes    zstd-compressed 8-bit grayscale pixels, width × height, rows top to bottom
```

To find a frame, read the 68-byte headers in order, skipping each frame's pixels. A last frame
whose pixels are cut short is ignored.

Python reader (needs the `zstandard` package):

```python
import struct, numpy as np, zstandard
def read_oivid(path):
    d = zstandard.ZstdDecompressor()
    with open(path, 'rb') as f:
        assert f.read(8) == b'OIVID001'
        f.seek(64)
        while True:
            h = f.read(68)
            if len(h) < 68: break
            magic, n, hw, host, pos, rx, ry, rw, rh, w, h_, size, _ = struct.unpack('<IQddqiiiiiiII', h)
            data = f.read(size)
            if len(data) < size: break
            img = np.frombuffer(d.decompress(data, max_output_size=w * h_), np.uint8).reshape(h_, w)
            yield n, hw, img
```
