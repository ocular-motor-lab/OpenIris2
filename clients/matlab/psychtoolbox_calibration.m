function result = psychtoolbox_calibration(varargin)
% PSYCHTOOLBOX_CALIBRATION  An OpenIris 2 calibration whose targets Psychtoolbox draws.
%
%   result = psychtoolbox_calibration()
%   result = psychtoolbox_calibration("Component", "oi.gaze.eye_model", "Procedure", "grid", "Screen", 1)
%
% OpenIris 2 leads: it picks the targets, their order and how long each stays, and tells this program, with an event for each
% target (where to draw it, in Fick degrees from straight ahead, and which eye sees it) and one for the end. This program only
% draws the target it was last told, starts the run, and learns when it is over. It does not time anything: the engine
% counts each target's settling and collecting from when it announces it.
%
% Needs OpenIris 2 running and tracking, a profile whose rig has this screen (rig.screen.distance, from the eyes, and
% rig.screen.width, both in mm: the targets are placed for them), Psychtoolbox, and clients/matlab on the path.
%
%   Name, value options
%   "Component", "Procedure"  what to run, as calibration.list names them ("oi.gaze.eye_model", "grid").
%   "Screen"                  the screen to draw on (default: the last).
%   "ScreenWidthMm", "DistanceMm"  this screen's width and its distance from the eyes: set in the rig first when given
%                             (default: the rig's own, which are what the engine placed the targets for).
%   "Host", "Port"            where OpenIris 2 is (127.0.0.1, 9010).
%
% Esc, or the operator's Stop in OpenIris 2, ends the run without fitting. So does this program failing or its connection
% closing: the engine stops the run and the calibration stays as it was. Returns the end event: ended ("done", "failed",
% "stopped", "disconnected"), ok, message, models.
%
% The screen behind the target is drawn at the level the engine's calibration.background says when it starts; a background
% that varies during each target (calibration.background_variation) is not followed here: calibration.status gives
% the level now. A stereo display (a haploscope) would draw each target only in the eye's buffer that target's seen_by names.

p = inputParser;
addParameter(p, "Component", "oi.gaze.eye_model");
addParameter(p, "Procedure", "grid");
addParameter(p, "Screen", max(Screen("Screens")));
addParameter(p, "ScreenWidthMm", 0);
addParameter(p, "DistanceMm", 0);
addParameter(p, "Host", "127.0.0.1");
addParameter(p, "Port", 9010);
parse(p, varargin{:});
o = p.Results;

oi = OpenIris(o.Host, o.Port);
guard = onCleanup(@() leave(oi));          % however this ends, the run does: the engine stops it without fitting

% Where the targets are drawn for: the rig's screen, which the engine placed them for. This program's display is what the rig
% should say, so a width or a distance given here is set there first.
if o.ScreenWidthMm > 0, oi.call("settings.set", struct("path", "rig.screen.width", "value", o.ScreenWidthMm)); end
if o.DistanceMm > 0, oi.call("settings.set", struct("path", "rig.screen.distance", "value", o.DistanceMm)); end
widthMm = oi.call("settings.get", struct("path", "rig.screen.width"));
distanceMm = oi.call("settings.get", struct("path", "rig.screen.distance"));
if ~(widthMm > 0)
    error("psychtoolbox_calibration:width", "The screen's width is not known: pass ""ScreenWidthMm"", or set rig.screen.width.");
end
level = oi.call("settings.get", struct("path", "calibration.background"));

[win, rect] = Screen("OpenWindow", o.Screen, round(255 * level));
HideCursor(win);
closeScreen = onCleanup(@() closeAll());
pxPerMm = (rect(3) - rect(1)) / widthMm;
centerPx = [(rect(1) + rect(3)) / 2, (rect(2) + rect(4)) / 2];
bright = level > 0.6;                       % the target contrasts with the background, as the app's does
discColor = 255 * ~bright;
dotColor = 255 * bright;
discPx = 2 * distanceMm * tand(0.4) * pxPerMm;   % a disc 0.4 degrees in radius with a dot 0.1 degrees in radius
dotPx = 2 * distanceMm * tand(0.1) * pxPerMm;

oi.startCalibration(o.Component, o.Procedure);
target = [];                               % the one to draw, until the next comes
ended = [];
while isempty(ended)
    ev = oi.nextCalibrationEvent(0);       % what has come since the last frame; never waits
    while ~isempty(ev)
        if ev.event == "target", target = ev; else, ended = ev; end
        ev = oi.nextCalibrationEvent(0);
    end
    if ~isempty(ended), break, end
    Screen("FillRect", win, round(255 * level));
    if ~isempty(target)
        [x, y] = OpenIris.fickToScreen(target.at(1), target.at(2), distanceMm);   % mm from the screen's center, y up
        xy = [centerPx(1) + x * pxPerMm; centerPx(2) - y * pxPerMm];
        Screen("DrawDots", win, xy, discPx, discColor, [], 2);
        Screen("DrawDots", win, xy, dotPx, dotColor, [], 2);
    end
    Screen("Flip", win);                   % one frame: the loop runs at the display's rate
    [down, ~, keys] = KbCheck;
    if down && keys(KbName("ESCAPE")), oi.stopCalibration(); end   % the end event follows
end
result = ended;
fprintf("Calibration %s: %s\n", ended.ended, ended.message);
end

function leave(oi)
% A run still going stops, and the connection closes.
try, oi.stopCalibration(); catch, end
delete(oi);
end

function closeAll()
Screen("CloseAll");
ShowCursor;
end
