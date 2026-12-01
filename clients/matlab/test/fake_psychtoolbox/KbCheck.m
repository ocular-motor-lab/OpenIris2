function [down, seconds, keys] = KbCheck(varargin)
% A stand-in for Psychtoolbox: no key is ever down.
down = false; seconds = now * 86400; keys = false(1, 256);
end
