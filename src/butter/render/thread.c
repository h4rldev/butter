/***********************************/

#include <htils/thread.h>

#include <butter/internal/types.h>

#include <butter/types.h>

#include <butter/render/frame.h>
#include <butter/render/pacing.h>
#include <butter/render/thread.h>

/***********************************/

static thread_local butter_t *active_render_thread = null;

/**
 * @brief Render thread loop.
 * @details The render thread loop, waits for a frame to be requested, and then
 * submits and renders the frame.
 *
 * @param arg The render context.
 *
 * @pre @c arg cannot be empty.
 */
static void render_thread_loop(void *arg) {
  butter_context_t *butter = (butter_context_t *)arg;
  active_render_thread = butter;

  while (atomic_load(&butter->render_running)) {
    htils_mutex_lock(&butter->render_mutex);

    while (!atomic_load(&butter->frame_requested) &&
           atomic_load(&butter->render_running)) {
      htils_cond_wait(&butter->frame_ready, &butter->render_mutex);
    }

    if (!atomic_load(&butter->render_running)) {
      htils_mutex_unlock(&butter->render_mutex);
      break;
    }

    atomic_store(&butter->frame_requested, false);
    htils_mutex_unlock(&butter->render_mutex);

    if (butter->resize_pending) {
      u32 width = butter->pending_width;
      u32 height = butter->pending_height;
      butter->resize_pending = false;
      butter_resize(butter, width, height);
    }

    butter_frame_t *frame = butter_begin_frame(butter->render_arena, butter);
    if (frame) {
      if (butter->draw_callback)
        butter->draw_callback(frame->cmd, frame, butter->draw_userdata);

      vk_result_t res = butter_end_frame(butter->render_arena, butter, frame);
      if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR) {
        butter->pending_width = butter->extent.width;
        butter->pending_height = butter->extent.height;
        butter->resize_pending = true;
        butter->swapchain_dirty = true;
      }
    }

    htils_mutex_lock(&butter->render_mutex);
    atomic_store(&butter->frame_completed, true);
    htils_cond_signal(&butter->frame_done);
    htils_mutex_unlock(&butter->render_mutex);
  }

  active_render_thread = null;
}

//
//
//

void butter_start_render_thread(butter_t *butter, arena_t *per_frame_arena) {
  if (!butter)
    return;
  if (butter->render_running)
    return;
  if (!per_frame_arena)
    return;

  butter->render_arena = per_frame_arena;
  atomic_store(&butter->render_running, true);
  atomic_store(&butter->frame_requested, false);
  atomic_store(&butter->frame_completed, false);
  butter->resize_pending = false;

  htils_thread_start(&butter->render_thread, render_thread_loop, butter);
}

void butter_stop_render_thread(butter_t *butter) {
  if (!butter || !atomic_load(&butter->render_running))
    return;

  htils_mutex_lock(&butter->render_mutex);
  atomic_store(&butter->render_running, false);
  htils_cond_signal(&butter->frame_ready);
  htils_mutex_unlock(&butter->render_mutex);

  htils_thread_join(&butter->render_thread);
  atomic_store(&butter->render_running, false);
}

void butter_request_frame(butter_t *butter) {
  if (!butter || !atomic_load(&butter->render_running))
    return;

  htils_mutex_lock(&butter->render_mutex);
  atomic_store(&butter->frame_requested, true);
  atomic_store(&butter->frame_completed, false);
  htils_cond_signal(&butter->frame_ready);
  htils_mutex_unlock(&butter->render_mutex);
}

void butter_wait_for_frame(butter_t *butter) {
  if (!butter || !atomic_load(&butter->render_running))
    return;

  htils_mutex_lock(&butter->render_mutex);
  while (!atomic_load(&butter->frame_completed))
    htils_cond_wait(&butter->frame_done, &butter->render_mutex);
  htils_mutex_unlock(&butter->render_mutex);
}

b32 butter_is_render_thread_running(const butter_t *butter) {
  return butter ? (b32)atomic_load(&butter->render_running) : false;
}

b32 butter_is_render_thread(const butter_t *butter) {
  return butter && active_render_thread == butter;
}
