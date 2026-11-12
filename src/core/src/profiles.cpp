#include "openiris/profiles.hpp"

#include <algorithm>

#include "openiris/plugin_loader.hpp"
#include "openiris/steps.hpp"

namespace oi {

std::vector<std::string> plugins_used(const nlohmann::json& profile) {
  std::vector<std::string> out;
  auto use = [&](const std::string& id) {
    const std::string p = plugin_giving(id);
    if (!p.empty() && p != "core" && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
  };
  if (profile.contains("source") && profile["source"].is_object()) use(profile["source"].value("type", ""));
  auto steps = [&](const nlohmann::json& list, const char* what) {
    try {
      for (const auto& s : steps_from_json(list, what)) use(s.plugin);
    } catch (const std::invalid_argument&) {
      // A list that isn't one: validate_profile() and loading say so.
    }
  };
  if (profile.contains("pipeline") && profile["pipeline"].is_object()) {
    for (const char* key : {"frameset", "eye"}) {
      if (profile["pipeline"].contains(key)) steps(profile["pipeline"][key], key);
    }
  }
  for (const char* key : {"calibration", "analysis"}) {
    if (profile.contains(key)) steps(profile[key], key);
  }
  return out;
}

std::vector<std::string> plugins_off_for(const nlohmann::json& profile) {
  std::vector<std::string> out;
  for (const auto& p : plugins_used(profile)) {
    if (!plugin_on(p)) out.push_back(p);
  }
  return out;
}

const std::vector<nlohmann::json>& built_in_profiles() {
  static const std::vector<nlohmann::json> profiles = {
      {
          {"openiris2_profile", 1},
          {"name", "Synthetic eyes, 1000 Hz"},
          {"description", "Two synthetic cameras with exact ground truth, at the headline rate."},
          {"source", {{"type", "synthetic"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          {"calibration", {"gaze.eye_model"}},
          // The rig is the synthetic eyes' own (PLUGINS-SPEC 8.9).
          {"settings", {{"source.synthetic.frame_rate", 1000.0}, {"source.synthetic.noise", 2.0}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Synthetic eyes, 250 Hz, noisy"},
          {"description", "A lower rate with strong sensor noise and large eye movements: a harder case."},
          {"source", {{"type", "synthetic"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          {"calibration", {"gaze.eye_model"}},
          {"settings",
           {{"source.synthetic.frame_rate", 250.0}, {"source.synthetic.noise", 8.0}, {"source.synthetic.motion", 2.0}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Rendered eyes, one camera per eye"},
          {"description",
           "A physical eye model (Le Grand's eye, iris, lids, lashes) seen through goggles under an infrared LED, "
           "ray traced, with exact ground truth: the pupil through the cornea, P1 to P4, torsion. A camera on each "
           "eye, 60 Hz. Torsion from the iris after Set torsion reference (Calibrate)."},
          {"source", {{"type", "rendered"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid", "torsion.iris"}}}},
          {"calibration", {"gaze.eye_model", "torsion.reference"}},
          // A 320 x 240 region on each eye: 4 times faster to render. The rig, and so where the
          // calibration starts, is the goggles' geometry, from the source (PLUGINS-SPEC 8.9).
          {"settings",
           {{"source.rendered.rig", "one per eye"}, {"source.rendered.frame_rate", 60.0},
            {"source.rendered.camera0.roi.x", 140}, {"source.rendered.camera0.roi.y", 150},
            {"source.rendered.camera0.roi.width", 320}, {"source.rendered.camera0.roi.height", 240},
            {"source.rendered.camera1.roi.x", 180}, {"source.rendered.camera1.roi.y", 150},
            {"source.rendered.camera1.roi.width", 320}, {"source.rendered.camera1.roi.height", 240}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Rendered eyes, one camera on one eye"},
          {"description",
           "The rendered eyes with a single camera, on the right eye: a monocular tracker. The left eye isn't "
           "tracked. 60 Hz."},
          {"source", {{"type", "rendered"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          {"calibration", {"gaze.eye_model"}},
          {"settings",
           {{"source.rendered.rig", "one eye"}, {"source.rendered.eye", "right"}, {"source.rendered.frame_rate", 60.0},
            {"source.rendered.camera0.roi.x", 180}, {"source.rendered.camera0.roi.y", 150},
            {"source.rendered.camera0.roi.width", 320}, {"source.rendered.camera0.roi.height", 240}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Rendered eyes, one camera for both eyes"},
          {"description",
           "The rendered eyes seen by one camera on the midline, 55 cm away and 15° below, as a remote tracker sees "
           "them: both eyes in one image, about 0.1 mm per pixel, the left eye on the right half. Each eye is tracked "
           "in its half. 60 Hz."},
          {"source", {{"type", "rendered"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          {"calibration", {"gaze.eye_model"}},
          // A 1280 x 480 sensor, a band 240 px tall across both eyes.
          {"settings",
           {{"source.rendered.rig", "both eyes"}, {"source.rendered.frame_rate", 60.0},
            {"source.rendered.width", 1280}, {"source.rendered.height", 480},
            {"source.rendered.camera0.roi.x", 0}, {"source.rendered.camera0.roi.y", 120},
            {"source.rendered.camera0.roi.width", 1280}, {"source.rendered.camera0.roi.height", 240},
            // At 0.1 mm per pixel the lashes are thick and dark (40 to 55 gray levels): below the
            // default threshold. The pupil is about 20.
            {"pipeline.pupil.threshold", 32.0}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Rendered eyes, three cameras per eye"},
          {"description",
           "The rendered eyes, each seen by three cameras through the goggles' mirror: the goggles' camera, one 20° "
           "temporal and one 20° nasal of it. Six cameras; each image is tracked on its own. 30 Hz."},
          {"source", {{"type", "rendered"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          // The calibration reads each eye's first camera, the goggles' (combining the views is to come).
          {"calibration", {"gaze.eye_model"}},
          {"settings",
           // The pupil's threshold below the iris on the side away from the light: seen 20° from the
           // side, that half of the iris is as dark as the default threshold (60; the pupil is 25, that
           // iris 59), and the pupil merged with it, 48 px off, in frames where the eye looks that way.
           {{"pipeline.pupil.threshold", 40.0},
            {"source.rendered.rig", "three per eye"}, {"source.rendered.frame_rate", 30.0},
            {"source.rendered.camera0.roi.x", 140}, {"source.rendered.camera0.roi.y", 150},
            {"source.rendered.camera0.roi.width", 320}, {"source.rendered.camera0.roi.height", 240},
            {"source.rendered.camera1.roi.x", 140}, {"source.rendered.camera1.roi.y", 150},
            {"source.rendered.camera1.roi.width", 320}, {"source.rendered.camera1.roi.height", 240},
            {"source.rendered.camera2.roi.x", 140}, {"source.rendered.camera2.roi.y", 150},
            {"source.rendered.camera2.roi.width", 320}, {"source.rendered.camera2.roi.height", 240},
            {"source.rendered.camera3.roi.x", 180}, {"source.rendered.camera3.roi.y", 150},
            {"source.rendered.camera3.roi.width", 320}, {"source.rendered.camera3.roi.height", 240},
            {"source.rendered.camera4.roi.x", 180}, {"source.rendered.camera4.roi.y", 150},
            {"source.rendered.camera4.roi.width", 320}, {"source.rendered.camera4.roi.height", 240},
            {"source.rendered.camera5.roi.x", 180}, {"source.rendered.camera5.roi.y", 150},
            {"source.rendered.camera5.roi.width", 320}, {"source.rendered.camera5.roi.height", 240}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Rendered eyes, DPI"},
          {"description",
           "The DPI pipeline on ray-traced eyes: the DPI camera's geometry (straight ahead, high magnification, one "
           "infrared LED), so P1 and P4 come from the cornea and the back of the lens as in a real eye, with exact "
           "ground truth. Try dual Purkinje tracking with no DPI rig. 100 Hz on a 432 x 336 region per eye."},
          {"source", {{"type", "rendered"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.p1", "pupil.hull", "dpi.p4"}}}},
          // P4 − P1 to degrees, like the other DPI profiles.
          {"calibration", {"gaze.dpi"}},
          {"settings",
           {{"source.rendered.setup", "dpi"}, {"source.rendered.lights", "one"}, {"source.rendered.frame_rate", 100.0},
            // The pupil (about 190 px across at 39 px/mm) fits in this region wherever it moves, at ±8° too
            // (for a calibration's targets).
            {"source.rendered.camera0.roi.x", 116}, {"source.rendered.camera0.roi.y", 64},
            {"source.rendered.camera0.roi.width", 432}, {"source.rendered.camera0.roi.height", 336},
            {"source.rendered.camera1.roi.x", 116}, {"source.rendered.camera1.roi.y", 64},
            {"source.rendered.camera1.roi.width", 432}, {"source.rendered.camera1.roi.height", 336},
            // Half the default exposure, as a DPI rig has it: only P1 saturates. P4 peaks at about 150
            // gray levels (below the P1 threshold), the iris is about 55 and the pupil about 10.
            {"source.rendered.camera0.exposure", 0.4}, {"source.rendered.camera1.exposure", 0.4},
            {"pipeline.pupil.threshold", 30.0},
            // The DPI camera faces the eye at 0.0255 mm per pixel at the pupil (the source's rig): one
            // target places an average eye's map before a grid (PLUGINS-SPEC 8.8, 8.9).
            // P1 is about 8 px across and P4 about 5: less smoothing and smaller windows than Ryan's
            // defaults for a real rig. The search radius is just above the largest pupil (97 px), so the
            // lashes stay out of it. P3 is as bright as P4 here but wider (about 10 px): P4's maximum
            // width sets it aside. The P1 exclusion covers P1 and P2 (8 px from it).
            {"pipeline.dpi.blur", 1}, {"pipeline.glints.threshold", 240.0}, {"pipeline.dpi.search_radius", 110.0},
            {"pipeline.glints.p1.roi_radius", 15.0}, {"pipeline.glints.p1.min_diameter", 2.0},
            {"pipeline.dpi.p4.roi_radius", 10.0}, {"pipeline.dpi.p4.p1_exclusion", 20.0},
            {"pipeline.dpi.p4.max_diameter", 7.0}}},
          {"monitor", {{"panels", {"dpi/p4_p1", "size"}}}},
          {"adjust", {{"hide", {"pipeline.pupil.softness", "pipeline.pupil.max_radius"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Sample eye videos"},
          {"description",
           "Real eyes: the sample videos from the OpenIris repository, looping like live cameras (100 Hz)."},
          {"source", {{"type", "samples"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          {"calibration", {"gaze.eye_model"}},
          {"settings", nlohmann::json::object()},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Webcam (MediaPipe)"},
          {"description",
           "A webcam filming the face: face, eyes, irises and head pose (MediaPipe's networks). The iris "
           "stands in for the pupil. Much less precise than an infrared eye tracker."},
          {"source", {{"type", "webcam"}}},
          // The face, then each eye's image from it, then the iris in each (PLUGINS-SPEC 19.4).
          {"pipeline", {{"frameset", {"face.mediapipe", "eyes.mediapipe"}}, {"eye", {"iris.mediapipe"}}}},
          // A regression on the iris center (gaze.pupil) until the eye model reads the view's scale (a
          // webcam's changes with the distance) and the eye corners (PLUGINS-SPEC 8.5).
          {"calibration", {"head.reference", "gaze.pupil"}},
          {"settings", nlohmann::json::object()},
          {"monitor", {{"panels", {"horizontal", "vertical", "head"}}}},
          // Adjust shows the face and iris stages' settings, not the infrared pupil and glint thresholds.
          {"adjust",
           {{"add", {"pipeline.iris.mediapipe.blink_ratio", "pipeline.face.mediapipe.min_score",
                     "pipeline.face.mediapipe.field_of_view"}},
            {"hide", {"pipeline.pupil.threshold", "pipeline.pupil.softness", "pipeline.pupil.min_area",
                      "pipeline.pupil.max_radius", "pipeline.glints.threshold"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Webcam (SaccadeJS)"},
          {"description",
           "A webcam filming the face, with SaccadeJS's eye network (de Leeuw et al.): a picture of both eyes "
           "becomes 128 numbers, and a calibration on targets maps them to where the subject looks on the "
           "screen. No model of the eye: gaze on the screen, for this distance and head position."},
          {"source", {{"type", "webcam"}}},
          // The face, then one image of both eyes for the network: the eyes aren't split, so no eye steps.
          {"pipeline", {{"frameset", {"face.mediapipe", "eyes.saccadejs"}}, {"eye", nlohmann::json::array()}}},
          {"calibration", {"gaze.embedding"}},
          // Saccades read both eyes' gaze, which its calibration gives; blinks read each eye's pupil,
          // which this profile doesn't have.
          {"analysis", {"saccades.velocity"}},
          {"settings", nlohmann::json::object()},
          // Gaze on the screen first: what this profile is for, once calibrated (both eyes, mm).
          {"monitor", {{"panels", {"oi/gaze/conjugate_screen_point", "horizontal", "vertical", "head"}}}},
          {"adjust",
           {{"add", {"pipeline.face.mediapipe.min_score", "pipeline.face.mediapipe.field_of_view"}},
            {"hide", {"pipeline.pupil.threshold", "pipeline.pupil.softness", "pipeline.pupil.min_area",
                      "pipeline.pupil.max_radius", "pipeline.glints.threshold"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Video close-up (SAM)"},
          {"description",
           "A video of the eyes close up, in visible light (a phone, a clinical video), with no whole face: the iris "
           "in each eye's region with SAM 2.1, the head's movement from the skin around each eye, and rough angles "
           "from the iris in the head. Set each eye's region around the eye, and the rig (no mirror, the camera's "
           "distance). Slow: for processing files."},
          {"source", {{"type", "webcam"}}},
          // One camera, both eyes, a region each (eyes.left.*, eyes.right.*): no face to find them, so
          // the skin around each eye says where the head is.
          {"pipeline", {{"eye", {"iris.sam", "head.skin"}}}},
          {"calibration", {"gaze.iris"}},
          {"analysis", {"saccades.velocity", "blinks.status"}},
          {"settings", {{"cameras.0.sees", "both eyes"}}},
          {"monitor", {{"panels", {"horizontal", "vertical"}}}},
          {"adjust",
           {{"add", {"pipeline.iris.sam.runtime"}},
            {"hide", {"pipeline.pupil.threshold", "pipeline.pupil.softness", "pipeline.pupil.min_area",
                      "pipeline.pupil.max_radius", "pipeline.glints.threshold"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Video of the face (SAM)"},
          {"description",
           "A video of the whole face in visible light (a phone, a clinical video): the eyes found on the face "
           "(MediaPipe), the iris in each with SAM 2.1, and rough angles from the iris. Set the rig (no mirror, the "
           "camera's distance). Slow: for processing files."},
          {"source", {{"type", "webcam"}}},
          {"pipeline", {{"frameset", {"face.mediapipe", "eyes.mediapipe"}}, {"eye", {"iris.sam"}}}},
          {"calibration", {"gaze.iris", "head.reference"}},
          {"analysis", {"saccades.velocity", "blinks.status"}},
          {"settings", nlohmann::json::object()},
          {"monitor", {{"panels", {"horizontal", "vertical", "head"}}}},
          {"adjust",
           {{"add", {"pipeline.iris.sam.runtime", "pipeline.face.mediapipe.min_score"}},
            {"hide", {"pipeline.pupil.threshold", "pipeline.pupil.softness", "pipeline.pupil.min_area",
                      "pipeline.pupil.max_radius", "pipeline.glints.threshold"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "DPI rig"},
          {"description",
           "Dual Purkinje imaging, Ryan Ressmeyer's method (OpenIrisDPI): two Teledyne cameras at 500 Hz, one per eye. "
           "Pupil, P1, P4 and the DPI signal P4 − P1. Not yet checked on real DPI images."},
          {"source", {{"type", "spinnaker"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.p1", "pupil.hull", "dpi.p4"}}}},
          // P4 − P1 to degrees (PLUGINS-SPEC 8.6), 9 targets at ±8°.
          {"calibration", {"gaze.dpi"}},
          // Ryan's defaults (DPI-SPEC 5); the rest are the stages' own.
          {"settings",
           {{"source.spinnaker.frame_rate", 500.0}, {"pipeline.pupil.threshold", 30.0},
            {"pipeline.glints.threshold", 245.0}}},
          {"monitor", {{"panels", {"dpi/p4_p1", "size"}}}},
          // The first pupil pass declares these, but no DPI stage uses them.
          {"adjust", {{"hide", {"pipeline.pupil.softness", "pipeline.pupil.max_radius"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Synthetic eyes, DPI"},
          {"description",
           "The DPI pipeline on synthetic eyes that also show P4, at 500 Hz: try dual Purkinje tracking with no "
           "DPI camera. The eyes are small, so the settings are smaller than a real rig's."},
          {"source", {{"type", "synthetic"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.p1", "pupil.hull", "dpi.p4"}}}},
          {"calibration", {"gaze.dpi"}},
          // The synthetic glint (P1) is about 3 px across and P4 about 3 px, 25 px apart: smaller
          // windows, less smoothing and a lower P1 threshold than Ryan's defaults for a real rig.
          {"settings",
           {{"source.synthetic.frame_rate", 500.0}, {"source.synthetic.p4", true},
            {"pipeline.dpi.search_radius", 80.0}, {"pipeline.dpi.blur", 1}, {"pipeline.glints.threshold", 200.0},
            {"pipeline.glints.p1.roi_radius", 8.0}, {"pipeline.glints.p1.min_diameter", 1.0},
            {"pipeline.dpi.p4.roi_radius", 6.0}, {"pipeline.dpi.p4.p1_exclusion", 8.0}}},
          {"monitor", {{"panels", {"dpi/p4_p1", "size"}}}},
          {"adjust", {{"hide", {"pipeline.pupil.softness", "pipeline.pupil.max_radius"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Varjo headset"},
          {"description",
           "A Varjo headset's eye cameras (Windows, Varjo Base running), with the head's pose from the headset's own "
           "tracking for every frame, and Varjo's own gaze beside OpenIris's to compare (VARJO-SPEC). Set the head "
           "reference to read the head's angles from a rest posture. Not yet checked on a headset."},
          {"source", {{"type", "varjo"}}},
          // The head and Varjo's gaze come from the source itself (VARJO-SPEC 10): no whole-frame steps.
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          {"calibration", {"gaze.eye_model", "head.reference"}},
          {"settings", {{"source.varjo.input", "headset"}}},
          {"monitor", {{"panels", {"horizontal", "vertical", "head"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Varjo headset (simulated)"},
          {"description",
           "The Varjo headset's profile on a simulated headset, on any computer: synthetic eyes at 200 Hz, a head "
           "that turns and moves, Varjo's gaze, all with known truth. Calibrate, set the head reference, and watch "
           "gaze stay relative to the head while it moves."},
          {"source", {{"type", "varjo"}}},
          // The head and Varjo's gaze come from the source itself (VARJO-SPEC 10): no whole-frame steps.
          {"pipeline", {{"eye", {"pupil.centroid.approx", "glints.blob", "pupil.centroid"}}}},
          {"calibration", {"gaze.eye_model", "head.reference"}},
          {"settings", {{"source.varjo.input", "simulated"}}},
          {"monitor", {{"panels", {"horizontal", "vertical", "head"}}}},
      },
      {
          {"openiris2_profile", 1},
          {"name", "Latency test"},
          {"description",
           "Pupil only, no filtering (spec 17.2). In milestone 1 with synthetic eyes; with a camera from milestone 2."},
          {"source", {{"type", "synthetic"}}},
          {"pipeline", {{"eye", {"pupil.centroid.approx", "pupil.centroid"}}}},
          {"calibration", nlohmann::json::array()},
          // No gaze, so no saccades (they read it); and nothing beside the pupil, for the latency.
          {"analysis", nlohmann::json::array()},
          {"settings", {{"pipeline.pupil.angles", 16}, {"source.synthetic.glint", false}}},
      },
  };
  return profiles;
}

std::string profile_file_name(const std::string& name) {
  if (name.empty() || name.find_first_of("/\\:") != std::string::npos || name == "." || name == "..") return {};
  return name + ".json";
}

std::vector<std::string> validate_profile(const nlohmann::json& p) {
  std::vector<std::string> problems;
  if (!p.is_object()) return {"a profile must be a JSON object"};
  if (!p.contains("openiris2_profile")) problems.emplace_back("missing \"openiris2_profile\" (format version)");
  if (!p.contains("name") || !p["name"].is_string() || p["name"].get<std::string>().empty()) {
    problems.emplace_back("missing \"name\"");
  }
  if (p.contains("source")) {
    const auto& s = p["source"];
    const std::string type = s.value("type", "");
    if (type == "video") {
      if (!s.contains("files") || !s["files"].is_array() || s["files"].empty()) problems.emplace_back("video source needs \"files\"");
    } else if (type == "recording") {
      if (!s.contains("folder") || !s["folder"].is_string()) problems.emplace_back("recording source needs \"folder\"");
    } else if (type != "synthetic" && type != "rendered" && type != "webcam" && type != "samples" && type != "spinnaker" &&
               type != "varjo") {
      problems.push_back("unknown source type \"" + type + "\"");
    }
  }
  if (p.contains("pipeline")) {
    const auto& pl = p["pipeline"];
    if (!pl.is_object()) {
      problems.emplace_back("\"pipeline\" must be an object");
    } else {
      // Two lists of steps (PLUGINS-SPEC 18): each a step object or a plugin's ID.
      for (const auto& [key, list] : pl.items()) {
        if (key != "frameset" && key != "eye") {
          problems.push_back("\"pipeline\": \"" + key + "\" isn't a list of steps (frameset or eye; there are no slots)");
          continue;
        }
        const bool ok = list.is_array() && std::all_of(list.begin(), list.end(), [](const auto& x) {
                          return x.is_string() || (x.is_object() && (x.contains("step") || x.contains("plugin")));
                        });
        if (!ok) problems.push_back("\"pipeline\": \"" + key + "\" must be a list of steps");
      }
    }
  }
  if (p.contains("settings") && !p["settings"].is_object()) problems.emplace_back("\"settings\" must be an object");
  if (p.contains("analysis") && !p["analysis"].is_array()) problems.emplace_back("\"analysis\" must be a list");
  if (p.contains("calibration") && !p["calibration"].is_array()) problems.emplace_back("\"calibration\" must be a list");
  if (p.contains("record") && (!p["record"].is_object() || (p["record"].contains("outputs") && !p["record"]["outputs"].is_array()))) {
    problems.emplace_back("\"record\" must be an object with an \"outputs\" list");
  }
  auto string_list = [](const nlohmann::json& j) {
    return j.is_array() && std::all_of(j.begin(), j.end(), [](const auto& x) { return x.is_string(); });
  };
  if (p.contains("adjust")) {
    const auto& a = p["adjust"];
    if (!a.is_object() || (a.contains("add") && !string_list(a["add"])) || (a.contains("hide") && !string_list(a["hide"]))) {
      problems.emplace_back("\"adjust\" must be {\"add\": [paths], \"hide\": [paths]}");
    }
  }
  if (p.contains("monitor")) {
    const auto& m = p["monitor"];
    if (!m.is_object() || (m.contains("panels") && !string_list(m["panels"]))) {
      problems.emplace_back("\"monitor\" must be {\"panels\": [names]}");
    }
  }
  return problems;
}

}  // namespace oi
