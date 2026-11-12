# A recording for the tests, in OMLab Mobile's format

`omlab_demo_2026-11-11_120000/` was made for the tests (no face in it), as OMLab Mobile 1.1 writes a
recording: the data file's header is the app's (91 columns), the messages are the Saccades and
Pursuit demos', the metadata has the app's keys.

- **ARKit's frames** k = 0 to 12 at 60 Hz from 1000 s, but k = 8 (as when ARKit misses a frame: no
  row, no picture): 12 data rows, then a row cut short (as when the app stops mid-write). Row r has
  LeftEyeX = -r, LeftEyeY = r / 2, RightEyeX = -(r + 1), RightEyeY = r / 2 + 1, eyeBlinkLeft =
  r / 100; the last row's eye angles are `nan`.
- **The video** `camera_TEST.mp4`: H.264 with B-frames, 96 × 64 stored, turned a quarter clockwise
  by its track (as an iPhone held upright stores it), time scale 600 as the phone's; 11 pictures,
  k = 5's dropped (its row stays). Each picture is gray 20 + 16 k (video's range) with a white 16 ×
  16 corner at the stored top left. Made with FFmpeg:

  ```
  ffmpeg -noautorotate -display_rotation -90 -f lavfi -i "color=c=gray:s=96x64:r=60:d=1" \
    -vf "geq=lum='20+16*N':cb=128:cr=128,drawbox=x=0:y=0:w=16:h=16:color=white:t=fill,select='lt(n\,13)*not(eq(n\,5)+eq(n\,8))'" \
    -fps_mode passthrough -c:v libx264 -profile:v high -pix_fmt yuv420p -crf 12 -bf 2 -video_track_timescale 600 camera_TEST.mp4
  ```
- **The messages:** a `screen` message (40 cm), a Saccades trial at (5°, -3°) (y down, as the app
  writes it) from 1000.049 s to 1000.099 s, a Pursuit trial from 1000.099 s (10° at 1 Hz, from its
  peak, to the right), and the experiment's end at 1000.17 s.
