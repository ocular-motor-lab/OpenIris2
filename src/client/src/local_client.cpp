#include "openiris/local_client.hpp"

#include <exception>
#include <stdexcept>
#include <utility>

namespace oi {

LocalClient::LocalClient(Engine& engine) : engine_(engine), worker_([this] { work(); }) {}

LocalClient::~LocalClient() {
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
    // No parameters ({} in C++ is JSON null) are an empty object, as over JSON-RPC.
    r.result = engine_.tracker().commands().invoke(command, params.is_null() ? Json::object() : params);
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
  auto fresh = std::make_shared<const Json>(engine_.tracker().commands().invoke(command));
  std::lock_guard lock(queries_mutex_);
  return queries_.emplace(command, std::move(fresh)).first->second;
}

TrackerStats LocalClient::status() { return engine_.tracker().stats(); }

void LocalClient::forget_queries() {
  std::lock_guard lock(queries_mutex_);
  queries_.clear();
}

void LocalClient::poll() {
  forget_queries();
  std::deque<std::pair<Done, Reply>> ready;
  {
    std::lock_guard lock(replies_mutex_);
    ready.swap(replies_);
  }
  for (auto& [done, reply] : ready) done(reply);
}

}  // namespace oi
