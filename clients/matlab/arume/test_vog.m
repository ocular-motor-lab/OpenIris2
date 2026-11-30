% Exercises Arume's VOG interface against a running openiris2-serve. Port as first argument:
%   matlab -batch "port=19010; cd('clients/matlab/arume'); run('test_vog.m')"
here = fileparts(mfilename("fullpath"));
addpath(fullfile(here, ".."), here);        % OpenIris.m, +ArumeHardware/@VOG
work = tempname; mkdir(work);
if isempty(which("GetSecs"))                % Psychtoolbox's clock, which Arume has
    fid = fopen(fullfile(work, "GetSecs.m"), "w");
    fprintf(fid, "function t = GetSecs()\n t = posixtime(datetime('now'));\nend\n");
    fclose(fid);
    addpath(work);
end

% Nothing listens on this port: Connect says so, as Arume expects (0), and the rest is a no-op.
lost = ArumeHardware.VOG();
warning("off", "ArumeHardware:VOG");
assert(lost.Connect([], port + 1) == 0, "Connect should fail with no engine");
warning("on", "ArumeHardware:VOG");
lost.StartRecording(); lost.SetSessionName("x"); lost.Disconnect();
assert(isempty(lost.GetCurrentData()));

vog = ArumeHardware.VOG();
assert(vog.Connect([], port) == 1, "Connect");
vog.eyeTracker.call("settings.set", struct("path", "recording.folder", "value", work));
vog.eyeTracker.call("settings.set", struct("path", "source.cameras.synthetic.frame_rate", "value", 500));
vog.eyeTracker.call("tracking.start");

vog.SetSessionName("arume_test");
assert(~vog.IsRecording(), "not recording yet");
vog.StartRecording();
assert(vog.IsRecording(), "recording");

[frame, time] = vog.RecordEvent("TRIAL_START [trial=1, condition=1]");
assert(isa(frame, "double") && isscalar(frame) && frame >= 0, "frame number");
assert(isnan(time));
pause(0.2);
data = vog.GetCurrentData();
assert(isstruct(data) && isfield(data, "frame_number") && isfield(data, "left_pupil_center_x"), "current data");
assert(data.left_pupil_center_status == "good", "left pupil");
assert(~isfield(data, "mx"), "no screen gaze: Arume treats the eyes as not found, as with OpenIris 1");
assert(vog.Calibrate() == 1);

vog.StopRecording();
assert(~vog.IsRecording());
files = vog.DownloadFile(work, "ignored.edf");
assert(numel(files) == 3, "three files");
for k = 1:3, assert(isfile(files{k}), files{k}); end
assert(endsWith(files{1}, "_samples.tsv") && endsWith(files{2}, "_calibration.json") && endsWith(files{3}, "_log.jsonl"));
assert(contains(files{1}, "arume_test"), "session name");
assert(contains(fileread(files{3}), "TRIAL_START [trial=1, condition=1]"), "the event is a mark in the log");

vog.eyeTracker.call("tracking.stop");
vog.Disconnect();
rmpath(work); rmdir(work, "s");
disp("matlab VOG OK");
