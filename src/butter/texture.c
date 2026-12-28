/***********************************/

#include <string.h>
#include <time.h>

#include <htils/arena.h>
#include <htils/basictypes.h>
#include <htils/thread.h>

#include <butter/internal/memory.h>
#include <butter/internal/texture.h>
#include <butter/internal/types.h>

#include <butter/render/thread.h>

#include <butter/graphics.h>
#include <butter/log.h>
#include <butter/texture.h>
#include <butter/types.h>
#include <vulkan/vulkan_core.h>

/***********************************/

/** @brief Texture image barrier transition kind. */
typedef enum {
  BUTTER_TEXTURE_BARRIER_UNDEFINED_TO_DST,
  BUTTER_TEXTURE_BARRIER_DST_TO_SRC,
  BUTTER_TEXTURE_BARRIER_TO_SHADER_SRC,
  BUTTER_TEXTURE_BARRIER_TO_SHADER_DST,
} butter_texture_barrier_kind_t;

/**
 * @brief Full mip chain length for a texture size.
 *
 * @param width The texture width in texels.
 * @param height The texture height in texels.
 *
 * @return The number of mip levels, including level 0 (at least 1).
 */
static u32 butter_texture_mip_levels(u32 width, u32 height) {
  u32 size = width > height ? width : height;
  u32 levels = 1;
  while (size > 1) {
    size >>= 1;
    levels++;
  }
  return levels;
}

//
//
//

/**
 * @brief Record one image layout transition for a texture.
 *
 * @param butter The butter context.
 * @param cmd The command buffer to record into.
 * @param image The texture image.
 * @param base_mip The first mip level of the transition.
 * @param level_count The number of mip levels in the transition.
 * @param kind The transition to record.
 */
static void butter_texture_barrier(butter_t *butter, vk_command_buffer_t cmd,
                                   vk_image_t image, u32 base_mip,
                                   u32 level_count,
                                   butter_texture_barrier_kind_t kind) {
  if ((butter->available_vulkan_features & BUTTER_FEATURE_SYNCHRONIZATION_2) ==
      0) {
    vk_image_memory_barrier_t barrier = {0};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = base_mip;
    barrier.subresourceRange.levelCount = level_count;
    barrier.subresourceRange.layerCount = 1;

    vk_pipeline_stage_flags_t src_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    vk_pipeline_stage_flags_t dst_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    switch (kind) {
    case BUTTER_TEXTURE_BARRIER_UNDEFINED_TO_DST:
      barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
      barrier.srcAccessMask = 0;
      barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
      break;
    case BUTTER_TEXTURE_BARRIER_DST_TO_SRC:
      barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
      barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
      barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
      break;
    case BUTTER_TEXTURE_BARRIER_TO_SHADER_SRC:
      barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
      barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
      barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
      dst_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
      break;
    case BUTTER_TEXTURE_BARRIER_TO_SHADER_DST:
      barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
      barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
      dst_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
      break;
    }

    vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, null, 0, null, 1,
                         &barrier);
    return;
  }

#ifdef VK_API_VERSION_1_3
  vk_image_memory_barrier2_t barrier = {0};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
  barrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
  barrier.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
  barrier.image = image;
  barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  barrier.subresourceRange.baseMipLevel = base_mip;
  barrier.subresourceRange.levelCount = level_count;
  barrier.subresourceRange.layerCount = 1;

  switch (kind) {
  case BUTTER_TEXTURE_BARRIER_UNDEFINED_TO_DST:
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.srcAccessMask = 0;
    barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    break;
  case BUTTER_TEXTURE_BARRIER_DST_TO_SRC:
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
    break;
  case BUTTER_TEXTURE_BARRIER_TO_SHADER_SRC:
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    break;
  case BUTTER_TEXTURE_BARRIER_TO_SHADER_DST:
    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    break;
  }

  vk_dependency_info_t dependency_info = {0};
  dependency_info.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
  dependency_info.imageMemoryBarrierCount = 1;
  dependency_info.pImageMemoryBarriers = &barrier;
  vkCmdPipelineBarrier2(cmd, &dependency_info);
#else
  (void)kind;
  butter_log_fatal("How did you get here?");
#endif
}

//
//
//

/**
 * @brief Blit the mip chain from level 0 and move every level to shader read.
 *
 * @param butter The butter context.
 * @param cmd The command buffer to record into.
 * @param texture The texture whose level 0 was just written.
 * @pre Mip level 0 is in @c VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL.
 */
