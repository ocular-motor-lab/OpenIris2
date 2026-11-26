#include "openiris/log.hpp"
#include <cstdio>
#include "openiris/queue.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <timeapi.h>
#elif defined(__APPLE__)
#include <pthread.h>
#include <sys/qos.h>
#else
#include <pthread.h>
#endif

namespace oi {

namespace {
thread_local char t_thread_name[32] = "main";
}

const char* current_thread_name() { return t_thread_name; }

void configure_current_thread(const std::string& name, ThreadPriority priority) {
  std::snprintf(t_thread_name, sizeof t_thread_name, "%s", name.c_str());
#if defined(_WIN32)
  std::wstring wide(name.begin(), name.end());
  SetThreadDescription(GetCurrentThread(), wide.c_str());
  // Windows runs higher priorities strictly first: "highest" threads that spin could starve
  // everything else on a machine with few cores. Above normal is enough to beat ordinary work.
  int p = THREAD_PRIORITY_NORMAL;
  if (priority == ThreadPriority::Highest) p = THREAD_PRIORITY_ABOVE_NORMAL;
  SetThreadPriority(GetCurrentThread(), p);
#elif defined(__APPLE__)
  pthread_setname_np(name.c_str());
  // macOS doesn't allow pinning threads to cores on Apple Silicon; quality-of-service classes
  // steer them to performance cores instead (spec 6.1).
  qos_class_t qos = QOS_CLASS_DEFAULT;
  if (priority == ThreadPriority::High) qos = QOS_CLASS_USER_INITIATED;
  if (priority == ThreadPriority::Highest) qos = QOS_CLASS_USER_INTERACTIVE;
  pthread_set_qos_class_self_np(qos, 0);
#else
  pthread_setname_np(pthread_self(), name.substr(0, 15).c_str());
  (void)priority;  // SCHED_FIFO needs privileges; left to a later version.
#endif
}

void request_fine_timer() {
#if defined(_WIN32)
  timeBeginPeriod(1);
#endif
}

void release_fine_timer() {
#if defined(_WIN32)
  timeEndPeriod(1);
#endif
}

}  // namespace oi
