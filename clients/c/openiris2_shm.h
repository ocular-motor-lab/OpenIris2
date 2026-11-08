/* OpenIris 2 shared-memory samples: a header-only C reader (C99 or C++).
 *
 * For stimulus programs on the same computer as OpenIris 2: microseconds from the tracker's live
 * thread to you, without the network.
 *
 *   oi2_shm shm;
 *   if (oi2_shm_open(&shm, "openiris2_samples") != 0) { ... OpenIris 2 isn't running ... }
 *   oi2_record r;
 *   if (oi2_shm_latest(&shm, &r)) printf("%llu %f %f\n", r.frame_number, r.eyes[0].x, r.eyes[0].y);
 *   oi2_shm_close(&shm);
 *
 * The layout matches src/remote/include/openiris/shm.hpp. Records are written by one writer; a
 * reader copies the newest record and checks it wasn't overwritten meanwhile.
 */
#ifndef OPENIRIS2_SHM_H
#define OPENIRIS2_SHM_H

#include <stdint.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#pragma pack(push, 1)
typedef struct {
  uint8_t tracked;   /* 0 or 1 */
  uint8_t status;    /* 0 not measured, 1 good, 2 no pupil, 3 blink, 4 out of ROI, 5 skipped, 6 failed */
  uint8_t reserved[2];
  float x, y;        /* pupil centroid, px, full-sensor image coordinates (y down); NaN if not measured */
  float diameter;    /* equivalent diameter, px */
  float quality;     /* 0..1 */
} oi2_eye;

typedef struct {
  uint64_t frame_number;
  int64_t source_position;
  double hw_timestamp;  /* camera clock, s */
  double host_time;     /* host clock when the frames arrived, s */
  double latency;       /* arrival to published, s */
  oi2_eye eyes[2];      /* left, right */
} oi2_record;

typedef struct {
  char magic[8];        /* "OISHM001" */
  uint32_t version;
  uint32_t record_size;
  uint32_t capacity;
  uint32_t reserved;
  uint64_t write_count; /* records written; the newest is write_count - 1 */
  uint64_t writer_pid;
  double clock_origin;  /* writer's steady clock at host_time 0: host_time + clock_origin is comparable across processes */
  uint8_t padding[16];
} oi2_header;
#pragma pack(pop)

typedef struct {
  const volatile oi2_header* header;
  const volatile oi2_record* records;
  void* base;
  size_t size;
#if defined(_WIN32)
  HANDLE handle;
#endif
} oi2_shm;

static uint64_t oi2_shm_count(const oi2_shm* s) {
#if defined(_MSC_VER)
  uint64_t n = s->header->write_count;
  _ReadBarrier();
  return n;
#else
  /* write_count sits at offset 24 of a page-aligned mapping: 8-byte aligned in practice. */
  const uint64_t* p = (const uint64_t*)__builtin_assume_aligned((const void*)((const char*)s->base + 24), 8);
  return __atomic_load_n(p, __ATOMIC_ACQUIRE);
#endif
}

/* Opens the channel. Returns 0 on success. */
static int oi2_shm_open(oi2_shm* s, const char* name) {
  memset(s, 0, sizeof *s);
#if defined(_WIN32)
  s->handle = OpenFileMappingA(FILE_MAP_READ, FALSE, name);
  if (!s->handle) return -1;
  s->base = MapViewOfFile(s->handle, FILE_MAP_READ, 0, 0, 0);
  if (!s->base) { CloseHandle(s->handle); return -1; }
#else
  char path[256];
  path[0] = '/';
  strncpy(path + 1, name, sizeof path - 2);
  path[sizeof path - 1] = 0;
  int fd = shm_open(path, O_RDONLY, 0);
  if (fd < 0) return -1;
  /* Map the header first to learn the size (macOS can't read() shared-memory objects). */
  void* hp = mmap(NULL, sizeof(oi2_header), PROT_READ, MAP_SHARED, fd, 0);
  if (hp == MAP_FAILED) { close(fd); return -1; }
  oi2_header h;
  memcpy(&h, hp, sizeof h);
  munmap(hp, sizeof(oi2_header));
  s->size = sizeof(oi2_header) + (size_t)h.capacity * h.record_size;
  s->base = mmap(NULL, s->size, PROT_READ, MAP_SHARED, fd, 0);
  close(fd);
  if (s->base == MAP_FAILED) { s->base = NULL; return -1; }
#endif
  s->header = (const volatile oi2_header*)s->base;
  s->records = (const volatile oi2_record*)((const char*)s->base + sizeof(oi2_header));
  if (memcmp((const char*)s->header->magic, "OISHM001", 8) != 0 || s->header->record_size != sizeof(oi2_record)) return -2;
  return 0;
}

/* Copies record i (counting from the first ever written). Returns 1, or 0 if not available. */
static int oi2_shm_get(const oi2_shm* s, uint64_t i, oi2_record* out) {
  const uint32_t cap = s->header->capacity;
  for (int attempt = 0; attempt < 8; ++attempt) {
    const uint64_t before = oi2_shm_count(s);
    if (i >= before || before - i >= cap) return 0;
    memcpy(out, (const void*)&s->records[i % cap], sizeof *out);
    const uint64_t after = oi2_shm_count(s);
    if (after - i < cap) return 1;
  }
  return 0;
}

/* Copies the newest record. Returns 1, or 0 if nothing was written yet. */
static int oi2_shm_latest(const oi2_shm* s, oi2_record* out) {
  for (int attempt = 0; attempt < 8; ++attempt) {
    const uint64_t n = oi2_shm_count(s);
    if (n == 0) return 0;
    if (oi2_shm_get(s, n - 1, out)) return 1;
  }
  return 0;
}

static void oi2_shm_close(oi2_shm* s) {
#if defined(_WIN32)
  if (s->base) UnmapViewOfFile(s->base);
  if (s->handle) CloseHandle(s->handle);
#else
  if (s->base) munmap(s->base, s->size);
#endif
  memset(s, 0, sizeof *s);
}

#ifdef __cplusplus
}
#endif

#endif /* OPENIRIS2_SHM_H */
