/* Compiles the C reader as C and reads with it (called from test_shm.cpp). */
#include "../clients/c/openiris2_shm.h"

int oi2_c_reader_latest(const char* name, uint64_t* frame, float* left_x) {
  oi2_shm shm;
  if (oi2_shm_open(&shm, name) != 0) return -1;
  oi2_record r;
  int ok = oi2_shm_latest(&shm, &r);
  if (ok) {
    *frame = r.frame_number;
    *left_x = r.eyes[0].x;
  }
  oi2_shm_close(&shm);
  return ok ? 0 : -2;
}
