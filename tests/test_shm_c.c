/* Compiles the C reader as C and reads with it (called from test_shm.cpp). */
#include "../clients/c/openiris2_shm.h"

int oi2_c_reader_latest(const char* name, uint64_t* frame, double* left_x) {
  oi2_shm shm;
  if (oi2_shm_open(&shm, name) != 0) return -1;
  const int f = oi2_shm_field(&shm, "frame_number");
  const int x = oi2_shm_field(&shm, "left_pupil_center_x");
  double values[OI2_MAX_FIELDS];
  int ok = f >= 0 && x >= 0 && oi2_shm_latest(&shm, values);
  if (ok) {
    *frame = (uint64_t)values[f];
    *left_x = values[x];
  }
  oi2_shm_close(&shm);
  return ok ? 0 : -2;
}
