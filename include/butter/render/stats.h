#ifndef BUTTER_RENDER_STATS_H
#define BUTTER_RENDER_STATS_H

/***********************************/

#include <htils/basictypes.h>

#include <butter/types.h>

/***********************************/

/**
 * @brief Get the latest renderer stats.
 * @details Populates @c out with the most recently measured frame times and
 * VRAM usage. Safe to call any time after at least one frame has been rendered.
 *
 * @param butter The butter context.
 * @param out    The stats to fill.
 *
 * @pre @c butter and @c out must be valid.
 *
 * @return true on success, false if the context is invalid or no frame has been
 *         rendered yet.
 */
b32 butter_get_stats(butter_t *butter, butter_stats_t *out);

//
//
//

/**
 * @brief Get host arena memory usage, per arena and overall.
 * @details Reports the current stats of the persistent context arena, the
 * swapchain and attachment arenas, and the render thread's per-frame arena
 * when one was given to @ref butter_start_render_thread. @c total sums the
 * valid entries. Works before the first frame is rendered.
 *
 * @param butter The butter context.
 * @param out    The stats to fill.
 *
 * @pre @c butter and @c out must be valid.
 *
 * @return true on success, false if an argument is null.
 */
b32 butter_get_memory_stats(butter_t *butter, butter_memory_stats_t *out);

#endif // !BUTTER_RENDER_STATS_H
