/***********************************/

#include <pthread.h>

#include <htils/basictypes.h>

#include <butter/internal/aa.h>
#include <butter/internal/types.h>

#include <butter/log.h>
#include <butter/types.h>

#include <butter/render/aa.h>

/***********************************/

butter_aa_caps_t butter_get_aa_caps(butter_t *butter) {
  butter_aa_caps_t caps = {0};
  if (!butter)
    return caps;

  caps.color_sample_counts = butter->aa_color_sample_counts;
  caps.max_samples = butter->aa_max_samples;
  return caps;
}

void butter_set_aa_mode(butter_t *butter, butter_aa_mode_t mode) {
  if (!butter)
    return;

  if ((u32)mode >= BUTTER_AA_MODE_MAX)
    mode = BUTTER_AA_NONE;

  pthread_mutex_lock(&butter->aa_mutex);
  if (butter->aa_mode != (u32)mode) {
    butter->aa_mode = (u32)mode;
    butter->aa_samples = butter_aa_resolve_samples(butter);
    atomic_store(&butter->aa_dirty, true);
  }
  pthread_mutex_unlock(&butter->aa_mutex);
}

butter_aa_mode_t butter_get_aa_mode(butter_t *butter) {
  if (!butter)
    return BUTTER_AA_NONE;

  pthread_mutex_lock(&butter->aa_mutex);
  butter_aa_mode_t mode = (butter_aa_mode_t)butter->aa_mode;
  pthread_mutex_unlock(&butter->aa_mutex);
  return mode;
}

void butter_set_aa_samples(butter_t *butter, u32 samples) {
  if (!butter)
    return;

  pthread_mutex_lock(&butter->aa_mutex);
  if (butter->aa_requested_samples != samples) {
    butter->aa_requested_samples = samples;
    butter->aa_samples = butter_aa_resolve_samples(butter);
    atomic_store(&butter->aa_dirty, true);
  }
  pthread_mutex_unlock(&butter->aa_mutex);
}

u32 butter_get_aa_samples(butter_t *butter) {
  if (!butter)
    return 1;

  pthread_mutex_lock(&butter->aa_mutex);
  u32 samples = butter->aa_samples;
  pthread_mutex_unlock(&butter->aa_mutex);
  return samples;
}