static void butter_texture_transition_to_shader(butter_t *butter,
                                                vk_command_buffer_t cmd,
                                                butter_texture_t *texture) {
  u32 levels = texture->mip_levels ? texture->mip_levels : 1;
  if (levels <= 1) {
    butter_texture_barrier(butter, cmd, texture->image, 0, 1,
                           BUTTER_TEXTURE_BARRIER_TO_SHADER_DST);
    return;
  }

  u32 src_w = texture->width;
  u32 src_h = texture->height;
  for (u32 level = 0; level + 1 < levels; level++) {
    u32 dst_w = src_w > 1 ? src_w / 2 : 1;
    u32 dst_h = src_h > 1 ? src_h / 2 : 1;

    butter_texture_barrier(butter, cmd, texture->image, level, 1,
                           BUTTER_TEXTURE_BARRIER_DST_TO_SRC);
    butter_texture_barrier(butter, cmd, texture->image, level + 1, 1,
                           BUTTER_TEXTURE_BARRIER_UNDEFINED_TO_DST);

    vk_image_blit_t blit = {0};
    blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.mipLevel = level;
    blit.srcSubresource.baseArrayLayer = 0;
    blit.srcSubresource.layerCount = 1;
    blit.srcOffsets[0] = (vk_offset3d_t){0, 0, 0};
    blit.srcOffsets[1] = (vk_offset3d_t){(i32)src_w, (i32)src_h, 1};
    blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.dstSubresource.mipLevel = level + 1;
    blit.dstSubresource.baseArrayLayer = 0;
    blit.dstSubresource.layerCount = 1;
    blit.dstOffsets[0] = (vk_offset3d_t){0, 0, 0};
    blit.dstOffsets[1] = (vk_offset3d_t){(i32)dst_w, (i32)dst_h, 1};
    vkCmdBlitImage(cmd, texture->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                   &blit, VK_FILTER_LINEAR);

    src_w = dst_w;
    src_h = dst_h;
  }

  butter_texture_barrier(butter, cmd, texture->image, 0, levels - 1,
                         BUTTER_TEXTURE_BARRIER_TO_SHADER_SRC);
  butter_texture_barrier(butter, cmd, texture->image, levels - 1, 1,
                         BUTTER_TEXTURE_BARRIER_TO_SHADER_DST);
}

//
//
//

/**
 * @brief The Upload thread.
 * @details The upload thread, goes through the upload queue and tries to upload
 * each texture needed.
 *
 * @param userdata The userdata.
 */
