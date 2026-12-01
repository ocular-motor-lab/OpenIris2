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

[Get started](manual/user/get-started.md){ .md-button .md-button--primary }
[User manual](manual/user/README.md){ .md-button }
[Write a plugin](manual/sdk/README.md){ .md-button }
[Report a bug](https://github.com/ocular-motor-lab/OpenIris2/issues){ .md-button }

</div>

<div class="oi-movie">
<video autoplay loop muted playsinline controls preload="auto" width="1080" height="337">
  <source src="manual/media/home-eyes.mp4" type="video/mp4">
  The two eyes of the demo video, with what OpenIris 2 found drawn on each.
</video>
<p class="oi-caption">Both eyes of the demo video as the head rolls: the pupil, the eyelids and the iris pattern drawn on
each eye turn with the head, and the iris pattern's turn about the line of sight (the torsion) is measured as it goes.</p>
</div>

OpenIris 2 is a redesign of [OpenIris](https://omlab.berkeley.edu/OpenIris/) in C++. It is in
development (version 0.1) and has not had its first release. These pages are the
[user manual](manual/user/README.md): how to install it, a guide to
[recording sessions](manual/user/record-a-session.md), one to
[setting up profiles](manual/user/profiles.md), the files of a recording, the engine's commands and the
clients, and the start of the [SDK manual](manual/sdk/README.md).

<div class="oi-features" markdown>

<div class="oi-feature" markdown>

<p class="oi-feature-title" markdown>[Any camera and light setup](manual/user/rig-and-eye-model.md#the-rig)</p>

Describe the rig, each camera's lens, mirror and place and each light, and see what every camera
would see, reflections included, as you move them.

![The Rig view of the settings: the cameras, the lights and the screen in 3D, and each camera's place, angles and lens](manual/media/app-rig.png)

</div>

<div class="oi-feature" markdown>

<p class="oi-feature-title" markdown>[Any eye model](manual/user/rig-and-eye-model.md#the-eye-model)</p>

The eye is data: its size, cornea, lens and the rest, with typical values and how far a
calibration may move them. Le Grand's schematic eye comes with it; a lab's own models can be added.

![The Eye model view of the settings: the eye drawn from above with its axes, and its sizes with how far a calibration may move them](manual/media/app-eye-model.png)

</div>

<div class="oi-feature" markdown>

<p class="oi-feature-title" markdown>[Any tracking and calibration pipeline](manual/user/data-pipeline.md#the-diagram)</p>

A pipeline is steps connected by what each reads and gives, drawn as a data flow. Choose the
steps, set them, or add your own as plugins.

![The Data pipeline view of the settings: the tracking steps as boxes joined by what each reads and gives, and the settings of the step chosen](manual/media/app-pipeline.png)

</div>

</div>

<div class="oi-tiles" markdown>

<div class="oi-tile" markdown>

<div class="oi-icon" markdown>:material-speedometer:</div>

<p class="oi-tile-title" markdown>[Fast and accurate](manual/user/record-a-session.md#what-to-watch)</p>

On the reference machine (a MacBook Pro, M2 Pro), with two synthetic cameras at 1000 Hz, a sample
is published a median 0.18 ms after its frame arrives (99.9th percentile 0.2 to 0.5 ms), and no
frame is dropped while recording. Accuracy on real eyes is still to be quantified.

</div>

<div class="oi-tile" markdown>

![The list of profiles to choose from, among them webcam, infrared cameras and rendered eyes](manual/media/home-profiles.png)

<p class="oi-tile-title" markdown>[From a webcam to infrared](manual/user/profiles.md#camera-types)</p>

From machine-learning models on a webcam to plain infrared pupil tracking: the pipeline decides,
not the program.

</div>

<div class="oi-tile" markdown>

![The start screen: Start for live cameras, Play and Process for videos](manual/media/home-start.png)

<p class="oi-tile-title" markdown>[Live or from video](manual/user/recording-folder.md#reading-it-again)</p>

Track live cameras or video files, and play back, seek and reprocess a recording with other steps
or settings, as fast as the computer allows.

</div>

<div class="oi-tile" markdown>

![The Plugins view of the settings: the plugins and whether each is on](manual/media/home-plugins.png)

<p class="oi-tile-title" markdown>[Every platform, and plugins](manual/sdk/README.md)</p>

Built for Windows, macOS and Linux (Linux is not built yet). Cameras, steps, calibrations and
analyses are components that plugins give.

</div>

<div class="oi-tile" markdown>

<div class="oi-icon" markdown>:material-remote:</div>

<p class="oi-tile-title" markdown>[The interface apart from the engine](manual/user/script-the-engine.md)</p>

The engine runs without the app: inside another program, or as a server controlled by the app on
another computer or by a script. Everything the app does is a command another program can send
([the commands](manual/reference/commands.md)), and the samples stream out as they are made.

</div>

<div class="oi-tile" markdown>

<div class="oi-icon" markdown>:material-clock-outline:</div>

<p class="oi-tile-title" markdown>[Timed by the hardware's clocks](manual/user/recording-folder.md#units-axes-and-clocks)</p>

A sample is timed by the cameras' own clocks when the hardware gives them, not by when a frame
happened to arrive. A recording keeps each camera's raw times.

</div>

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
