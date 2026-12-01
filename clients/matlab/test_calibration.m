% Exercises a calibration whose targets a MATLAB program draws, against a running openiris2-serve (port as a variable):
%   matlab -batch "port=19010; run('test_calibration.m')"
% First the client's own calls, as clients/python/test_calibration.py does them; then psychtoolbox_calibration.m, the example,
% against the stand-ins for Psychtoolbox in test/fake_psychtoolbox (they draw nothing: real Psychtoolbox is not needed, and
% not tried).
here = fileparts(mfilename("fullpath"));
addpath(here);

% The conversion a program draws by: a target toward a corner sits higher than one straight above, 5.7 mm at (15, 15) and 600 mm.
[x, y] = OpenIris.fickToScreen(15, 15, 600);
assert(abs(x - 600 * tand(15)) < 1e-9, "x");
assert(abs(y - 600 * tand(15) / cosd(15)) < 1e-9, "y");
assert(abs(y - 600 * tand(15) - 5.7) < 0.05, "the corner is 5.7 mm higher");
[x, y] = OpenIris.fickToScreen(0, 0, 600);
assert(x == 0 && y == 0, "the center");
try
    OpenIris.fickToScreen(95, 0, 600);
    error("a target behind the subject should be refused");
catch e
    assert(e.identifier == "OpenIris:behind", e.message);
end

oi = OpenIris("127.0.0.1", port);
oi.call("profile.load", struct("name", "Basic synthetic eyes, 1000 Hz"));
oi.call("settings.set", struct("path", "source.cameras.synthetic.frame_rate", "value", 100));
oi.call("settings.set", struct("path", "calibration.gaze.eye_model.settle", "value", 0.3));
oi.call("settings.set", struct("path", "calibration.gaze.eye_model.collect", "value", 0.2));
oi.call("settings.set", struct("path", "calibration.first_settle", "value", 0.3));
oi.call("tracking.start");
pause(1);

% Not a way it knows: refused, nothing started.
try
    oi.call("calibration.start", struct("component", "oi.gaze.eye_model", "procedure", "grid", "shown_by", "the engine"));
    error("an unknown shown_by should be refused");
catch e
    assert(e.identifier == "OpenIris:refused" && contains(e.message, "shown_by"), e.message);
end
assert(~oi.call("calibration.status").active);

% Start it, take two targets, stop it: the end event says who ended it.
oi.startCalibration("oi.gaze.eye_model", "grid");
status = oi.call("calibration.status");
assert(status.active && status.shown_by == "program", "the status says a program shows the targets");
index = [];
at = zeros(0, 2);
t0 = tic;
while numel(index) < 2
    assert(toc(t0) < 30, "no targets came");
    ev = oi.nextCalibrationEvent(0.05);
    if isempty(ev), continue, end
    assert(ev.event == "target", "a target before any end");
    assert(ev.seen_by == "both" && ev.targets >= 9, "the grid's targets, for both eyes");
    index(end + 1) = ev.target; %#ok<SAGROW>
    at(end + 1, :) = ev.at; %#ok<SAGROW>
end
assert(isequal(index, [0 1]), "targets count from 0, in order");
assert(isequal(at(1, :), [0 0]), "the center first");
assert(any(at(2, :) ~= 0), "then another place");
oi.stopCalibration();
ev = [];
while isempty(ev) || ev.event ~= "end"
    assert(toc(t0) < 30, "no end came");
    ev = oi.nextCalibrationEvent(0.05);
end
assert(ev.ended == "stopped" && ~ev.ok, "a stopped run does not fit");
assert(~oi.call("calibration.status").active);
while ~isempty(oi.nextCalibrationEvent(0.2)), end    % nothing left over

% The example: psychtoolbox_calibration.m draws every target and returns the end. This connection hears the same events, so
% it knows the targets the run showed, and where the example drew them.
addpath(fullfile(here, "test", "fake_psychtoolbox"));
global FAKE_PTB %#ok<GVMIS>
FAKE_PTB = [];
widthMm = 520;
distanceMm = 600;
result = psychtoolbox_calibration("Port", port, "ScreenWidthMm", widthMm, "DistanceMm", distanceMm);
assert(result.event == "end" && result.ended == "done" && result.ok, "the example's run ended well");
assert(~isempty(result.models), "and fitted");
assert(~oi.call("calibration.status").active);

shown = zeros(0, 2);
count = 0;
while true
    ev = oi.nextCalibrationEvent(0.5);
    if isempty(ev), error("the end of the example's run was not heard"); end
    if ev.event == "end", break, end
    count = count + 1;
    assert(ev.target == count - 1, "every target, once, in order");
    shown(end + 1, :) = ev.at; %#ok<SAGROW>
end
assert(count >= 10 && isequal(shown(end, :), [0 0]), "the grid and the center again last");
rect = FAKE_PTB.rect;
pxPerMm = (rect(3) - rect(1)) / widthMm;
expected = zeros(0, 2);
for k = 1:size(shown, 1)
    [x, y] = OpenIris.fickToScreen(shown(k, 1), shown(k, 2), distanceMm);
    expected(end + 1, :) = [(rect(1) + rect(3)) / 2 + x * pxPerMm, (rect(2) + rect(4)) / 2 - y * pxPerMm]; %#ok<SAGROW>
end
[~, first] = unique(round(expected * 1e6), "rows", "stable");   % the center is shown twice, the same place
expected = expected(first, :);
dots = FAKE_PTB.dots;
[~, first] = unique(round(dots(:, 2:3) * 1e6), "rows", "stable");
drawn = dots(first, 2:3);
assert(isequal(size(drawn), size(expected)), "as many places drawn as shown: %d and %d", size(drawn, 1), size(expected, 1));
assert(max(abs(drawn - expected), [], "all") < 1e-6, "each target drawn where the engine's angles put it");
assert(size(dots, 1) > 2 * count, "each target was drawn on more than one frame");

oi.call("tracking.stop");
clear oi
disp("matlab calibration OK");
