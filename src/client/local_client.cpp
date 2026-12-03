#include "openiris/local_client.hpp"

#include "openiris/clock.hpp"

#include <algorithm>
#include <exception>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace oi {

LocalClient::LocalClient(Engine& engine) : engine_(engine), worker_([this] { work(); }) {
  change_listener_ = engine_.tracker().on_change([this](const std::vector<std::string>& topics) {
    std::lock_guard lock(dirty_mutex_);
    dirty_.insert(topics.begin(), topics.end());
  });
}

LocalClient::~LocalClient() {
  engine_.tracker().remove_change_listener(change_listener_);
  {
    std::lock_guard lock(jobs_mutex_);
    quit_ = true;
    jobs_.clear();
  }
  jobs_cv_.notify_all();
  worker_.join();
}

Client::Reply LocalClient::invoke(const std::string& command, const Json& params) {
  Reply r;
  try {
    // No parameters ({} in C++ is JSON null) are an empty object, as over JSON-RPC. The caller is
    // the interface: its setting changes count as the interface's.
    r.result = engine_.tracker().commands().invoke(command, params.is_null() ? Json::object() : params,
                                                   Caller{ChangeOrigin::Ui, 0});
    r.ok = true;
  } catch (const std::exception& e) {
    r.error = e.what();
  }
  forget_queries();  // whatever the command changed shows from now on
  return r;
}

void LocalClient::run(std::string command, Json params, Done done) {
  {
    std::lock_guard lock(jobs_mutex_);
    jobs_.push_back({std::move(command), std::move(params), std::move(done)});
  }
  jobs_cv_.notify_one();
}

void LocalClient::work() {
  while (true) {
    Job job;
    {
      std::unique_lock lock(jobs_mutex_);
      jobs_cv_.wait(lock, [&] { return quit_ || !jobs_.empty(); });
      if (quit_) return;
      job = std::move(jobs_.front());
      jobs_.pop_front();
    }
    Reply reply = invoke(job.command, job.params);
    if (job.done) {
      std::lock_guard lock(replies_mutex_);
      replies_.emplace_back(std::move(job.done), std::move(reply));
    }
  }
}

Json LocalClient::call(const std::string& command, const Json& params) {
  Reply r = invoke(command, params);
  if (!r.ok) throw CommandError(r.error);
  return std::move(r.result);
}

bool LocalClient::available(const std::string& command) const { return engine_.tracker().commands().available(command); }

std::shared_ptr<const Json> LocalClient::query(const std::string& command) {
  {
    std::lock_guard lock(queries_mutex_);
    if (auto it = queries_.find(command); it != queries_.end()) return it->second;
  }
  if (!engine_.tracker().commands().is_query(command)) throw std::invalid_argument("not a query: " + command);
  // Fetched outside the lock: a query may take the tracker's locks.
  auto fresh = std::make_shared<const Json>(engine_.tracker().commands().invoke(command, Json::object(), Caller{ChangeOrigin::Ui, 0}));
  std::lock_guard lock(queries_mutex_);
  return queries_.emplace(command, std::move(fresh)).first->second;
}

TrackerStats LocalClient::status() { return engine_.tracker().stats(); }

void LocalClient::forget_queries() {
  std::lock_guard lock(queries_mutex_);
  queries_.clear();
  settings_.reset();
  profile_values_.reset();
}

void LocalClient::reply_later(Done done, Reply reply) {
  if (!done) return;
  std::lock_guard lock(replies_mutex_);
  replies_.emplace_back(std::move(done), std::move(reply));
}

std::shared_ptr<const SettingsView> LocalClient::settings() {
  Settings& s = engine_.tracker().settings();
  SettingsSnapshotPtr snap = s.snapshot();  // shared with the engine: nothing copied
  std::shared_ptr<const Json> profile;
  std::shared_ptr<const SettingsView::Index> index;
  {
    std::lock_guard lock(queries_mutex_);
    if (settings_ && settings_->snapshot() == snap) return settings_;
    profile = profile_values_;
    // The same declarations: the same index.
    if (settings_ && settings_->snapshot()->descriptors_ptr() == snap->descriptors_ptr()) index = settings_->index();
  }
  if (!profile) profile = std::make_shared<const Json>(engine_.tracker().profile_values());
  auto view = std::make_shared<const SettingsView>(std::move(snap), *profile, s.editing(), std::move(index));
  std::lock_guard lock(queries_mutex_);
  profile_values_ = profile;
  settings_ = view;
  return view;
}

void LocalClient::set(const std::string& path, const Value& value, Done done) {
  // Straight to the settings: a dragged slider sets a value every frame.
  const std::string err = engine_.tracker().settings().set(path, value, ChangeOrigin::Ui);
  reply_later(std::move(done), Reply{err.empty(), Json::object(), err});
}

void LocalClient::set_together(const std::vector<std::pair<std::string, Value>>& values, Done done) {
  const std::string err = engine_.tracker().settings().set(values, ChangeOrigin::Ui);
  reply_later(std::move(done), Reply{err.empty(), Json::object(), err});
}

void LocalClient::begin_edit(const std::string& path) {
  engine_.tracker().settings().begin_edit(path);
  std::lock_guard lock(queries_mutex_);
  settings_.reset();  // the paths being edited changed
}

void LocalClient::end_edit(const std::string& path) {
  engine_.tracker().settings().end_edit(path);
  std::lock_guard lock(queries_mutex_);
  settings_.reset();
}

void LocalClient::reset(const std::string& path, Done done) {
  reply_later(std::move(done), invoke("settings.reset", {{"path", path}}));
}

void LocalClient::declare(const ParamDesc& setting) { call("settings.declare", describe(setting)); }

// What is drawn: shared with the engine, nothing copied that the tracker doesn't copy already.
Display LocalClient::display() { return engine_.tracker().latest_display(); }
std::shared_ptr<const DebugImage> LocalClient::debug_image(int view, const std::string& step, const std::string& id) {
  return engine_.tracker().debug_image(view, step, id);
}

Traces LocalClient::trace_last(double seconds, std::size_t max_points) { return engine_.tracker().trace_last(seconds, max_points); }
Traces LocalClient::trace_between(double from, double until, std::size_t max_points) {
  return engine_.tracker().trace_between(from, until, max_points);
}
Traces LocalClient::trace_of_file(double before, double after, std::size_t max_points) {
  return engine_.tracker().trace_of_file(before, after, max_points);
}

std::vector<Event> LocalClient::recent_events() { return engine_.tracker().recent_events(); }

double LocalClient::now() { return oi::now(); }  // one process, one clock

void LocalClient::poll() {
  std::set<std::string> dirty;
  {
    std::lock_guard lock(dirty_mutex_);
    dirty.swap(dirty_);
  }
  {
    std::lock_guard lock(queries_mutex_);
    for (auto it = queries_.begin(); it != queries_.end();) {
      bool stale = is_volatile_query(it->first);
      for (const auto& topic : dirty) {
        const auto& qs = queries_for_topic(topic);
        stale = stale || std::find(qs.begin(), qs.end(), it->first) != qs.end();
      }
      it = stale ? queries_.erase(it) : std::next(it);
    }
    settings_.reset();  // the edits under way may have changed
    // What reset goes back to: the profile's values and the source's rig numbers.
    if (dirty.count("profile") != 0 || dirty.count("source") != 0 || dirty.count("steps") != 0) profile_values_.reset();
  }
  std::deque<std::pair<Done, Reply>> ready;
  {
    std::lock_guard lock(replies_mutex_);
    ready.swap(replies_);
  }
  for (auto& [done, reply] : ready) done(reply);
}

}  // namespace oi
