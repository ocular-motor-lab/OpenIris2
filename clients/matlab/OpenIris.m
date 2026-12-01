classdef OpenIris < handle
    % OpenIris 2 client for MATLAB: control the tracker and receive samples (spec 14.2).
    %
    %   oi = OpenIris();                       % 127.0.0.1:9010
    %   oi.call("tracking.start");
    %   oi.call("recording.start", struct("name", "subject01"));
    %   oi.event("stimulus on");
    %   oi.startSamples();                     % UDP, one datagram per sample
    %   s = oi.latestSample();                 % the newest sample (gaze-contingent use)
    %   fprintf("%.2f %.2f\n", s.left_eye_angles_h, s.left_eye_angles_v);
    %   oi.stopSamples();
    %   oi.call("recording.stop");
    %   oi.call("tracking.stop");
    %   clear oi
    %
    % A calibration whose targets your program draws (Psychtoolbox, anything with a screen): OpenIris 2 leads, your
    % program draws each target where it is told and learns when the run ended (clients/matlab/psychtoolbox_calibration.m):
    %
    %   oi.startCalibration("oi.gaze.eye_model", "grid");
    %   while true
    %       ev = oi.nextCalibrationEvent();            % what has come; [] when nothing: never waits
    %       if ~isempty(ev) && ev.event == "end", break, end
    %       if ~isempty(ev), target = ev; end          % draw this one until the next comes
    %       [x, y] = OpenIris.fickToScreen(target.at(1), target.at(2), distanceMm);   % mm from the screen's center
    %       ...                                        % draw it, flip
    %   end
    %
    % Commands are the same as in the user interface: oi.commands() lists them.
    % A sample is a struct with the samples file's column names (frame_number, time,
    % left_pupil_center_status, left_pupil_center_x, left_eye_angles_h...); [] when not
    % measured. Streams carry the pupil's center and size, the eye's angles and the head's
    % angles, unless you name other outputs: oi.startSamples(0, ["oi/pupil/*", "oi/glints"]).
    % Needs MATLAB R2020b or later (tcpclient, udpport).

    properties (SetAccess = private)
        Notifications = {}   % events and samples received while waiting for replies
    end

    properties (Access = private)
        Tcp
        Udp = []
        NextId = 1
    end

    methods
        function obj = OpenIris(host, port, timeout)
            if nargin < 1, host = "127.0.0.1"; end
            if nargin < 2, port = 9010; end
            if nargin < 3, timeout = 10; end
            obj.Tcp = tcpclient(host, port, "Timeout", timeout);
            configureTerminator(obj.Tcp, "LF");
        end

        function result = call(obj, method, params)
            % Runs a command and returns its result. Errors if refused.
            if nargin < 3, params = struct(); end
            id = obj.NextId;
            obj.NextId = obj.NextId + 1;
            request = struct("jsonrpc", "2.0", "id", id, "method", method, "params", params);
            writeline(obj.Tcp, jsonencode(request));
            while true
                line = readline(obj.Tcp);
                if isempty(line)
                    error("OpenIris:timeout", "No reply to %s.", method);
                end
                reply = jsondecode(line);
                if isfield(reply, "id") && ~isempty(reply.id) && reply.id == id
                    if isfield(reply, "error")
                        error("OpenIris:refused", "%s (code %d)", reply.error.message, reply.error.code);
                    end
                    if isfield(reply, "result"), result = reply.result; else, result = []; end
                    return
                end
                obj.Notifications{end + 1} = reply;
            end
        end

        function frame = event(obj, message)
            % Adds an event to the recording, stamped with the current frame number.
            obj.call("event.add", struct("message", message, "source", "matlab"));
            s = obj.call("status");
            frame = s.live_processed;
        end

        function s = status(obj)
            s = obj.call("status");
        end

        function list = commands(obj)
            list = obj.call("remote.commands");
        end

        function ev = nextEvent(obj, timeout, source)
            % The next event the engine sent (a struct: source, message, time, data...), of the source given when there
            % is one (the others wait for their own call), or [] when none comes within timeout seconds (0, the default:
            % only what has come). Needs oi.call("remote.subscribe", struct("events", true)).
            if nargin < 2, timeout = 0; end
            if nargin < 3, source = ""; end
            t0 = tic;
            while true
                for i = 1:numel(obj.Notifications)
                    m = obj.Notifications{i};
                    if isfield(m, "method") && strcmp(m.method, "event") && (source == "" || strcmp(m.params.source, source))
                        obj.Notifications(i) = [];
                        ev = m.params;
                        return
                    end
                end
                if obj.Tcp.NumBytesAvailable > 0
                    obj.Notifications{end + 1} = jsondecode(readline(obj.Tcp));
                    continue
                end
                if toc(t0) >= timeout, ev = []; return, end
                pause(0.001);
            end
        end

        function startCalibration(obj, component, procedure, options)
            % Starts a calibration whose targets this program shows (calibration.start with shown_by "program"); options
            % are calibration.start's (a struct). OpenIris 2 leads: nextCalibrationEvent says which target to draw and
            % when the run ended; stopCalibration (or closing this connection) ends it without fitting.
            if nargin < 4, options = struct(); end
            obj.call("remote.subscribe", struct("events", true));   % before it starts: the first target may come before the reply
            options.component = char(component);
            options.procedure = char(procedure);
            options.shown_by = "program";
            obj.call("calibration.start", options);
        end

        function ev = nextCalibrationEvent(obj, timeout)
            % The next event of the calibration run, or [] when none comes within timeout seconds (0: only what has come).
            % A struct with the event's data and its time (the engine's set time): ev.event is "target" (ev.target counts
            % from 0, ev.targets, ev.at = [h v] Fick degrees, ev.seen_by "both", "left" or "right") or "end" (ev.ended
            % "done", "failed", "stopped" or "disconnected", ev.ok, ev.message, ev.models).
            if nargin < 2, timeout = 0; end
            t0 = tic;
            while true
                m = obj.nextEvent(max(0, timeout - toc(t0)), "calibration");
                if isempty(m), ev = []; return, end
                if isstruct(m.data) && isfield(m.data, "event")
                    ev = m.data;
                    ev.time = m.time;
                    if ev.event == "target", ev.at = ev.at(:).'; end
                    return
                end
            end
        end

        function stopCalibration(obj)
            % Ends the calibration run without fitting (nothing happens when none runs).
            obj.call("calibration.stop");
        end

        function startSamples(obj, localPort, outputs)
            % Starts a UDP stream of samples to this computer. outputs: the output IDs to send
            % (a string array, e.g. ["oi/eye/angles", "oi/pupil/*"]); omitted: the default set.
            if nargin < 2, localPort = 0; end
            obj.Udp = udpport("datagram", "IPV4", "LocalHost", "127.0.0.1", "LocalPort", localPort, "Timeout", 1);
            params = struct("host", "127.0.0.1", "port", obj.Udp.LocalPort);
            if nargin >= 3, params.outputs = cellstr(outputs); end
            obj.call("remote.udp", params);
        end

        function s = latestSample(obj, timeout)
            % The newest sample: reads everything queued and returns the last one.
            if nargin < 2, timeout = 1; end
            if isempty(obj.Udp), error("OpenIris:noStream", "Call startSamples first."); end
            t0 = tic;
            while obj.Udp.NumDatagramsAvailable == 0
                if toc(t0) > timeout, error("OpenIris:timeout", "No samples."); end
                pause(0.0005);
            end
            d = read(obj.Udp, obj.Udp.NumDatagramsAvailable, "uint8");
            s = jsondecode(char(d(end).Data));
        end

        function samples = nextSamples(obj, n, timeout)
            % The next n samples, in order (a struct array).
            if nargin < 3, timeout = 2; end
            samples = cell(1, n);
            t0 = tic;
            k = 0;
            while k < n
                if obj.Udp.NumDatagramsAvailable == 0
                    if toc(t0) > timeout, error("OpenIris:timeout", "No samples."); end
                    pause(0.0005);
                    continue
                end
                d = read(obj.Udp, min(n - k, obj.Udp.NumDatagramsAvailable), "uint8");
                for i = 1:numel(d)
                    k = k + 1;
                    samples{k} = jsondecode(char(d(i).Data));
                end
            end
            samples = [samples{:}];
        end

        function stopSamples(obj)
            if ~isempty(obj.Udp)
                try, obj.call("remote.udp", struct("enabled", false)); catch, end
                clear obj.Udp
                obj.Udp = [];
            end
        end

        function delete(obj)
            obj.stopSamples();
            clear obj.Tcp
        end
    end

    methods (Static)
        function [x, y] = fickToScreen(h, v, distance)
            % Where a target at Fick angles (h right, v up, degrees) is drawn on a flat screen square to straight ahead at
            % distance: where the line of sight from the point between the eyes meets it, x right and y up from the
            % screen's center, in the unit of distance (mm: rig.screen.distance). x = d tan h, y = d tan v / cos h: a target
            % toward a corner sits a little higher or lower than one straight above or below (5.7 mm at (15, 15) and 600 mm).
            forward = cosd(v) .* cosd(h);
            if any(~(forward > 1e-9)) || ~(distance > 0)
                error("OpenIris:behind", "A target at (%g, %g) degrees is not in front of the subject.", h, v);
            end
            x = distance .* cosd(v) .* sind(h) ./ forward;
            y = distance .* sind(v) ./ forward;
        end
    end
end
