#include "openiris/commands.hpp"
#include "openiris/log.hpp"

#include <algorithm>

namespace oi {

CommandError::~CommandError() = default;

void CommandRegistry::add(CommandDesc desc) {
  std::lock_guard lock(mutex_);
  if (stable_.count(desc.name) != 0) desc.mark = Mark::Stable;  // replaced under a name already promised
  auto it = std::find_if(commands_.begin(), commands_.end(), [&](const auto& c) { return c.name == desc.name; });
  if (it != commands_.end()) {
    *it = std::move(desc);
  } else {
    commands_.push_back(std::move(desc));
  }
}

namespace {
thread_local const Caller* t_caller = nullptr;  // set while a command runs on this thread
const Caller kNoCaller{};
}  // namespace

const Caller& CommandRegistry::caller() { return t_caller ? *t_caller : kNoCaller; }

Json CommandRegistry::invoke(const std::string& name, const Json& params, const Caller& caller) {
  CommandDesc command;
  Logger logger;
  {
    std::lock_guard lock(mutex_);
    auto it = std::find_if(commands_.begin(), commands_.end(), [&](const auto& c) { return c.name == name; });
    if (it == commands_.end()) throw CommandError("unknown command " + name);
    command = *it;
    logger = logger_;
  }
  if (command.local_only && caller.client != 0) {
    const std::string why = name + " runs only on the engine's computer (playback and reprocessing are local only)";
    log_warning("command", name + " refused: " + why);
    throw CommandError(why);
  }
  State s = states_.state();
  if (!command.allowed.contains(s)) {
    const std::string why = name + " isn't allowed while " + to_string(s) + " (allowed: " + command.allowed.describe() + ")";
    log_warning("command", name + " refused: " + why);
    throw CommandError(why);
  }
  // Queries asked without parameters change nothing: not logged (an interface asks every frame).
  const bool just_asking = command.query && (params.is_null() || params.empty());
  if (logger && !just_asking) logger(name, params);
  // The caller, for the command (restored after: a command may run another).
  struct Scope {
    const Caller* saved;
    explicit Scope(const Caller* c) : saved(t_caller) { t_caller = c; }
    ~Scope() { t_caller = saved; }
  } scope(&caller);
  try {
    return command.run(params);
  } catch (const CommandError& e) {
    log_warning("command", name + " refused: " + e.what());  // usually the user's mistake, still worth seeing
    throw;
  } catch (const std::exception& e) {
    log_error("command", name + " failed: " + e.what());
    throw CommandError(name + " failed: " + e.what());
  }
}

bool CommandRegistry::is_query(const std::string& name) const {
  std::lock_guard lock(mutex_);
  auto it = std::find_if(commands_.begin(), commands_.end(), [&](const auto& c) { return c.name == name; });
  return it != commands_.end() && it->query;
}

namespace {
/// Throws for a name in `names` that no command has.
void require_commands(const char* what, const std::vector<CommandDesc>& commands, const std::vector<std::string>& names) {
  for (const auto& name : names) {
    const bool found = std::any_of(commands.begin(), commands.end(), [&](const auto& c) { return c.name == name; });
    if (!found) throw std::invalid_argument(std::string(what) + ": no command is called " + name);
  }
}
}  // namespace

void CommandRegistry::set_local_only(const std::vector<std::string>& names) {
  std::lock_guard lock(mutex_);
  require_commands("set_local_only", commands_, names);
  for (auto& c : commands_) {
    if (std::find(names.begin(), names.end(), c.name) != names.end()) c.local_only = true;
  }
}

void CommandRegistry::set_queries(const std::vector<std::string>& names) {
  std::lock_guard lock(mutex_);
  require_commands("set_queries", commands_, names);
  for (auto& c : commands_) {
    if (std::find(names.begin(), names.end(), c.name) != names.end()) c.query = true;
  }
}

void CommandRegistry::set_stable(const std::vector<std::string>& names) {
  std::lock_guard lock(mutex_);
  require_commands("set_stable", commands_, names);
  for (auto& c : commands_) {
    if (std::find(names.begin(), names.end(), c.name) != names.end()) c.mark = Mark::Stable;
  }
  stable_.insert(names.begin(), names.end());
}

bool CommandRegistry::available(const std::string& name) const {
  std::lock_guard lock(mutex_);
  auto it = std::find_if(commands_.begin(), commands_.end(), [&](const auto& c) { return c.name == name; });
  return it != commands_.end() && it->allowed.contains(states_.state());
}

std::vector<CommandDesc> CommandRegistry::list() const {
  std::lock_guard lock(mutex_);
  return commands_;
}

void CommandRegistry::set_logger(Logger logger) {
  std::lock_guard lock(mutex_);
  logger_ = std::move(logger);
}

}  // namespace oi
