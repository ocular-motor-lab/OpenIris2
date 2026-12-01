# Stand-ins for Psychtoolbox

Five small functions (`Screen`, `KbCheck`, `KbName`, `HideCursor`, `ShowCursor`) that let `psychtoolbox_calibration.m` run where
Psychtoolbox is not installed, as the tests do. They draw nothing: `Screen` keeps what was asked in the global `FAKE_PTB`
(`dots`, one row for each dot drawn, with the frame it was drawn in; `rect`, the window) and `Flip` waits one frame at 60 Hz.
Never put this folder on the path of a computer with Psychtoolbox.
