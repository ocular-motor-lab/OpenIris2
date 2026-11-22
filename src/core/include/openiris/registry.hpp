// What plugins give, one kind per registry (PLUGINS-SPEC 17): sources, whole-frame stages, eye
// stages, calibrations, analysis. Each component has a name and is stamped with who gave it ("core", or
// a plugin's name). A plugin turned off has its components taken out of every registry, and put back
// when it's turned on again (PLUGINS-SPEC 21.3), so the lists hold only what's on. Safe to use from
// any thread: the lists are read off the live path (choosing steps, describing components), as copies.
#pragma once

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "openiris/plugin_loader.hpp"

namespace oi {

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
  /// The one of that name, if it's here.
  [[nodiscard]] std::optional<Info> find(const std::string& name) const {
    std::lock_guard lock(mutex_);
    for (const auto& i : items_) {
      if (i.name == name) return i;
    }
    return std::nullopt;
  }
  /// Who gave it: "core", or a plugin's name; empty if nothing of that name was ever registered.
  /// Still known for a component taken out (its plugin turned off).
  [[nodiscard]] std::string plugin_of(const std::string& name) const {
    std::lock_guard lock(mutex_);
    const auto it = plugins_.find(name);
    return it == plugins_.end() ? std::string() : it->second;
  }
  /// Takes out what a plugin gave, in order (it was turned off).
  std::vector<Info> take_out(const std::string& plugin) {
    std::lock_guard lock(mutex_);
    std::vector<Info> out, kept;
    for (auto& i : items_) {
      const auto it = plugins_.find(i.name);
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
    plugins_[info.name] = plugin;
    for (auto& i : items_) {
      if (i.name == info.name) {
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

}  // namespace oi
