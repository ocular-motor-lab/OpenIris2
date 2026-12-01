# D561. The home page shows the two eyes, then the rig, the eye model and the pipeline large, then a picture for each other goal

- **Date:** 2026-11-30
- **Who:** the PI: "the gif is ok, but I did like a more minimalist version with the eyes side to side like you had. Then for the features or goals below, maybe thumbnails that take you somewhere, maybe like my email?"; "mostly I would love to show more prominently the rig, eye model and pipeline, they look good"
- **Spec:** [SPEC 19](../spec/SPEC.md#19-technology)
- **Follows:** [D556](556-the-app-saves-frames-and-the-home-page-shows-it-on-the-demo-video.md) (the movie), [D558](558-the-sites-front-page-and-menu-follow-openiris-get-started-user-manual-sdk-manual.md) (the front page)

## The decision

1. **The home page's movie is the two eyes side by side, and nothing else:** the app's *Eyes* tab on the demo video, cut to the two pictures, with the eyelids, the iris pattern and the pupil drawn on each, over the stretch where the head rolls (`home-eyes.mp4`, 8 s, made by `home-eyes.py`). The movie of the whole window with the traces (`app-monitor.mp4`) stays in the media, off the home page.
2. **The goals are pictures, and each leads to the page that explains it.** The first three, *any camera and light setup*, *any eye model* and *any tracking and calibration pipeline*, are large blocks the width of the page, each with the app's Settings window for it (the rig, the eye model, the data pipeline), as in the PI's email. The other six are tiles in a grid of three, each with a picture or, where the program has nothing to show yet, an icon. The title is the link, stretched over the whole block: clicking anywhere on it goes there (rig and eye model to *The rig and the eye model*, the pipeline to *The data pipeline*, fast to *What to watch*, webcam to *Camera types*, live or video to *Reading it again*, plugins to the SDK manual, the interface and the clocks to *Script the engine* and *Units, axes and clocks*).
3. **The settings' views are the five-camera rig's**, cut to the Settings window: the rig is a fan of cameras on a bar, and the pipeline has the 3D eye model. The stills that need nothing tracked (`app-setup`, `app-rig`, `app-eye-model`, `app-pipeline` and the home page's `home-start`, `home-profiles`, `home-plugins`) are made by their own recipe, `app-not-tracking.py`, so a busy computer does not stop them; the ones that need a quiet one (`app-screens.py`) are as they were.

## Said plainly

- The movie and the stills are **crops at fixed fractions of the app's window**, written in the recipes: a change of the app's layout shows up as a wrong crop.
- The stills are of the **built-in profiles**. The PI's email shows more (a rig with the camera previews in view, the DPI pipeline, a webcam on a face, the 1000 Hz latency of 0.3 ms): that is his own profile and window size, which the program does not carry; the camera previews are below the fold of this window.
- **Three of the six tiles have an icon, not a picture:** *fast and accurate* (a still of the Eyes tab at 1000 Hz needs a quiet computer to show its latency without warnings, and the computer was busy), *the interface apart from the engine* and *the clocks* (nothing of the app shows them).
- The stills of the app tracking in the guides (`app-eyes`, `app-cameras` and the others) still show warnings in their status bars, from a busy computer; they wait for the PI's thoughts on which to keep.

## Not decided

The picture for the three icon tiles; a larger window for the app's stills (a flag), so the camera previews are in view.
