classdef OpenIris < handle
    % OpenIris 2 client for MATLAB: control the tracker and receive samples (spec 14.2).
    %
    %   oi = OpenIris();                       % 127.0.0.1:9010
    %   oi.call("tracking.start");
    %   oi.call("recording.start", struct("name", "subject01"));
    %   oi.event("stimulus on");
    %   oi.startSamples();                     % UDP, one datagram per sample
    %   s = oi.latestSample();                 % the newest sample (gaze-contingent use)
    %   fprintf("%.2f %.2f\n", s.left_gaze_angles_h, s.left_gaze_angles_v);
    %   oi.stopSamples();
    %   oi.call("recording.stop");
    %   oi.call("tracking.stop");
    %   clear oi
    %
    % Commands are the same as in the user interface: oi.commands() lists them.
    % A sample is a struct with the samples file's column names (frame_number, hw_timestamp,
    % left_pupil_center_status, left_pupil_center_x, left_gaze_angles_h...); [] when not
    % measured. Streams carry the pupil's center and size, the gaze angles and the head's
    % orientation, unless you name other outputs: oi.startSamples(0, ["oi/pupil/*", "oi/glints/points"]).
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

        function startSamples(obj, localPort, outputs)
            % Starts a UDP stream of samples to this computer. outputs: the output IDs to send
            % (a string array, e.g. ["oi/gaze/angles", "oi/pupil/*"]); omitted: the default set.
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
end