static void butter_upload_thread(void *userdata) {
  butter_t *butter = (butter_t *)userdata;
  vk_result_t res;

  vk_command_buffer_allocate_info_t alloc_info = {0};
  alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  alloc_info.commandPool = butter->upload_pool_async;
  alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  alloc_info.commandBufferCount = 1;

  vk_command_buffer_t cmd;
  if ((res = vkAllocateCommandBuffers(butter->device, &alloc_info, &cmd)) !=
      VK_SUCCESS) {
    butter_log_error("Could not allocate upload command buffer: %d", res);
    butter->upload_thread_running = false;
    return;
  }

  vk_fence_create_info_t fence_info = {0};
  fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;

  vk_fence_t fence;
  if ((res = vkCreateFence(butter->device, &fence_info, null, &fence)) !=
      VK_SUCCESS) {
    butter_log_error("Could not create upload fence: %d", res);
    butter->upload_thread_running = false;
    return;
  }

  while (butter->upload_thread_running) {
    htils_mutex_lock(&butter->upload_mutex);
    while (butter->upload_queue_head == butter->upload_queue_tail &&
           butter->upload_thread_running)
      htils_cond_wait(&butter->upload_ready, &butter->upload_mutex);
    if (!butter->upload_thread_running) {
      htils_mutex_unlock(&butter->upload_mutex);
      break;
    }

    butter_upload_t *upload = &butter->upload_queue[butter->upload_queue_head];
    butter->upload_queue_head =
        (butter->upload_queue_head + 1) % butter->upload_queue_cap;

    htils_mutex_unlock(&butter->upload_mutex);

    if (upload->cancelled || atomic_load(&upload->texture->upload_cancelled)) {
      butter_destroy_buffer(butter, &upload->staging_buffer);
      atomic_store(&upload->texture->upload_failed, true);
      atomic_store(&upload->texture->upload_ready, false);
      atomic_store(&upload->texture->upload_cancelled, false);
      htils_mutex_lock(&butter->upload_mutex);
      upload->failed = true;
      htils_mutex_unlock(&butter->upload_mutex);
      continue;
    }

    if ((res = vkResetCommandBuffer(cmd, 0)) != VK_SUCCESS) {
      htils_mutex_lock(&butter->upload_mutex);
      butter_log_error("Could not reset upload command buffer: %d", res);
      butter_destroy_buffer(butter, &upload->staging_buffer);
      butter_destroy_texture(butter, upload->texture);
      upload->failed = true;
      atomic_store(&upload->texture->upload_failed, true);
      htils_mutex_unlock(&butter->upload_mutex);
      continue;
    }

    vk_command_buffer_begin_info_t begin_info = {0};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if ((res = vkBeginCommandBuffer(cmd, &begin_info)) != VK_SUCCESS) {
      htils_mutex_lock(&butter->upload_mutex);
      butter_log_error("Could not begin command buffer: %d", res);
      butter_destroy_buffer(butter, &upload->staging_buffer);
      butter_destroy_texture(butter, upload->texture);
      upload->failed = true;
      atomic_store(&upload->texture->upload_failed, true);
      htils_mutex_unlock(&butter->upload_mutex);
      continue;
    }

    if ((butter->available_vulkan_features &
         BUTTER_FEATURE_SYNCHRONIZATION_2) == 0) {
      vk_image_memory_barrier_t barrier_to_dst = {0};
      barrier_to_dst.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
      barrier_to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      barrier_to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
      barrier_to_dst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
      barrier_to_dst.image = upload->texture->image;
      barrier_to_dst.subresourceRange = (vk_image_subresource_range_t){0};
      barrier_to_dst.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
      barrier_to_dst.subresourceRange.levelCount = 1;
      barrier_to_dst.subresourceRange.layerCount = 1;

      vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                           VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, null, 0, null,
                           1, &barrier_to_dst);
    } else {
#ifdef VK_API_VERSION_1_3
      vk_image_memory_barrier2_t barrier_to_dst = {0};
      barrier_to_dst.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
      barrier_to_dst.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
      barrier_to_dst.srcAccessMask = 0;
      barrier_to_dst.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
      barrier_to_dst.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
      barrier_to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      barrier_to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
      barrier_to_dst.image = upload->texture->image;
      barrier_to_dst.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
      barrier_to_dst.subresourceRange.levelCount = 1;
      barrier_to_dst.subresourceRange.layerCount = 1;

      vk_dependency_info_t dependency_info = {0};
      dependency_info.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
      dependency_info.imageMemoryBarrierCount = 1;
      dependency_info.pImageMemoryBarriers = &barrier_to_dst;
      vkCmdPipelineBarrier2(cmd, &dependency_info);
#else
      htils_mutex_lock(&butter->upload_mutex);
      butter_log_fatal("How did you get here?");
      butter_destroy_buffer(butter, &upload->staging_buffer);

      butter_destroy_texture(butter, upload->texture);
      upload->failed = true;
      atomic_store(&upload->texture->upload_failed, true);
      htils_mutex_unlock(&butter->upload_mutex);
      continue;
#endif
    }

    u32 rw =
        upload->region_width ? upload->region_width : upload->texture->width;
    u32 rh =
        upload->region_height ? upload->region_height : upload->texture->height;

    vk_buffer_image_copy_t region = {0};
    region.bufferOffset = 0;
    region.bufferRowLength = rw;
    region.bufferImageHeight = rh;
    region.imageSubresource = (vk_image_subresource_layers_t){0};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = 0;
    region.imageSubresource.layerCount = 1;
    region.imageOffset = (vk_offset3d_t){upload->offset_x, upload->offset_y, 0};
    region.imageExtent = (vk_extent3d_t){rw, rh, 1};

    vkCmdCopyBufferToImage(cmd, upload->staging_buffer.handle,
                           upload->texture->image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    butter_texture_transition_to_shader(butter, cmd, upload->texture);

    if ((res = vkEndCommandBuffer(cmd)) != VK_SUCCESS) {
      htils_mutex_lock(&butter->upload_mutex);
      butter_log_error("Could not end command buffer: %d", res);
      butter_destroy_buffer(butter, &upload->staging_buffer);
      butter_destroy_texture(butter, upload->texture);
      upload->failed = true;
      atomic_store(&upload->texture->upload_failed, true);
      htils_mutex_unlock(&butter->upload_mutex);
      continue;
    }

    if (!butter_texture_create_descriptor_set(butter, upload->texture)) {
      htils_mutex_lock(&butter->upload_mutex);
      butter_log_error("Could not create texture descriptor set");
      butter_destroy_buffer(butter, &upload->staging_buffer);
      butter_destroy_texture(butter, upload->texture);

      upload->failed = true;
      atomic_store(&upload->texture->upload_failed, true);
      htils_mutex_unlock(&butter->upload_mutex);
      continue;
    }

    if ((res = vkResetFences(butter->device, 1, &fence)) != VK_SUCCESS) {
      htils_mutex_lock(&butter->upload_mutex);
      butter_log_error("Could not reset upload fence: %d", res);
      butter_destroy_buffer(butter, &upload->staging_buffer);
      butter_destroy_texture(butter, upload->texture);
      upload->failed = true;
      atomic_store(&upload->texture->upload_failed, true);
      htils_mutex_unlock(&butter->upload_mutex);
      continue;
    }

    vk_submit_info_t submit_info = {0};
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.commandBufferCount = 1;
    submit_info.pCommandBuffers = &cmd;

    vkQueueSubmit(butter->queue, 1, &submit_info, fence);
    if ((res = vkWaitForFences(butter->device, 1, &fence, true, 1000000000)) !=
        VK_SUCCESS) {
      htils_mutex_lock(&butter->upload_mutex);

      if (res == VK_TIMEOUT)
        butter_log_error("Timeout waiting for fence, try again");
      else
        butter_log_error("Could not wait for fence: %d", res);

      butter_destroy_buffer(butter, &upload->staging_buffer);
      butter_destroy_texture(butter, upload->texture);
      upload->failed = true;
      atomic_store(&upload->texture->upload_failed, true);
      htils_mutex_unlock(&butter->upload_mutex);
      continue;
    }

    htils_mutex_lock(&butter->upload_mutex);

    butter_destroy_buffer(butter, &upload->staging_buffer);

    upload->ready = true;
    atomic_store(&upload->texture->upload_ready, true);
    atomic_store(&upload->texture->upload_failed, false);
    atomic_store(&upload->texture->upload_cancelled, false);
    htils_mutex_unlock(&butter->upload_mutex);
  }

  vkDestroyFence(butter->device, fence, null);
  vkFreeCommandBuffers(butter->device, butter->upload_pool_async, 1, &cmd);
}

