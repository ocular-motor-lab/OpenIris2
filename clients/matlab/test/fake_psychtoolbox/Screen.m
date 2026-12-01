function varargout = Screen(command, varargin)
% A stand-in for Psychtoolbox's Screen: only what clients/matlab/psychtoolbox_calibration.m uses, drawing nothing, keeping
% what was drawn in the global FAKE_PTB.
global FAKE_PTB
if isempty(FAKE_PTB), FAKE_PTB = struct("rect", [0 0 1920 1080], "frame", 0, "dots", zeros(0, 4)); end
switch lower(command)
    case "screens"
        varargout = {0};
    case "openwindow"
        FAKE_PTB.frame = 0;
        FAKE_PTB.dots = zeros(0, 4);
        varargout = {10, FAKE_PTB.rect};
    case "fillrect"
        varargout = {};
    case "drawdots"       % Screen('DrawDots', win, xy, size, color, center, type)
        xy = varargin{2};
        FAKE_PTB.dots(end + 1, :) = [FAKE_PTB.frame, xy(1), xy(2), varargin{3}];
        varargout = {};
    case "flip"
        pause(1 / 60);
        FAKE_PTB.frame = FAKE_PTB.frame + 1;
        varargout = {now * 86400};
    case "closeall"
        varargout = {};
    otherwise
        error("fake_psychtoolbox:unsupported", "Screen('%s') is not in the stand-in.", command);
end
end
