// The family the tests' own components register in (PLUGINS-SPEC 25.1). A test registers as the core does, so a component
// it adds as {"test", "probe", …} is `oi.test.probe`, and its settings are under `pipeline.test.probe.`.
#pragma once

#include <memory>
#include <string>

#include "openiris/families.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/source.hpp"

namespace oi {

/// Declares the family `test`. As often as asked: the same record again is nothing new.
inline void declare_test_family() { FamilyRegistry::instance().declare({"test", "what the tests register", {}}); }

/// A source a test makes by hand, with its own parameters, told the ID of the registered source it is ("oi.cameras.synthetic"),
/// as the registry tells the ones it makes (PLUGINS-SPEC 25.6): its settings are under that ID's address.
template <class S>
std::unique_ptr<S> told(const std::string& id, std::unique_ptr<S> source) {
  load_plugins();  // the core's sources, and the plugins'
  SourceRegistry::instance().tell(*source, id);
  return source;
}
template <class S>
S& told(const std::string& id, S& source) {
  load_plugins();
  SourceRegistry::instance().tell(source, id);
  return source;
}

/// A source of a class of the test's own, registered as the core registers its own, so `oi.test.<method>`, and told so. It is
/// registered once, with nothing to make it from a profile: the test makes it.
template <class S>
std::unique_ptr<S> test_source(const std::string& method, std::unique_ptr<S> source) {
  load_plugins();
  declare_test_family();
  const std::string id = component_id("core", "test", method);
  if (!SourceRegistry::instance().find(id)) {
    SourceInfo info;
    info.family = "test";
    info.method = method;
    info.description = "A source of a test's own.";
    SourceRegistry::instance().add(std::move(info));
  }
  SourceRegistry::instance().tell(*source, id);
  return source;
}

}  // namespace oi