//
//
//

/**
 * @brief Get the number of bytes per pixel depending on the format.
 *
 * @param format The format.
 *
 * @pre
 * - @c format must be a valid format, if not, the function will return 0.
 *
 * @return The number of bytes per pixel.
 */
static u32 butter_texture_bytes_per_pixel(vk_format_t format) {
  switch (format) {
  case VK_FORMAT_R8G8B8A8_SRGB:
  case VK_FORMAT_R8G8B8A8_UNORM:
  case VK_FORMAT_B8G8R8A8_SRGB:
  case VK_FORMAT_B8G8R8A8_UNORM:
    return 4;
  case VK_FORMAT_R8_UNORM:
    return 1;
  case VK_FORMAT_R8G8_UNORM:
    return 2;
  case VK_FORMAT_R16G16B16A16_SFLOAT:
    return 8;
  default:
    return 0; // unknown - caller owns the size
  }
}

//
//
//

static b32 butter_texture_wait_idle(butter_t *butter) {
  if (butter_is_render_thread_running(butter) &&
      !butter_is_render_thread(butter))
    butter_wait_for_frame(butter);

  if (butter->available_vulkan_features & BUTTER_FEATURE_TIMELINE_SEMAPHORE) {
    if (butter->timeline_value == 0)
      return true;

    u64 last_value = butter->timeline_value;
    vk_semaphore_wait_info_t wait_info = {0};
    wait_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    wait_info.semaphoreCount = 1;
    wait_info.pSemaphores = &butter->timeline_semaphore;
    wait_info.pValues = &last_value;

    vk_result_t res = vkWaitSemaphores(butter->device, &wait_info, UINT64_MAX);
    if (res != VK_SUCCESS) {
      butter_log_error("Could not wait for timeline semaphore: &d", res);
      return false;
    }

    return true;
  }

  vk_result_t res = vkDeviceWaitIdle(butter->device);
  if (res != VK_SUCCESS) {
    butter_log_error("Could not wait for device idle: &d", res);
    return false;
  }

  return true;
}

//
//
//

