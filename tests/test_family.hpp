// The family the tests' own components register in (PLUGINS-SPEC 25.1). A test registers as the core does, so a component
// it adds as {"test", "probe", …} is `oi.test.probe`, and its settings are under `pipeline.test.probe.`.
#pragma once

#include "openiris/families.hpp"

namespace oi {

/// Declares the family `test`. As often as asked: the same record again is nothing new.
inline void declare_test_family() { FamilyRegistry::instance().declare({"test", "what the tests register", {}}); }

}  // namespace oi
