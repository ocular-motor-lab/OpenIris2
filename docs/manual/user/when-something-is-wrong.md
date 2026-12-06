# When something goes wrong

What the app shows when a session does not go as planned, what it means and what to do. A message that stays in the
status bar is also in the log: ☰ menu, *Log…*.

## Before tracking

| You see | It means | You do |
|---|---|---|
| **Start** is grey, tooltip *Can't start: … isn't available* | A step of the profile comes from a plugin that is off or missing | *Settings, Data pipeline*: replace or remove the step, or turn the plugin on in *Settings, Plugins* ([data pipeline](data-pipeline.md)) |
| Red toast and back to Setup when you press **Start** | The source did not start: a camera not found, or held by another program | Check the cable; quit the other program. The toast has the engine's words |
| *camera access is denied for the app running OpenIris 2…* | You answered No to macOS's camera question (the first **Start** waits for your answer) | Allow it in System Settings, Privacy & Security, Camera, and press **Start** again |
| **Record** is grey, tooltip *Start tracking first, then record* | Recording needs tracking | Press **Start** |
| **Calibrate** is grey | Not tracking, recording, or the profile has no calibration with targets (the tooltip says which), or the cameras are not calibrated | [Calibrate](calibrate.md) |
| The profile list says *(needs …)* beside a profile | A plugin it uses is off | Choose it and answer *Turn on and load*, or *Settings, Plugins*: turn it on |

## While tracking and recording

| You see | It means | You do |
|---|---|---|
| *No frames for N s* (red) | A camera stopped sending; tracking resumes when frames return | Cable, camera power, USB port |
| *Lost: N* | Frames the program never received, tracked or saved. The cause is named: recording behind, the cameras, no free frame, unpaired | Red and rising: stop, fix the cause (a faster disk; fewer programs), and record again |
| *Live: skipping N%* (amber) | Live tracking fell behind by more than the *live lag* setting and skipped frames to catch up; they were still recorded | The recording is whole, and the frames can be tracked afterwards. Close other programs |
| *Recording falling behind*, *Videos not saved*, *Not recorded: N* | The disk is slower than the cameras | Record to an internal SSD; a USB or network drive may not keep up |
| *Latency 99.9%* amber or red | The slowest samples took longer than the target of 2 ms | Close other programs; for gaze-contingent work, ask whoever set up the profile |
| A *Pupil not found* label on an eye | The tracker cannot find that pupil (a blink, a closed lid, a threshold that is wrong) | Ask the participant to open the eye; if it stays, the *Eyes* tab's *Pupil threshold* may need changing |
| *Head moved N mm* or *Cameras slipped N mm* | The head or the camera is not where it was when you calibrated | Calibrate again ([calibrate](calibrate.md)) |
| Pressing **Record** shows *a calibration is running* | You asked to record during a calibration | Let it finish, or stop it with Esc |
| *recording stopped: the disk is nearly full* (red) | The program closed the files before they could be damaged; tracking goes on | Free space or set another folder (`recording.folder`), then record again |
| *Error · see the log* (red) | The engine reported an error | ☰ menu, *Log…*; send it to whoever supports your setup |

## Closing the window while recording

The app does not warn you that a recording is running (only about unsaved profile changes). Files are written as the
recording goes, so a crash costs at most the last moments; but press **Stop recording** first.