butter_texture_t *butter_create_texture(butter_t *butter, u32 width, u32 height,
                                        vk_format_t format, const void *data,
                                        u64 data_size, vk_sampler_t sampler,
                                        b32 generate_mips) {
  if (!butter) {
    butter_log_error("Butter instance not initialized");
    return null;
  }

  if (!data) {
    butter_log_error("No data provided");
    return null;
  }

  if (data_size == 0) {
    butter_log_error("No data size provided");
    return null;
  }

  if (width == 0 || height == 0) {
    butter_log_error("Invalid texture dimensions");
    return null;
  }

  if (format == VK_FORMAT_UNDEFINED) {
    butter_log_error("Invalid texture format");
    return null;
  }

  if (sampler == VK_NULL_HANDLE) {
    butter_log_error("Invalid sampler");
    return null;
  }

  butter_texture_t *texture =
      arena_alloc_zeroed(butter->arena, butter_texture_t, 1);
  texture->width = width;
  texture->height = height;
  texture->mip_levels =
      generate_mips ? butter_texture_mip_levels(width, height) : 1;
  texture->format = format;
  texture->sampler = sampler;
  atomic_store(&texture->is_upload, true);
  atomic_store(&texture->upload_ready, true);
  atomic_store(&texture->upload_failed, false);
  atomic_store(&texture->upload_cancelled, false);

  vk_result_t res;
  vk_image_usage_flags_t usage =
      VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  if (texture->mip_levels > 1)
    usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  if (!butter_texture_create_image(butter, texture, usage))
    goto fail;

  butter_buffer_t staging_buffer = butter_create_buffer(
      butter, data_size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
  if (staging_buffer.handle == VK_NULL_HANDLE) {
    butter_log_error("Could not create staging buffer");
    goto fail;
  }

  memcpy(staging_buffer.mapped, data, data_size);

  vk_command_buffer_t cmd;
  vk_command_buffer_allocate_info_t cmd_alloc_info = {0};
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = butter->upload_pool_sync;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;

  if ((res = vkAllocateCommandBuffers(butter->device, &cmd_alloc_info, &cmd)) !=
      VK_SUCCESS) {
    butter_log_error("Could not allocate command buffer: %d", res);
    butter_destroy_buffer(butter, &staging_buffer);
    goto fail;
  }

  vk_command_buffer_begin_info_t begin_info = {0};
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  if ((res = vkBeginCommandBuffer(cmd, &begin_info)) != VK_SUCCESS) {
    butter_log_error("Could not begin command buffer: %d", res);
    butter_destroy_buffer(butter, &staging_buffer);
    vkFreeCommandBuffers(butter->device, butter->upload_pool_sync, 1, &cmd);
    goto fail;
  }

  if ((butter->available_vulkan_features & BUTTER_FEATURE_SYNCHRONIZATION_2) ==
      0) {
    vk_image_memory_barrier_t barrier_to_dst = {0};
    barrier_to_dst.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier_to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier_to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier_to_dst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier_to_dst.image = texture->image;
    barrier_to_dst.subresourceRange = (vk_image_subresource_range_t){0};
    barrier_to_dst.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier_to_dst.subresourceRange.levelCount = 1;
    barrier_to_dst.subresourceRange.layerCount = 1;

    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, null, 0, null, 1,
                         &barrier_to_dst);
  } else {
#ifdef VK_API_VERSION_1_3
    vk_image_memory_barrier2_t barrier_to_dst = {0};
    barrier_to_dst.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier_to_dst.srcStageMask = VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT;
    barrier_to_dst.srcAccessMask = 0;
    barrier_to_dst.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    barrier_to_dst.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier_to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier_to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier_to_dst.image = texture->image;
    barrier_to_dst.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier_to_dst.subresourceRange.levelCount = 1;
    barrier_to_dst.subresourceRange.layerCount = 1;

    vk_dependency_info_t dependency_info = {0};
    dependency_info.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency_info.imageMemoryBarrierCount = 1;
    dependency_info.pImageMemoryBarriers = &barrier_to_dst;
    vkCmdPipelineBarrier2(cmd, &dependency_info);
#else
    butter_log_fatal("How did you get here?");
    butter_destroy_buffer(butter, &staging_buffer);
    goto fail;
#endif
  }

  vk_buffer_image_copy_t region = {0};
  region.bufferOffset = 0;
  region.bufferRowLength = width;
  region.bufferImageHeight = height;
  region.imageSubresource = (vk_image_subresource_layers_t){0};
  region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
  region.imageSubresource.mipLevel = 0;
  region.imageSubresource.baseArrayLayer = 0;
  region.imageSubresource.layerCount = 1;
  region.imageOffset = (vk_offset3d_t){0, 0, 0};
  region.imageExtent = (vk_extent3d_t){width, height, 1};

  vkCmdCopyBufferToImage(cmd, staging_buffer.handle, texture->image,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
  butter_texture_transition_to_shader(butter, cmd, texture);

  if ((res = vkEndCommandBuffer(cmd)) != VK_SUCCESS) {
    butter_log_error("Could not end command buffer: %d", res);
    butter_destroy_buffer(butter, &staging_buffer);
    vkFreeCommandBuffers(butter->device, butter->upload_pool_sync, 1, &cmd);
    goto fail;
  }

  vk_fence_t fence;
  vk_fence_create_info_t fence_info = {0};
  fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;

  if ((res = vkCreateFence(butter->device, &fence_info, null, &fence)) !=
      VK_SUCCESS) {
    butter_log_error("Could not create fence: %d", res);
    butter_destroy_buffer(butter, &staging_buffer);
    vkFreeCommandBuffers(butter->device, butter->upload_pool_sync, 1, &cmd);
    goto fail;
  }

  vk_submit_info_t submit_info = {0};
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &cmd;

  if ((res = vkQueueSubmit(butter->queue, 1, &submit_info, fence)) !=
      VK_SUCCESS) {
    butter_log_error("Could not submit command buffer: %d", res);
    goto fail;
  }

  if ((res = vkWaitForFences(butter->device, 1, &fence, true, 1000000000)) !=
      VK_SUCCESS) {
    if (res == VK_TIMEOUT)
      butter_log_error("Timeout waiting for fence, try again");
    else
      butter_log_error("Could not wait for fence: %d", res);

    butter_destroy_buffer(butter, &staging_buffer);
    vkDestroyFence(butter->device, fence, null);
    vkFreeCommandBuffers(butter->device, butter->upload_pool_sync, 1, &cmd);
    goto fail;
  }

  vkDestroyFence(butter->device, fence, null);
  vkFreeCommandBuffers(butter->device, butter->upload_pool_sync, 1, &cmd);
  butter_destroy_buffer(butter, &staging_buffer);

  if (!butter_texture_create_view(butter, texture))
    goto fail;

  if (!butter_texture_create_descriptor_set(butter, texture)) {
    butter_log_error("Could not create texture descriptor set");
    goto fail;
  }

  return texture;

fail:
  butter_destroy_texture(butter, texture);
  return null;
}

void butter_destroy_texture(butter_t *butter, butter_texture_t *texture) {
  if (!texture || !butter)
    return;

  if (texture->descriptor_set.set != VK_NULL_HANDLE &&
      texture->descriptor_pool != VK_NULL_HANDLE) {
    htils_mutex_lock(&butter->texture_descriptor_mutex);
    vkFreeDescriptorSets(butter->device, texture->descriptor_pool, 1,
                         &texture->descriptor_set.set);
    htils_mutex_unlock(&butter->texture_descriptor_mutex);
    texture->descriptor_set.set = VK_NULL_HANDLE;
    texture->descriptor_pool = VK_NULL_HANDLE;
  }

  butter_log_debug("Deleting View if available");
  if (texture->view)
    vkDestroyImageView(butter->device, texture->view, null);

  butter_log_debug("Deleting Image if available");
  if (texture->image)
    vkDestroyImage(butter->device, texture->image, null);

  butter_log_debug("Deleting Memory if available");
  if (texture->memory)
    vkFreeMemory(butter->device, texture->memory, null);

  texture->view = VK_NULL_HANDLE;
  texture->image = VK_NULL_HANDLE;
  texture->memory = VK_NULL_HANDLE;
}

void butter_init_texture_upload(butter_t *butter, u32 queue_cap) {
  if (!butter)
    return;

  if (butter->upload_thread_running)
    return;

  vk_command_pool_create_info_t pool_info = {0};
  pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  pool_info.queueFamilyIndex = butter->queue_family;
  pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT |
                    VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;

  vk_result_t res;

  if ((res = vkCreateCommandPool(butter->device, &pool_info, null,
                                 &butter->upload_pool_async)) != VK_SUCCESS) {
    butter_log_error("Could not create async upload pool: %d", res);
    return;
  }

  butter->upload_queue =
      arena_alloc_zeroed(butter->arena, butter_upload_t, queue_cap);
  butter->upload_queue_cap = queue_cap;
  butter->upload_queue_head = 0;
  butter->upload_queue_tail = 0;

  htils_mutex_init(&butter->upload_mutex);
  htils_cond_init(&butter->upload_ready);
  butter->upload_thread_running = true;
  if (!htils_thread_start(&butter->upload_thread, butter_upload_thread,
                          butter)) {
    butter_log_error("Could not create upload thread");
    butter->upload_thread_running = false;
    return;
  }
}

void butter_stop_texture_uploads(butter_t *butter) {
  if (!butter)
    return;

  if (butter->upload_thread_running == false)
    return;

  htils_mutex_lock(&butter->upload_mutex);
  butter->upload_thread_running = false;
  htils_cond_signal(&butter->upload_ready);
  htils_mutex_unlock(&butter->upload_mutex);

  htils_thread_join(&butter->upload_thread);

  htils_mutex_destroy(&butter->upload_mutex);
  htils_cond_destroy(&butter->upload_ready);
}

butter_texture_t *butter_submit_texture_upload(butter_t *butter, u32 width,
                                               u32 height, vk_format_t format,
                                               const void *data, u64 data_size,
                                               vk_sampler_t sampler,
                                               b32 generate_mips) {
  butter_texture_t *texture =
      arena_alloc_zeroed(butter->arena, butter_texture_t, 1);
  *texture = (butter_texture_t){0};
  texture->width = width;
  texture->height = height;
  texture->mip_levels =
      generate_mips ? butter_texture_mip_levels(width, height) : 1;
  texture->format = format;
  texture->sampler = sampler;
  atomic_store(&texture->is_upload, true);
  atomic_store(&texture->upload_ready, false);
  atomic_store(&texture->upload_failed, false);
  atomic_store(&texture->upload_cancelled, false);

  butter_buffer_t staging_buffer = butter_create_buffer(
      butter, data_size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
  if (staging_buffer.handle == VK_NULL_HANDLE) {
    butter_log_error("Could not create staging buffer");
    goto fail;
  }

  memcpy(staging_buffer.mapped, data, data_size);

  vk_image_usage_flags_t usage =
      VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
  if (texture->mip_levels > 1)
    usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  if (!butter_texture_create_image(butter, texture, usage))
    goto fail;

  if (!butter_texture_create_view(butter, texture))
    goto fail;

  htils_mutex_lock(&butter->upload_mutex);

  u32 tail = butter->upload_queue_tail;
  u32 next_tail = (tail + 1) % butter->upload_queue_cap;

  if (next_tail == butter->upload_queue_head) {
    butter_log_error("Upload queue full");
    htils_mutex_unlock(&butter->upload_mutex);
    butter_destroy_buffer(butter, &staging_buffer);
    goto fail;
  }

  butter_upload_t *upload = &butter->upload_queue[tail];
  *upload = (butter_upload_t){0};
  upload->texture = texture;
  upload->staging_buffer = staging_buffer;
  upload->ready = false;
  upload->failed = false;
  butter->upload_queue_tail = next_tail;

  htils_cond_signal(&butter->upload_ready);
  htils_mutex_unlock(&butter->upload_mutex);

  return texture;

fail:
  butter_destroy_texture(butter, texture);
  return null;
}

void butter_stop_texture_upload(butter_t *butter, butter_texture_t *texture) {
  if (!butter || !texture)
    return;

  htils_mutex_lock(&butter->upload_mutex);

  u32 idx = butter->upload_queue_head;
  while (idx != butter->upload_queue_tail) {
    butter_upload_t *upload = &butter->upload_queue[idx];

    if (upload->texture->image == texture->image) {
      upload->cancelled = true;
      atomic_store(&upload->texture->upload_cancelled, true);
      butter_log_debug("Cancelled upload for texture (image=%p)",
                       (void *)texture->image);
      break;
    }

    idx = (idx + 1) % butter->upload_queue_cap;
  }

  htils_mutex_unlock(&butter->upload_mutex);
}

void butter_update_texture_region(butter_t *butter, butter_texture_t *texture,
                                  i32 x, i32 y, u32 w, u32 h, const void *data,
                                  u64 data_size) {
  if (!butter || !texture || !data || data_size == 0) {
    butter_log_error("Invalid arguments");
    return;
  }

  if (w == 0 || h == 0) {
    butter_log_error("Invalid dimensions");
    return;
  }

  if ((i32)(x + (i32)w) > (i32)texture->width ||
      (i32)(y + (i32)h) > (i32)texture->height) {
    butter_log_error("Region outside of texture bounds");
    return;
  }

  u32 bpp = butter_texture_bytes_per_pixel(texture->format);
  if (bpp != 0 && data_size < (u64)w * h * bpp) {
    butter_log_warning("Data size (%llu) smaller than expected for %ux%u "
                       "region (%llu bytes) - possibly wrong format",
                       (u64)data_size, w, h, (u64)((u64)w * h * bpp));
  }

  butter_buffer_t staging_buffer = butter_create_buffer(
      butter, data_size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true);
  if (staging_buffer.handle == VK_NULL_HANDLE) {
    butter_log_error("Could not create staging buffer");
    return;
  }

  memcpy(staging_buffer.mapped, data, data_size);

  htils_mutex_lock(&butter->upload_mutex);

  u32 tail = butter->upload_queue_tail;
  u32 next_tail = (tail + 1) % butter->upload_queue_cap;

  if (next_tail == butter->upload_queue_head) {
    butter_log_error("Upload queue full");
    htils_mutex_unlock(&butter->upload_mutex);
    butter_destroy_buffer(butter, &staging_buffer);
    return;
  }

  butter_upload_t *upload = &butter->upload_queue[tail];
  *upload = (butter_upload_t){0};
  upload->texture = texture;
  upload->staging_buffer = staging_buffer;
  upload->offset_x = x;
  upload->offset_y = y;
  upload->region_width = w;
  upload->region_height = h;
  upload->ready = false;
  upload->failed = false;
  butter->upload_queue_tail = next_tail;

  butter->upload_queue_tail = next_tail;
  htils_cond_signal(&butter->upload_ready);

  u32 spins = 0;
  while (!upload->ready && !upload->failed && butter->upload_thread_running &&
         spins++ < 1000) {
    htils_mutex_unlock(&butter->upload_mutex);
    nanosleep(&(struct timespec){.tv_nsec = 1000000}, null);
    htils_mutex_lock(&butter->upload_mutex);
  }
  b32 failed = upload->failed;
  htils_mutex_unlock(&butter->upload_mutex);

  if (failed)
    butter_log_error("Texture region upload failed");
}

b32 butter_texture_is_ready(const butter_texture_t *texture) {
  b32 is_upload = atomic_load(&texture->is_upload);
  b32 upload_ready = atomic_load(&texture->upload_ready);
  b32 upload_failed = atomic_load(&texture->upload_failed);

  return is_upload && upload_ready && !upload_failed;
}

i32 butter_texture_register(butter_t *butter, butter_texture_t *texture) {
  if (butter->texture_registry.count >= butter->texture_registry.capacity) {
    u32 new_cap = butter->texture_registry.capacity
                      ? butter->texture_registry.capacity * 2
                      : BUTTER_TEXTURE_REGISTRY_INITIAL;
    struct butter_texture_registry_entry *entries = arena_alloc_zeroed(
        butter->arena, struct butter_texture_registry_entry, new_cap);
    if (!entries) {
      butter_log_error("Could not grow texture registry");
      return -1;
    }

    for (u32 i = 0; i < butter->texture_registry.count; i++)
      entries[i] = butter->texture_registry.entries[i];

    butter->texture_registry.entries = entries;
    butter->texture_registry.capacity = new_cap;
  }

  u32 id = butter->texture_registry.next_id++;
  u32 index = butter->texture_registry.count;
  butter->texture_registry.entries[index].id = id;
  butter->texture_registry.entries[index].texture = texture;
  butter->texture_registry.count++;

  return id;
}

void butter_texture_deregister(butter_t *butter, i32 id) {
  if (id < 0) {
    butter_log_error("Invalid texture ID");
    return;
  }

  if (id == 0) {
    butter_log_warning("Can't deregister texture 0");
    return;
  }

  if (!butter->texture_registry.entries)
    return;

  for (u32 i = 0; i < butter->texture_registry.count; i++) {
    if (butter->texture_registry.entries[i].id == (u32)id) {
      butter_texture_t *texture = butter->texture_registry.entries[i].texture;

      butter_stop_texture_upload(butter, texture);
      if (butter_texture_wait_idle(butter))
        butter_destroy_texture(butter, texture);
      else
        butter_log_error("Leaking texture %d: GPU wait failed", id);

      butter->texture_registry.entries[i] =
          butter->texture_registry.entries[butter->texture_registry.count - 1];
      butter->texture_registry.count--;
      return;
    }
  }

  butter_log_warning("Can't deregister: Texture ID %d not found", id);
}

butter_texture_t *butter_texture_get(butter_t *butter, i32 id) {
  if (id < 0) {
    butter_log_error("Invalid texture ID");
    return null;
  }

  for (u32 i = 0; i < butter->texture_registry.count; i++) {
    if (butter->texture_registry.entries[i].id == (u32)id)
      return butter->texture_registry.entries[i].texture;
  }

  butter_log_warning("Can't get texture: Texture ID not found");
  return null;
}

b32 butter_texture_set_sampler(butter_t *butter, butter_texture_t *texture,
                               vk_sampler_t sampler) {
  if (!butter || !texture || sampler == VK_NULL_HANDLE) {
    butter_log_error("Invalid arguments");
    return false;
  }

  if (!butter_texture_wait_idle(butter)) {
    butter_log_error("Could not wait for GPU before changing sampler");
    return false;
  }

  texture->sampler = sampler;
  if (texture->descriptor_set.set != VK_NULL_HANDLE)
    butter_update_descriptor_image(butter, &texture->descriptor_set, 0,
                                   texture->view, sampler);
  return true;
}
