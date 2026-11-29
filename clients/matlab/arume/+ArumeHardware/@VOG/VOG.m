classdef VOG < handle
    % VOG: Arume's eye tracker interface (ArumeHardware.VOG), for OpenIris 2.
    %
    % Replaces +ArumeHardware/@VOG/VOG.m of Arume (github.com/ocular-motor-lab/Arume), which
    % called OpenIris's .NET client (OpenIrisRemoteClient.dll). The methods and what they
    % return are the same, so experiment designs and Arume's run loop don't change. It
    % talks to OpenIris 2 on this computer over JSON-RPC (clients/matlab/OpenIris.m).
    %
    % To use it: put clients/matlab (for OpenIris.m) on the MATLAB path, and this folder's
    % +ArumeHardware/@VOG in place of Arume's. The .dll isn't needed any more.
    %
    % Start OpenIris 2 and tracking before the experiment: Connect only connects (as before).

    properties
        eyeTracker      % the OpenIris connection ([] when not connected)
    end

    properties (Access = private)
        folder = ""     % the folder of the last recording (the status forgets it when it stops)
    end

    methods
        function result = Connect(this, ~, port)
            % Arume passes its graphics object first; the engine is on this computer.
            if nargin < 3 || isempty(port), port = 9010; end
            result = 0;
            try
                this.eyeTracker = OpenIris("127.0.0.1", port);
                this.eyeTracker.startSamples();
                result = 1;
            catch ex
                warning("ArumeHardware:VOG", "Could not connect to OpenIris 2 on port %d: %s", port, ex.message);
                this.eyeTracker = [];
            end
        end

        function result = IsRecording(this)
            status = this.eyeTracker.status();
            result = logical(status.recording);
        end

        function SetSessionName(this, sessionName)
            if ~isempty(this.eyeTracker)
                this.eyeTracker.call("settings.set", struct("path", "recording.session_name", "value", char(sessionName)));
            end
        end

        function StartRecording(this)
            if ~isempty(this.eyeTracker)
                this.eyeTracker.call("recording.start");
                this.folder = string(this.eyeTracker.status().recording_folder);
            end
        end

        function StopRecording(this)
            if ~isempty(this.eyeTracker)
                this.eyeTracker.call("recording.stop");
            end
        end

        function [frameNumber, time] = RecordEvent(this, message)
            % The event gets the time of the stimulus program's clock in front, as before.
            frameNumber = nan;
            time = nan;
            if ~isempty(this.eyeTracker)
                frameNumber = double(this.eyeTracker.event([num2str(GetSecs) ' ' char(message)]));
            end
        end

        function data = GetCurrentData(this, ~)
            % The newest sample, a struct named like the samples file's columns
            % (frame_number, left_pupil_center_x...); [] when there is none yet.
            data = [];
            if ~isempty(this.eyeTracker)
                try
                    data = this.eyeTracker.latestSample(0.1);
                catch
                end
            end
        end

        function files = DownloadFile(this, ~, ~)
            % The engine's recording is on this computer: the paths of its files, as
            % {samples, calibration, log}: the events RecordEvent made are marks in the log
            % (_events.tsv holds what steps find, saccades and blinks). Nothing is copied.
            files = {};
            if ~isempty(this.eyeTracker)
                folder = this.folder;
                if folder == "", return, end
                for suffix = ["_samples.tsv", "_calibration.json", "_log.jsonl"]
                    found = dir(fullfile(folder, "*" + suffix));
                    if isempty(found), error("ArumeHardware:VOG", "No %s in %s.", suffix, folder); end
                    files{end + 1} = fullfile(found(1).folder, found(1).name); %#ok<AGROW>
                end
            end
        end

        function calibrationSuccessful = Calibrate(~)
            calibrationSuccessful = 1;
        end

        function Disconnect(this)
            if ~isempty(this.eyeTracker)
                delete(this.eyeTracker);
                this.eyeTracker = [];
            end
        end
    end
end
