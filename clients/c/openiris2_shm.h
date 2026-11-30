/* OpenIris 2 shared-memory samples: a header-only C reader (C99 or C++).
 *
 * For stimulus programs on the same computer as OpenIris 2: microseconds from the tracker's live
 * thread to you, without the network.
 *
 *   oi2_shm shm;
 *   if (oi2_shm_open(&shm, "openiris2_samples") != 0) { ... OpenIris 2 isn't running ... }
 *   int h = oi2_shm_field(&shm, "left_eye_angles_h");      // -1 if it isn't there
 *   double values[OI2_MAX_FIELDS];
 *   if (h >= 0 && oi2_shm_latest(&shm, values)) printf("%f\n", values[h]);
 *   oi2_shm_close(&shm);
 *
 * Version 2 (2026-11-09) is self-describing: the header lists the fields, named like the samples
 * file's columns (frame_number, time, latency, left_pupil_center_x…: `time` is the frame set's time in seconds), and each record
 * is one float64 per field. A status is its code (OI2_STATUS_*), a label its index, NaN when
 * missing. The fields depend on the steps in use: when oi2_shm_generation() changes (tracking
 * started with other steps), look your fields up again.
 *
 * The layout matches src/remote/include/openiris/shm.hpp. Records are written by one writer; a
 * reader copies a record and checks it wasn't overwritten, nor the fields changed, meanwhile.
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

#define OI2_NAME_SIZE 64
#define OI2_MAX_FIELDS 512 /* the most fields a record has: room for a record's values (the glints of a rig with 32 lights, in each eye, and more) */

/* Status codes. */
#define OI2_STATUS_NOT_MEASURED 0
#define OI2_STATUS_GOOD 1
#define OI2_STATUS_NO_PUPIL 2
#define OI2_STATUS_BLINK 3
#define OI2_STATUS_OUT_OF_ROI 4
#define OI2_STATUS_FAILED 5
#define OI2_STATUS_NO_FACE 6
#define OI2_STATUS_CUT_SHORT 7     /* averaged over less than its window: the recording's end, a seek */
#define OI2_STATUS_NOT_TRACKED 100 /* the eye's camera had no frame */

#pragma pack(push, 1)
typedef struct {
  char magic[8];             /* "OISHM002" */
  uint32_t version;          /* 2 */
  uint32_t field_count;      /* fields in use */
  uint32_t capacity;         /* records in the ring */
  uint32_t max_fields;       /* room per record */
  uint64_t write_count;      /* records written; the newest is write_count - 1 */
  uint64_t writer_pid;
  double clock_origin;       /* writer's steady clock at the engine's clock 0 (`host_time`): host_time + clock_origin is comparable across processes */
  uint64_t generation;       /* changes when the fields change; odd while they're rewritten */
  uint64_t generation_start; /* write_count when the current fields began */
} oi2_header;
#pragma pack(pop)

typedef struct {
  const volatile oi2_header* header;
  const char* names;
  const double* records;
  void* base;
  size_t size;
#if defined(_WIN32)
  HANDLE handle;
#endif
} oi2_shm;

/* An atomic load of a 64-bit word of the header (offsets 24, 48, 56: 8-byte aligned). */
static inline uint64_t oi2_load64(const oi2_shm* s, size_t offset) {
#if defined(_MSC_VER)
  uint64_t v = *(const volatile uint64_t*)((const char*)s->base + offset);
  _ReadBarrier();
  return v;
#else
  const uint64_t* p = (const uint64_t*)__builtin_assume_aligned((const void*)((const char*)s->base + offset), 8);
  return __atomic_load_n(p, __ATOMIC_ACQUIRE);
#endif
}

/* Records written so far. */
static inline uint64_t oi2_shm_count(const oi2_shm* s) { return oi2_load64(s, 24); }
/* Changes when the fields change. */
static inline uint64_t oi2_shm_generation(const oi2_shm* s) { return oi2_load64(s, 48); }

static inline uint32_t oi2_field_count_now(const oi2_shm* s) {
  uint32_t n = s->header->field_count;
  return n < s->header->max_fields ? n : s->header->max_fields;
}

/* Opens the channel. Returns 0 on success, -1 if it isn't there, -2 if it isn't version 2. */
static inline int oi2_shm_open(oi2_shm* s, const char* name) {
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
  s->size = sizeof(oi2_header) + (size_t)h.max_fields * OI2_NAME_SIZE + (size_t)h.capacity * h.max_fields * sizeof(double);
  s->base = mmap(NULL, s->size, PROT_READ, MAP_SHARED, fd, 0);
  close(fd);
  if (s->base == MAP_FAILED) { s->base = NULL; return -1; }
#endif
  s->header = (const volatile oi2_header*)s->base;
  if (memcmp((const char*)s->header->magic, "OISHM002", 8) != 0 || s->header->version != 2) return -2;
  s->names = (const char*)s->base + sizeof(oi2_header);
  s->records = (const double*)(s->names + (size_t)s->header->max_fields * OI2_NAME_SIZE);
  return 0;
}

/* The number of fields of the records now. */
static inline uint32_t oi2_shm_field_count(const oi2_shm* s) { return oi2_field_count_now(s); }

/* Copies field i's name (at most OI2_NAME_SIZE bytes with the NUL). Returns 1, or 0 if there's none. */
static inline int oi2_shm_field_name(const oi2_shm* s, uint32_t i, char* out) {
  for (int attempt = 0; attempt < 1000; ++attempt) {
    const uint64_t g = oi2_shm_generation(s);
    if (g & 1) continue;
    if (i >= oi2_field_count_now(s)) return 0;
    memcpy(out, s->names + (size_t)i * OI2_NAME_SIZE, OI2_NAME_SIZE);
    out[OI2_NAME_SIZE - 1] = 0;
    if (oi2_shm_generation(s) == g) return 1;
  }
  return 0;
}

/* A field's place in a record, or -1 if the records don't have it. */
static inline int oi2_shm_field(const oi2_shm* s, const char* name) {
  char n[OI2_NAME_SIZE];
  for (uint32_t i = 0; oi2_shm_field_name(s, i, n); ++i) {
    if (strcmp(n, name) == 0) return (int)i;
  }
  return -1;
}

/* Copies record i's values (counting from the first ever written) into `values`, which has room
 * for oi2_shm_field_count() (OI2_MAX_FIELDS is always enough). Returns 1, or 0 if it was
 * overwritten, isn't written yet, or has other fields than now. */
static inline int oi2_shm_get(const oi2_shm* s, uint64_t i, double* values) {
  const uint32_t cap = s->header->capacity;
  for (int attempt = 0; attempt < 8; ++attempt) {
    const uint64_t g = oi2_shm_generation(s);
    if (g & 1) continue;
    const uint64_t before = oi2_shm_count(s);
    if (i >= before || before - i >= cap || i < oi2_load64(s, 56)) return 0;
    memcpy(values, (const void*)(s->records + (size_t)(i % cap) * s->header->max_fields),
           oi2_field_count_now(s) * sizeof(double));
    const uint64_t after = oi2_shm_count(s);
    if (after - i < cap && oi2_shm_generation(s) == g) return 1;
  }
  return 0;
}

/* Copies the newest record's values. Returns 1, or 0 if nothing was written yet. */
static inline int oi2_shm_latest(const oi2_shm* s, double* values) {
  for (int attempt = 0; attempt < 8; ++attempt) {
    const uint64_t n = oi2_shm_count(s);
    if (n == 0) return 0;
    if (oi2_shm_get(s, n - 1, values)) return 1;
  }
  return 0;
}

static inline void oi2_shm_close(oi2_shm* s) {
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
