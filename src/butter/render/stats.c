/***********************************/

#include <stdatomic.h>

#include <htils/basictypes.h>

#include <butter/types.h>

/***********************************/

/**
 * @brief Reads one arena's stats into @c out; leaves it invalid when null.
 */
static void butter_stats_read_arena(arena_t *arena, butter_arena_stats_t *out) {
  if (!arena)
    return;

  arena_stats_t stats = arena_get_stats(arena);
  out->reserved = stats.reserved;
  out->committed = stats.committed;
  out->used = stats.used;
  out->peak = stats.peak;
  out->valid = true;
}

//
//
//

/**
 * @brief Adds a valid arena's stats into the total.
 */
static void butter_stats_add_arena(butter_arena_stats_t *total,
                                   const butter_arena_stats_t *arena) {
  if (!arena->valid)
    return;

  total->reserved += arena->reserved;
  total->committed += arena->committed;
  total->used += arena->used;
  total->peak += arena->peak;
  total->valid = true;
}

//
//
//

b32 butter_get_stats(butter_t *butter, butter_stats_t *out) {
  butter_context_t *context = (butter_context_t *)butter;
  if (!context || !out)
    return false;
  if (!atomic_load(&context->stats.stats_valid))
    return false;

  out->cpu_frame_ms = atomic_load(&context->stats.last_cpu_frame_ms);
  out->gpu_frame_ms = atomic_load(&context->stats.timestamps_supported)
                          ? atomic_load(&context->stats.last_gpu_frame_ms)
                          : 0.0f;
  out->frame_rate = atomic_load(&context->stats.last_frame_rate);
  out->draws = atomic_load(&context->stats.last_draws);

  f32 frame_budget_ms =
      context->target_refresh_rate > 0.0f
          ? 1000.0f / atomic_load(&context->target_refresh_rate)
          : (out->frame_rate > 0.0f ? 1000.0f / out->frame_rate : 16.7f);

  out->gpu_usage_pct = (frame_budget_ms > 0.0f)
                           ? (out->gpu_frame_ms / frame_budget_ms) * 100.0f
                           : 0.0f;
  if (out->gpu_usage_pct > 100.0f)
    out->gpu_usage_pct = 100.0f;

  out->vram_total = atomic_load(&context->stats.vram_total);
  out->vram_used = atomic_load(&context->stats.vram_used);
  out->vram_budget = atomic_load(&context->stats.vram_budget);
  out->memory_budget_valid = atomic_load(&context->stats.vram_budget_valid);

  return true;
}

b32 butter_get_memory_stats(butter_t *butter, butter_memory_stats_t *out) {
  butter_context_t *context = (butter_context_t *)butter;
  if (!context || !out)
    return false;

  *out = (butter_memory_stats_t){0};
  butter_stats_read_arena(context->arena, &out->context);
  butter_stats_read_arena(context->swapchain_arena, &out->swapchain);
  butter_stats_read_arena(context->attachment_arena, &out->attachment);
  if (context->render_arena != context->arena)
    butter_stats_read_arena(context->render_arena, &out->render);

  butter_stats_add_arena(&out->total, &out->context);
  butter_stats_add_arena(&out->total, &out->swapchain);
  butter_stats_add_arena(&out->total, &out->attachment);
  butter_stats_add_arena(&out->total, &out->render);
  return true;
}
