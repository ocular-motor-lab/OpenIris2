#include "openiris/steps.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>

namespace oi {

using Json = nlohmann::json;

const char* to_string(StepGroup group) {
  switch (group) {
    case StepGroup::Source: return "source";
    case StepGroup::FrameSet: return "frameset";
    case StepGroup::Eye: return "eye";
    case StepGroup::Calibration: return "calibration";
    case StepGroup::Analysis: return "analysis";
  }
  return "eye";
}

std::vector<StepSpec> steps_from_json(const Json& list, const std::string& what) {
  if (list.is_null()) return {};
  if (!list.is_array()) throw std::invalid_argument(what + " must be a list of steps");
  std::vector<StepSpec> out;
  std::set<std::string> ids;
  for (const auto& item : list) {
    StepSpec s;
    if (item.is_string()) {
      s.id = s.component = item.get<std::string>();
    } else if (item.is_object()) {
      const Json step = item.value("step", Json());
      const Json component = item.value("component", Json());
      if (!step.is_null() && !step.is_string()) throw std::invalid_argument(what + ": a step's \"step\" is its ID");
      if (!component.is_null() && !component.is_string()) throw std::invalid_argument(what + ": a step's \"component\" is a component's ID");
      s.id = step.is_string() ? step.get<std::string>() : component.is_string() ? component.get<std::string>() : std::string();
      s.component = component.is_string() ? component.get<std::string>() : s.id;
      const Json inputs = item.value("inputs", Json::object());
      if (!inputs.is_object()) throw std::invalid_argument(what + ": " + s.id + "'s inputs must be {output ID: step ID or null}");
      for (const auto& [id, from] : inputs.items()) {
        if (!from.is_string() && !from.is_null()) {
          throw std::invalid_argument(what + ": " + s.id + "'s input " + id + " must come from a step's ID, or null");
        }
      }
      s.inputs = inputs;
    } else {
      throw std::invalid_argument(what + ": each step is {\"step\": ID, …} or a component's ID, not " + item.dump());
    }
    if (s.id.empty() || s.component.empty()) throw std::invalid_argument(what + ": a step needs its ID or its component");
    if (!ids.insert(s.id).second) throw std::invalid_argument(what + ": two steps are called " + s.id);
    out.push_back(std::move(s));
  }
  return out;
}

Json step_json(const StepSpec& step) {
  Json j = {{"step", step.id}};
  if (step.component != step.id) j["component"] = step.component;
  if (step.inputs.is_object() && !step.inputs.empty()) j["inputs"] = step.inputs;
  return j;
}

Json steps_json(const std::vector<StepSpec>& steps) {
  Json out = Json::array();
  for (const auto& s : steps) out.push_back(step_json(s));
  return out;
}

std::string new_step_id(const std::string& component, const std::vector<std::string>& taken) {
  auto used = [&](const std::string& id) { return std::find(taken.begin(), taken.end(), id) != taken.end(); };
  if (!used(component)) return component;
  for (int n = 2;; ++n) {
    const std::string id = component + "-" + std::to_string(n);
    if (!used(id)) return id;
  }
}

int run_rank(StepGroup group, bool reads_ahead) {
  switch (group) {
    case StepGroup::Source: return 0;
    case StepGroup::FrameSet: return 1;
    case StepGroup::Eye: return reads_ahead ? 4 : 2;
    case StepGroup::Calibration: return 3;
    case StepGroup::Analysis: return 5;
  }
  return 5;
}

int run_rank(const StepNode& node) {
  return run_rank(node.group, node.declaration != nullptr && node.declaration->reads_ahead);
}

namespace {
/// A step of the live path (not one that reads ahead, nor analysis, which runs after the sample).
bool live_path(const StepNode& node) { return run_rank(node) <= 3; }
bool reads_ahead(const StepNode& node) { return run_rank(node) == 4; }
std::string refused(const std::string& me, const std::string& id, const std::string& from) {
  return me + " reads " + id + " from " + from +
         ", which reads ahead: its outputs come later, and a step of the live path can't wait for them";
}
}  // namespace

StepPlan plan_steps(const std::vector<StepNode>& nodes) {
  StepPlan plan;
  const std::size_t n = nodes.size();
  plan.from.resize(n);
  plan.inputs.assign(n, Json::object());
  auto provides = [&](std::size_t j, const OutputDef* def) {
    for (const auto& o : nodes[j].declaration->provides) {
      if (o.def->index == def->index) return true;
    }
    return false;
  };
  auto step_named = [&](const std::string& id) {
    for (std::size_t j = 0; j < n; ++j) {
      if (nodes[j].spec->id == id) return static_cast<int>(j);
    }
    return -1;
  };
  {
    std::set<std::string> ids;
    for (const auto& node : nodes) {
      if (!ids.insert(node.spec->id).second) plan.problems.push_back("two steps are called " + node.spec->id);
    }
  }

  // Connections (PLUGINS-SPEC 18.3): the one the profile gives, or the first step in the profile
  // that produces the input's ID, in the same list or one that runs before it.
  for (std::size_t i = 0; i < n; ++i) {
    const StepSpec& me = *nodes[i].spec;
    for (const auto& in : nodes[i].declaration->inputs) {
      const std::string& id = in.def->id;
      int from = -1;
      // A connection to a step that isn't there (removed, or another profile's) connects by the
      // rule again, as a removed step's readers do (PLUGINS-SPEC 18.3); so does one to the source
      // for what this source doesn't give (a headset's head pose, with synthetic eyes in its place):
      // the source is the hardware's, not the profile's.
      auto there = [&](const std::string& name) {
        const int j = step_named(name);
        return j >= 0 && (nodes[static_cast<std::size_t>(j)].group != StepGroup::Source ||
                          provides(static_cast<std::size_t>(j), in.def));
      };
      const bool given_here = me.inputs.is_object() && me.inputs.contains(id) &&
                              (me.inputs[id].is_null() || there(me.inputs[id].get<std::string>()));
      if (given_here) {
        const Json& given = me.inputs[id];
        if (given.is_null()) {
          plan.inputs[i][id] = nullptr;  // none, as chosen
        } else {
          const std::string name = given.get<std::string>();
          const int j = step_named(name);
          if (static_cast<std::size_t>(j) == i) {
            plan.problems.push_back(me.id + " reads " + id + " from itself");
          } else if (!provides(static_cast<std::size_t>(j), in.def)) {
            plan.problems.push_back(me.id + " reads " + id + " from " + name + ", which doesn't produce it");
          } else if (in.def->in_sample() && reads_ahead(nodes[static_cast<std::size_t>(j)]) && live_path(nodes[i])) {
            // A delay goes along connections (PLUGINS-SPEC 23.4): refused, not the live path delayed.
            plan.problems.push_back(refused(me.id, id, name));
            from = StepPlan::kRefused;
          } else if (!in.from_before() && run_rank(nodes[static_cast<std::size_t>(j)]) > run_rank(nodes[i])) {
            plan.problems.push_back(me.id + " reads " + id + " from " + name + ", a " +
                                    to_string(nodes[static_cast<std::size_t>(j)].group) + " step, which runs after it");
          } else {
            from = j;
          }
        }
      } else {
        // An input from earlier frames (a model, or a sample before) may come from any step, one
        // that runs after it too.
        for (std::size_t j = 0; j < n; ++j) {
          if (j != i && (in.from_before() || run_rank(nodes[j]) <= run_rank(nodes[i])) && provides(j, in.def)) {
            from = static_cast<int>(j);
            break;
          }
        }
        if (from < 0 && in.required && live_path(nodes[i])) {
          // Only a step that reads ahead gives it: the live path can't wait for it.
          for (std::size_t j = 0; j < n; ++j) {
            if (j != i && reads_ahead(nodes[j]) && provides(j, in.def)) {
              plan.problems.push_back(refused(me.id, id, nodes[j].spec->id));
              from = StepPlan::kRefused;
              break;
            }
          }
        }
      }
      plan.from[i].push_back(from);
      if (from >= 0) plan.inputs[i][id] = nodes[static_cast<std::size_t>(from)].spec->id;
      // A refused connection the profile gave stays, so it's seen and changed there.
      if (from == StepPlan::kRefused && given_here) plan.inputs[i][id] = me.inputs[id];
    }
  }

  // The order (PLUGINS-SPEC 18.4): each list in turn, the eye steps that read ahead after the
  // calibrations (23.3); in a list, a step after every step of the list it reads, and otherwise in
  // the profile's order.
  for (int g = 0; g <= 5; ++g) {
    std::vector<int> members;
    for (std::size_t i = 0; i < n; ++i) {
      if (run_rank(nodes[i]) == g) members.push_back(static_cast<int>(i));
    }
    std::vector<bool> placed(n, false);
    std::size_t left = members.size();
    while (left > 0) {
      int next = -1;
      for (int i : members) {
        if (placed[static_cast<std::size_t>(i)]) continue;
        bool ready = true;
        const auto& from = plan.from[static_cast<std::size_t>(i)];
        const auto& inputs = nodes[static_cast<std::size_t>(i)].declaration->inputs;
        for (std::size_t k = 0; k < from.size(); ++k) {
          const int j = from[k];
          if (k < inputs.size() && inputs[k].from_before()) continue;  // made before this frame: no order
          if (j >= 0 && run_rank(nodes[static_cast<std::size_t>(j)]) == g && !placed[static_cast<std::size_t>(j)]) ready = false;
        }
        if (ready) {
          next = i;
          break;
        }
      }
      if (next < 0) {
        std::string loop;
        for (int i : members) {
          if (!placed[static_cast<std::size_t>(i)]) loop += (loop.empty() ? "" : ", ") + nodes[static_cast<std::size_t>(i)].spec->id;
        }
        plan.problems.push_back("these steps read each other's outputs in a loop: " + loop);
        for (int i : members) {
          if (!placed[static_cast<std::size_t>(i)]) {
            plan.order.push_back(i);
            placed[static_cast<std::size_t>(i)] = true;
          }
        }
        break;
      }
      plan.order.push_back(next);
      placed[static_cast<std::size_t>(next)] = true;
      --left;
    }
  }
  return plan;
}

}  // namespace oi
