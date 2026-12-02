// What plugins give, one kind per registry (PLUGINS-SPEC 17): sources, whole-frame stages, eye
// stages, calibrations, analysis. Each is stamped with who gave it ("core", or a plugin's name). A
// plugin turned off has what it gave taken out of every registry, and put back when it's turned on
// again (PLUGINS-SPEC 21.3), so the lists hold only what's on. Safe to use from any thread: the lists
// are read off the live path (choosing steps, describing components), as copies.
//
// A component (a source, a file reader, a stage, a calibration, an analysis) registers with its family
// and its method, and its registry composes its ID, `<who>.<family>.<method>` (PLUGINS-SPEC 25.2,
// families.hpp): no component says its own. The other things registered (profiles) have a name.
#pragma once

#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "openiris/families.hpp"
#include "openiris/plugin_loader.hpp"

namespace oi {

/// What a registry's entries are found by: a component's ID, else a name.
template <class Info>
[[nodiscard]] const std::string& key_of(const Info& info) {
  if constexpr (requires { info.id; }) {
    return info.id;
  } else {
    return info.name;
  }
}

template <class Info>
class Registry {
 public:
  /// Adds one, stamped with the plugin registering now; replaces one of the same name.
  void add(Info info) {
    const std::string plugin = registering_plugin();
    std::lock_guard lock(mutex_);
    put_locked(std::move(info), plugin);
  }
  /// Every one, in the order added.
  [[nodiscard]] std::vector<Info> all() const {
    std::lock_guard lock(mutex_);
    return items_;
  }
  /// The one of that name or ID, if it's here.
  [[nodiscard]] std::optional<Info> find(const std::string& key) const {
    std::lock_guard lock(mutex_);
    for (const auto& i : items_) {
      if (key_of(i) == key) return i;
    }
    return std::nullopt;
  }
  /// Who gave it: "core", or a plugin's name; empty if nothing of that name or ID was ever registered.
  /// Still known for one taken out (its plugin turned off).
  [[nodiscard]] std::string plugin_of(const std::string& key) const {
    std::lock_guard lock(mutex_);
    const auto it = plugins_.find(key);
    return it == plugins_.end() ? std::string() : it->second;
  }
  /// Takes out what a plugin gave, in order (it was turned off).
  std::vector<Info> take_out(const std::string& plugin) {
    std::lock_guard lock(mutex_);
    std::vector<Info> out, kept;
    for (auto& i : items_) {
      const auto it = plugins_.find(key_of(i));
      (it != plugins_.end() && it->second == plugin ? out : kept).push_back(std::move(i));
    }
    items_ = std::move(kept);
    return out;
  }
  /// Puts back what take_out() took (the plugin was turned on again).
  void put_back(std::vector<Info> infos, const std::string& plugin) {
    std::lock_guard lock(mutex_);
    for (auto& i : infos) put_locked(std::move(i), plugin);
  }

 private:
  void put_locked(Info info, const std::string& plugin) {
    plugins_[key_of(info)] = plugin;
    for (auto& i : items_) {
      if (key_of(i) == key_of(info)) {
        i = std::move(info);
        return;
      }
    }
    items_.push_back(std::move(info));
  }

  mutable std::mutex mutex_;
  std::vector<Info> items_;
  std::map<std::string, std::string> plugins_;
};

/// What every component is told by the registry that makes it: its ID (PLUGINS-SPEC 25.2). The base of the kinds' base
/// classes (FrameSource, Stage, FrameSetStage, Calibration, Analysis); a concrete component derives from its kind's.
class Component {
 public:
  /// Its component's ID, "oi.pupil.centroid"; empty for one not made by its registry (a test's, made by hand) and not
  /// told one (ComponentRegistry::tell).
  [[nodiscard]] const std::string& id() const { return id_; }

 private:
  template <class Info>
  friend class ComponentRegistry;
  std::string id_;
};

/// The registry of a kind of component. Its Info has the family and the method a component registers with, the ID the
/// registry composes (`id`), `create`, and the kind's name and settings area (`kKind`, `kArea`: "eye_stage", "pipeline").
template <class Info>
class ComponentRegistry : public Registry<Info> {
 public:
  /// Adds one, its ID composed from the plugin registering now, its family and its method. Throws NameRefused when the name
  /// does not follow PLUGINS-SPEC 25.7 (register_component says what is checked): a module's registration then fails, and
  /// the loader takes out the components it had registered. A component made from nothing (a stage, a calibration, an
  /// analysis) is declared once here, on settings of its own, to check where they are; a source is made from a profile's
  /// source object, or from a file, so its settings are checked each time they are declared (declare_source_settings).
  void add(Info info) {
    const std::string plugin = registering_plugin();
    std::function<void(Declarations&)> declare;
    if constexpr (requires { info.create(); }) {
      declare = [&](Declarations& d) {
        if (auto made = info.create ? info.create() : nullptr) made->declare(d);
      };
    }
    info.id = register_component(Info::kKind, Info::kArea, plugin, info.family, info.method, declare);
    this->put_back({std::move(info)}, plugin);
  }
  /// A new one of that ID, made from `args` (none for a step; a source's are its profile's source object and the rig's
  /// count) and told its ID; nullptr if there is none.
  template <class... Args>
  [[nodiscard]] auto create(const std::string& id, Args&&... args) const {
    const auto info = this->find(id);
    auto made = info && info->create ? info->create(std::forward<Args>(args)...) : nullptr;
    if (made) made->id_ = id;
    return made;
  }
  /// Tells one made another way than by create() the ID it has: a source a file reader opened, or one a tool or a test
  /// made with parameters of its own. `id`: one this registry has; throws NameRefused for any other, so nothing is told
  /// an ID that no registration composed.
  void tell(Component& made, const std::string& id) const {
    if (!this->find(id)) throw NameRefused("no " + std::string(Info::kKind) + " is registered as \"" + id + "\": a component is told the ID its registry has");
    made.id_ = id;
  }
};

}  // namespace oi
