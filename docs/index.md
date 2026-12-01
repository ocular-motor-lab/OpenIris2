---
hide:
  - navigation
  - toc
---

<div class="oi-hero" markdown>

<img class="oi-logo" src="images/logo.svg" alt="OpenIris logo">

<h1>OpenIris 2</h1>

<p class="oi-tagline">Open-source video eye tracking for research, from the
<a href="https://omlab.berkeley.edu/">Ocular Motor Lab</a> at UC Berkeley: any camera, any eye model,
any tracking and calibration pipeline.</p>

[Record a session](manual/user/record-a-session.md){ .md-button .md-button--primary }
[Set up a profile](manual/user/profiles.md){ .md-button }
[Read the data](manual/user/recording-folder.md){ .md-button }
[Script the engine](manual/user/script-the-engine.md){ .md-button }

</div>

<div class="oi-movie">
<video autoplay loop muted playsinline controls preload="auto" width="1280" height="800">
  <source src="manual/media/app-monitor.mp4" type="video/mp4">
  The OpenIris 2 app tracking both eyes of its demo video.
</video>
<p class="oi-caption">The app on its demo video as the head rolls: the iris pattern drawn on each eye turns with it, the
torsion trace oscillates like a sine wave under the horizontal and vertical traces, and the saccades are shaded.</p>
</div>

OpenIris 2 is a redesign of [OpenIris](https://omlab.berkeley.edu/OpenIris/) in C++. It is in
development (version 0.1) and has not had its first release. These pages are two guides for the people who use the
app, one for [recording sessions](manual/user/record-a-session.md) and one for
[setting up profiles](manual/user/profiles.md), and what a lab writes against and can rely on: the files of a
recording, the engine's commands, the clients, and which of them are promised not to change. Installing and the
plugin guide come with the release.

<div class="grid cards" markdown>

-   :material-camera-outline:{ .lg } **Any camera and light setup**

    ---

    Describe the rig, each camera's lens, mirror and place and each light, and see what every camera
    would see, reflections included, as you move them.

-   :material-eye-outline:{ .lg } **Any eye model**

    ---

    The eye is data: its size, cornea, lens and the rest, with typical values and how far a
    calibration may move them. Le Grand's schematic eye comes with it; a lab's own models can be added.

-   :material-graph-outline:{ .lg } **Any tracking and calibration pipeline**

    ---

    A pipeline is steps connected by what each reads and gives, drawn as a data flow. Choose the
    steps, set them, or add your own as plugins.

-   :material-speedometer:{ .lg } **Fast and accurate**

    ---

    On the reference machine (a MacBook Pro, M2 Pro), with two synthetic cameras at 1000 Hz, a sample
    is published a median 0.18 ms after its frame arrives (99.9th percentile 0.2 to 0.5 ms), and no
    frame is dropped while recording. Accuracy on real eyes is still to be quantified.

-   :material-tune-variant:{ .lg } **From a webcam to infrared**

    ---

    From machine-learning models on a webcam to plain infrared pupil tracking: the pipeline decides,
    not the program.

-   :material-video-outline:{ .lg } **Live or from video**

    ---

    Track live cameras or video files, and play back, seek and reprocess a recording with other steps
    or settings, as fast as the computer allows.

-   :material-puzzle-outline:{ .lg } **Every platform, and plugins**

    ---

    Built for Windows, macOS and Linux (Linux is not built yet). Cameras, steps, calibrations and
    analyses are components that plugins give.

-   :material-remote:{ .lg } **The interface apart from the engine**

    ---

    The engine runs without the app: inside another program, or as a server controlled by the app on
    another computer or by a script. Everything the app does is a command another program can send
    ([the commands](manual/reference/commands.md)), and the samples stream out as they are made.

-   :material-clock-outline:{ .lg } **Timed by the hardware's clocks**

    ---

    A sample is timed by the cameras' own clocks when the hardware gives them, not by when a frame
    happened to arrive. A recording keeps each camera's raw times
    ([the recording folder](manual/user/recording-folder.md)).

</div>

## Cite OpenIris

Until OpenIris 2 has a paper of its own, please cite the OpenIris paper:

Roksana Sadeghi, Ryan Ressmeyer, Jacob Yates, and Jorge Otero-Millan. 2024. Open Iris - An Open
Source Framework for Video-Based Eye-Tracking Research and Development. In *Proceedings of the 2024
Symposium on Eye Tracking Research and Applications (ETRA '24)*. Article 17, 1–7.
[doi:10.1145/3649902.3653348](https://doi.org/10.1145/3649902.3653348)

## License

The program is licensed under the GNU AGPL, version 3 or later; the clients (Python, MATLAB, C and the
web client) under the MIT license; this documentation under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
