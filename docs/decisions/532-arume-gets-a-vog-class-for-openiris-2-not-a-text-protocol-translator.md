# D532. Arume gets a VOG class for OpenIris 2; there is no text-protocol translator

- **Date:** 2026-11-28
- **Who:** the PI (#84: *"the only one I really need is the one for matlab, something that could replace"* Arume's `VOG.m`; then *"kill all the old text protocols, we just need to replace this interface but for openiris2"*)
- **Spec:** [SPEC 21](../spec/SPEC.md#21-compatibility-and-code), [D507](507-engine-drops-the-old-text-protocol.md)
- **Status:** built (`clients/matlab/arume`)

D507 left a client-side translator of the old text commands as a backlog item, only if a lab needed it. The one lab script that mattered is [Arume](https://github.com/ocular-motor-lab/Arume)'s
`+ArumeHardware/@VOG/VOG.m`, and it never spoke the text protocol itself: it loaded OpenIris's .NET client (`OpenIrisRemoteClient.dll`) and called its methods. So the thing to replace is that
class, not the protocol.

- **No translator.** Nothing speaks `STARTRECORDING`, `GETDATA` and the rest, anywhere: not the engine (D507), not a client. #84 is closed by this.
- **`clients/matlab/arume/+ArumeHardware/@VOG/VOG.m`** is a drop-in for Arume's class, on `clients/matlab/OpenIris.m` (JSON-RPC and UDP): `Connect`, `IsRecording`, `SetSessionName`,
  `StartRecording`, `StopRecording`, `RecordEvent` (the frame number; time `NaN` as before), `GetCurrentData`, `DownloadFile`, `Calibrate` (always 1), `Disconnect`. Its test is
  `clients/matlab/arume/test_vog.m`.
- **`GetCurrentData`** returns the newest sample as a struct named like the samples file's columns, `[]` before the first. It has no `mx`/`my`: Arume's fixation check reads those only from the
  Eyelink class, and with OpenIris 1 it never found them either (the .NET object was not a struct), so it took the eyes as not found; the same now. The engine has no screen gaze to give.
- **`DownloadFile`** returns the paths in the engine's recording folder (the engine is on the same computer), `{samples.tsv, calibration.json, log.jsonl}`, copying nothing. The events `RecordEvent`
  makes are marks in the log; `_events.tsv` holds what the steps find. The class remembers the folder at `StartRecording`: `status` forgets it when the recording stops.
- **Not done:** Arume's own analysis (`VOGAnalysis`) reads the old OpenIris data file; reading the new recording is Arume's change, or a converter, and is not part of this.
