/***********************************/

#include <pthread.h>

#include <vulkan/vulkan.h>

#include <htils/basictypes.h>

#include <butter/internal/aa.h>
#include <butter/internal/init.h>
#include <butter/internal/memory.h>
#include <butter/internal/swapchain.h>
#include <butter/internal/target.h>
#include <butter/internal/types.h>

#include <butter/graphics/descriptor.h>

#include <butter/log.h>

/***********************************/

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

#define BUTTER_EFFECT_POOL_MAX_SETS 64
#define BUTTER_EFFECT_POOL_SAMPLERS 512

/**
 * @brief Destroy the swapchain framebuffers.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context.
 */
static void butter_destroy_framebuffers(butter_context_t *context) {
  if (!context->framebuffers)
    return;

  for (u32 i = 0; i < context->image_count; i++)
    if (context->framebuffers[i] != VK_NULL_HANDLE) {
      vkDestroyFramebuffer(context->device, context->framebuffers[i], null);
      context->framebuffers[i] = VK_NULL_HANDLE;
    }
  context->framebuffers = null;
}

//
//
//

/**
 * @brief Destroy the multisampled color target.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context.
 */
static void butter_destroy_aa_resources(butter_context_t *context) {
  if (context->aa_color_images) {
    for (u32 i = 0; i < context->image_count; i++)
      if (context->aa_color_images[i] != VK_NULL_HANDLE)
        vkDestroyImage(context->device, context->aa_color_images[i], null);
    context->aa_color_images = null;
  }

  if (context->aa_color_image_views) {
    for (u32 i = 0; i < context->image_count; i++)
      if (context->aa_color_image_views[i] != VK_NULL_HANDLE)
        vkDestroyImageView(context->device, context->aa_color_image_views[i],
                           null);

    context->aa_color_image_views = null;
  }

  if (context->aa_color_memories) {
    for (u32 i = 0; i < context->image_count; i++)
      if (context->aa_color_memories[i] != VK_NULL_HANDLE)
        vkFreeMemory(context->device, context->aa_color_memories[i], null);
    context->aa_color_memories = null;
  }
}

//
//
//

/**
 * @brief Destroy the depth target.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context.
 */
static void butter_destroy_depth_resources(butter_context_t *context) {
  if (context->depth_images) {
    for (u32 i = 0; i < context->image_count; i++)
      if (context->depth_images[i] != VK_NULL_HANDLE)
        vkDestroyImage(context->device, context->depth_images[i], null);
    context->depth_images = null;
  }

  if (context->depth_image_views) {
    for (u32 i = 0; i < context->image_count; i++)
      if (context->depth_image_views[i] != VK_NULL_HANDLE)
        vkDestroyImageView(context->device, context->depth_image_views[i],
                           null);
    context->depth_image_views = null;
  }

  if (context->depth_memories) {
    for (u32 i = 0; i < context->image_count; i++)
      if (context->depth_memories[i] != VK_NULL_HANDLE)
        vkFreeMemory(context->device, context->depth_memories[i], null);
    context->depth_memories = null;
  }
}

//
//
//

/**
 * @brief Destroys the per-image and per-slot synchronization primitives.
 * @details Destroys every rendering finished and image available semaphore,
 * destroys the in-flight fences when the context runs without a timeline
 * semaphore, destroys the timeline semaphore when present, and clears the
 * stored handles.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context.
 */
static void butter_destroy_sync_primitives(butter_context_t *context) {
  if (context->rendering_finished)
    for (u32 i = 0; i < context->image_count; i++)
      if (context->rendering_finished[i])
        vkDestroySemaphore(context->device, context->rendering_finished[i],
                           null);

  if (context->image_available)
    for (u32 i = 0; i < context->frames_in_flight; i++)
      if (context->image_available[i])
        vkDestroySemaphore(context->device, context->image_available[i], null);

  if (context->in_flight_fences && (context->available_vulkan_features &
                                    BUTTER_FEATURE_TIMELINE_SEMAPHORE) == 0)
    for (u32 i = 0; i < context->frames_in_flight; i++)
      if (context->in_flight_fences[i])
        vkDestroyFence(context->device, context->in_flight_fences[i], null);

#ifdef VK_API_VERSION_1_2
  if (context->timeline_semaphore)
    vkDestroySemaphore(context->device, context->timeline_semaphore, null);
#endif

  context->rendering_finished = null;
  context->image_available = null;
  context->in_flight_fences = null;
  context->timeline_semaphore = VK_NULL_HANDLE;
}

//
//
//

/**
 * @brief Frees the frame command buffers.
 * @details Frees the slot command buffers back to the context command pool and
 * clears the stored array. The buffers are freed rather than left to a pool
 * reset, so the driver releases their state with the swapchain generation.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context.
 */
static void butter_destroy_command_buffers(butter_context_t *context) {
  if (context->cmd_pool != VK_NULL_HANDLE && context->cmds != null)
    vkFreeCommandBuffers(context->device, context->cmd_pool,
                         context->frames_in_flight, context->cmds);
  context->cmds = null;
}

//
//
//

/**
 * @brief Destroys the effect descriptor pools.
 * @details Destroys every pool created for the current swapchain generation,
 * clears the stored array and resets the recorded pool count.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context.
 */
static void butter_destroy_effect_pools(butter_context_t *context) {
  if (context->effect_pools) {
    for (u32 i = 0; i < context->effect_pool_cap; i++)
      if (context->effect_pools[i] != VK_NULL_HANDLE)
        vkDestroyDescriptorPool(context->device, context->effect_pools[i],
                                null);
    context->effect_pools = null;
  }
  context->effect_pool_cap = 0;
}

//
//
//

/**
 * @brief Create the context's render pass.
 * @details Builds the render pass for the current sample count: a single color
 * attachment when anti-aliasing is off, or a multisampled color attachment with
 * the swapchain image as its resolve target when it is on. The depth
 * attachment, when enabled, matches the color sample count. The load operation
 * decides whether the pass clears the attachments, keeps their contents, or
 * discards them.
 *
 * @param context The butter context.
 * @param color_load The color and depth attachment load operation.
 * @param target Whether the pass renders into an offscreen target.
 * @param out The render pass to create.
 *
 * @pre @c context must be a valid butter context.
 *
 * @return true on success, false on error.
 */
static b32 butter_create_render_pass(butter_context_t *context,
                                     VkAttachmentLoadOp color_load, b32 target,
                                     vk_render_pass_t *out) {
  b32 msaa = context->aa_samples > 1;
  b32 load = color_load == VK_ATTACHMENT_LOAD_OP_LOAD;
  vk_sample_count_flag_bits_t samples =
      (vk_sample_count_flag_bits_t)context->aa_samples;

  vk_attachment_description_t atts[3] = {0};
  u32 att_count = 0;

  vk_attachment_description_t color_att = {0};
  color_att.format = context->format;
  color_att.samples = msaa ? samples : VK_SAMPLE_COUNT_1_BIT;
  color_att.loadOp = color_load;
  color_att.storeOp = (target && msaa) ? VK_ATTACHMENT_STORE_OP_DONT_CARE
                                       : VK_ATTACHMENT_STORE_OP_STORE;
  color_att.initialLayout = load ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                                 : VK_IMAGE_LAYOUT_UNDEFINED;
  color_att.finalLayout = (target && !msaa)
                              ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                              : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  atts[att_count++] = color_att;

  vk_attachment_reference_t color_ref = {0};
  color_ref.attachment = 0;
  color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

  vk_attachment_reference_t resolve_ref = {0};
  if (msaa) {
    vk_attachment_description_t resolve_att = {0};
    resolve_att.format = context->format;
    resolve_att.samples = VK_SAMPLE_COUNT_1_BIT;
    resolve_att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    resolve_att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    resolve_att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    resolve_att.finalLayout = target ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                     : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    atts[att_count] = resolve_att;

    resolve_ref.attachment = att_count;
    resolve_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    att_count++;
  }

  vk_attachment_reference_t depth_ref = {0};
  if (context->enable_depth) {
    vk_attachment_description_t depth_att = {0};
    depth_att.format = VK_FORMAT_D32_SFLOAT;
    depth_att.samples = msaa ? samples : VK_SAMPLE_COUNT_1_BIT;
    depth_att.loadOp = color_load;
    depth_att.storeOp = target ? VK_ATTACHMENT_STORE_OP_DONT_CARE
                               : VK_ATTACHMENT_STORE_OP_STORE;
    depth_att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth_att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth_att.initialLayout =
        load ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
             : VK_IMAGE_LAYOUT_UNDEFINED;
    depth_att.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    atts[att_count] = depth_att;

    depth_ref.attachment = att_count;
    depth_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    att_count++;
  }

  vk_subpass_description_t subpass = {0};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &color_ref;
  subpass.pResolveAttachments = msaa ? &resolve_ref : null;
  subpass.pDepthStencilAttachment = context->enable_depth ? &depth_ref : null;

  vk_render_pass_create_info_t render_pass_create_info = {0};
  render_pass_create_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  render_pass_create_info.attachmentCount = att_count;
  render_pass_create_info.pAttachments = atts;
  render_pass_create_info.subpassCount = 1;
  render_pass_create_info.pSubpasses = &subpass;

  vk_result_t res;
  if ((res = vkCreateRenderPass(context->device, &render_pass_create_info, null,
                                out)) != VK_SUCCESS) {
    butter_log_error("Could not create render pass: %d", res);
    return false;
  }

  return true;
}

//
//
//

/**
 * @brief Creates the render passes used to draw a frame.
 * @details Creates the four render passes the renderer selects between: a clear
 * pass, a load pass, a no-clear pass, and a clear pass targeting an offscreen
 * target. A failure destroys the passes already created before returning.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context with a resolved sample count.
 *
 * @return true on success, false on error.
 */
static b32 butter_create_render_passes(butter_context_t *context) {
  if (!butter_create_render_pass(context, VK_ATTACHMENT_LOAD_OP_CLEAR, false,
                                 &context->render_pass))
    return false;

  if (!butter_create_render_pass(context, VK_ATTACHMENT_LOAD_OP_LOAD, false,
                                 &context->render_pass_load)) {
    vkDestroyRenderPass(context->device, context->render_pass, null);
    context->render_pass = VK_NULL_HANDLE;
    return false;
  }

  if (!butter_create_render_pass(context, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                 false, &context->render_pass_noclear)) {
    vkDestroyRenderPass(context->device, context->render_pass_load, null);
    context->render_pass_load = VK_NULL_HANDLE;
    vkDestroyRenderPass(context->device, context->render_pass, null);
    context->render_pass = VK_NULL_HANDLE;
    return false;
  }

  if (!butter_create_render_pass(context, VK_ATTACHMENT_LOAD_OP_CLEAR, true,
                                 &context->render_pass_target)) {
    vkDestroyRenderPass(context->device, context->render_pass_noclear, null);
    context->render_pass_noclear = VK_NULL_HANDLE;
    vkDestroyRenderPass(context->device, context->render_pass_load, null);
    context->render_pass_load = VK_NULL_HANDLE;
    vkDestroyRenderPass(context->device, context->render_pass, null);
    context->render_pass = VK_NULL_HANDLE;
    return false;
  }

  context->render_pass_samples = context->aa_samples;
  return true;
}

//
//
//

/**
 * @brief Create the multisampled color target.
 * @details Allocates one multisampled color image, view, and memory per
 * swapchain image. A no-op when anti-aliasing is off.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context.
 *
 * @return true on success, false on error.
 */
static b32 butter_create_aa_resources(butter_context_t *context) {
  if (context->aa_samples <= 1)
    return true;

  context->aa_color_images = arena_alloc_zeroed(
      context->attachment_arena, vk_image_t, context->image_count);
  context->aa_color_image_views = arena_alloc_zeroed(
      context->attachment_arena, vk_image_view_t, context->image_count);
  context->aa_color_memories = arena_alloc_zeroed(
      context->attachment_arena, vk_device_memory_t, context->image_count);

  vk_image_create_info_t image_create_info = {0};
  image_create_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_create_info.imageType = VK_IMAGE_TYPE_2D;
  image_create_info.format = context->format;
  image_create_info.extent =
      (vk_extent3d_t){context->extent.width, context->extent.height, 1};
  image_create_info.mipLevels = 1;
  image_create_info.arrayLayers = 1;
  image_create_info.samples = (vk_sample_count_flag_bits_t)context->aa_samples;
  image_create_info.tiling = VK_IMAGE_TILING_OPTIMAL;
  image_create_info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  image_create_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  image_create_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

  for (u32 i = 0; i < context->image_count; i++) {
    vk_result_t res;

    if ((res = vkCreateImage(context->device, &image_create_info, null,
                             &context->aa_color_images[i])) != VK_SUCCESS) {
      butter_log_error("Could not create AA color image: %d", res);
      return false;
    }

    vk_memory_requirements_t mem_reqs;
    vkGetImageMemoryRequirements(context->device, context->aa_color_images[i],
                                 &mem_reqs);

    i32 mem_type = butter_find_memory_type(context->physical_device,
                                           mem_reqs.memoryTypeBits,
                                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mem_type == -1) {
      butter_log_fatal("No device-local memory type for AA color image");
      return false;
    }

    vk_memory_allocate_info_t alloc_info = {0};
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = mem_reqs.size;
    alloc_info.memoryTypeIndex = mem_type;

    if ((res = vkAllocateMemory(context->device, &alloc_info, null,
                                &context->aa_color_memories[i])) !=
        VK_SUCCESS) {
      butter_log_error("Could not allocate AA color image memory: %d", res);
      return false;
    }

    if ((res = vkBindImageMemory(context->device, context->aa_color_images[i],
                                 context->aa_color_memories[i], 0)) !=
        VK_SUCCESS) {
      butter_log_error("Could not bind AA color image memory: %d", res);
      return false;
    }

    vk_image_view_create_info_t image_view_create_info = {0};
    image_view_create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    image_view_create_info.image = context->aa_color_images[i];
    image_view_create_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    image_view_create_info.format = context->format;
    image_view_create_info.subresourceRange.aspectMask =
        VK_IMAGE_ASPECT_COLOR_BIT;
    image_view_create_info.subresourceRange.levelCount = 1;
    image_view_create_info.subresourceRange.layerCount = 1;

    if ((res = vkCreateImageView(context->device, &image_view_create_info, null,
                                 &context->aa_color_image_views[i])) !=
        VK_SUCCESS) {
      butter_log_error("Could not create AA color image view: %d", res);
      return false;
    }
  }

  return true;
}

//
//
//

/**
 * @brief Creates the depth resources for the context.
 * @details Creates the depth images, depth image views, and depth memories, and
 * initializes them.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context.
 *
 * @return true on success, false on error.
 */
static b32 butter_create_depth_resources(butter_context_t *context) {
  context->depth_images = arena_alloc_zeroed(context->attachment_arena,
                                             vk_image_t, context->image_count);
  context->depth_image_views = arena_alloc_zeroed(
      context->attachment_arena, vk_image_view_t, context->image_count);
  context->depth_memories = arena_alloc_zeroed(
      context->attachment_arena, vk_device_memory_t, context->image_count);

  vk_image_create_info_t image_create_info = {0};
  image_create_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_create_info.imageType = VK_IMAGE_TYPE_2D;
  image_create_info.format = VK_FORMAT_D32_SFLOAT;
  image_create_info.extent =
      (vk_extent3d_t){context->extent.width, context->extent.height, 1};
  image_create_info.mipLevels = 1;
  image_create_info.arrayLayers = 1;
  image_create_info.samples = (vk_sample_count_flag_bits_t)context->aa_samples;
  image_create_info.tiling = VK_IMAGE_TILING_OPTIMAL;
  image_create_info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  image_create_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  image_create_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

  for (u32 i = 0; i < context->image_count; i++) {
    vk_result_t res;

    if ((res = vkCreateImage(context->device, &image_create_info, null,
                             &context->depth_images[i])) != VK_SUCCESS) {
      butter_log_error("Could not create depth image: %d", res);
      return false;
    }

    vk_memory_requirements_t mem_reqs;
    vkGetImageMemoryRequirements(context->device, context->depth_images[i],
                                 &mem_reqs);

    i32 mem_type = butter_find_memory_type(context->physical_device,
                                           mem_reqs.memoryTypeBits,
                                           VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mem_type == -1) {
      butter_log_fatal("No device-local memory type for depth image");
      return false;
    }

    vk_memory_allocate_info_t alloc_info = {0};
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = mem_reqs.size;
    alloc_info.memoryTypeIndex = mem_type;

    if ((res = vkAllocateMemory(context->device, &alloc_info, null,
                                &context->depth_memories[i])) != VK_SUCCESS) {
      butter_log_error("Could not allocate depth image memory: %d", res);
      return false;
    }

    if ((res = vkBindImageMemory(context->device, context->depth_images[i],
                                 context->depth_memories[i], 0)) !=
        VK_SUCCESS) {
      butter_log_error("Could not bind depth image memory: %d", res);
      return false;
    }

    vk_image_view_create_info_t image_view_create_info = {0};
    image_view_create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    image_view_create_info.image = context->depth_images[i];
    image_view_create_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    image_view_create_info.format = VK_FORMAT_D32_SFLOAT;
    image_view_create_info.subresourceRange = (vk_image_subresource_range_t){0};
    image_view_create_info.subresourceRange.aspectMask =
        VK_IMAGE_ASPECT_DEPTH_BIT;
    image_view_create_info.subresourceRange.levelCount = 1;
    image_view_create_info.subresourceRange.layerCount = 1;

    if ((res = vkCreateImageView(context->device, &image_view_create_info, null,
                                 &context->depth_image_views[i])) !=
        VK_SUCCESS) {
      butter_log_error("Could not create depth image view: %d", res);
      return false;
    }
  }

  return true;
}

//
//
//

/**
 * @brief Create the swapchain framebuffers.
 * @details One framebuffer per swapchain image, including the multisampled
 * color target (when anti-aliasing is on) and the depth target (when enabled).
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context.
 *
 * @return true on success, false on error.
 */
static b32 butter_create_framebuffers(butter_context_t *context) {
  context->framebuffers = arena_alloc_zeroed(
      context->attachment_arena, vk_framebuffer_t, context->image_count);

  for (u32 i = 0; i < context->image_count; i++) {
    b32 msaa = context->aa_samples > 1;

    vk_image_view_t fb_attachments[3];
    u32 attachment_count = 0;
    if (msaa)
      fb_attachments[attachment_count++] = context->aa_color_image_views[i];
    fb_attachments[attachment_count++] = context->image_views[i];
    if (context->enable_depth)
      fb_attachments[attachment_count++] = context->depth_image_views[i];

    vk_framebuffer_create_info_t framebuffer_create_info = {0};
    framebuffer_create_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    framebuffer_create_info.renderPass = context->render_pass;
    framebuffer_create_info.attachmentCount = attachment_count;
    framebuffer_create_info.pAttachments = fb_attachments;
    framebuffer_create_info.width = context->extent.width;
    framebuffer_create_info.height = context->extent.height;
    framebuffer_create_info.layers = 1;

    vk_result_t res;
    if ((res = vkCreateFramebuffer(context->device, &framebuffer_create_info,
                                   null, &context->framebuffers[i])) !=
        VK_SUCCESS) {
      butter_log_error("Could not create framebuffer: %d", res);
      return false;
    }
  }

  return true;
}

//
//
//

/**
 * @brief Creates the per-image and per-slot synchronization primitives.
 * @details Creates one rendering finished semaphore per swapchain image and one
 * image available semaphore per in-flight slot, then either a timeline
 * semaphore with its value reset to zero, or one in-flight fence per slot
 * created already signalled.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context with @c image_count and
 * @c frames_in_flight resolved.
 *
 * @return true on success, false on error.
 */
static b32 butter_create_sync_primitives(butter_context_t *context) {
  vk_result_t res;
  b32 timeline = (context->available_vulkan_features &
                  BUTTER_FEATURE_TIMELINE_SEMAPHORE) != 0;

  vk_semaphore_create_info_t semaphore_info = {0};
  semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

  context->rendering_finished = arena_alloc_zeroed(
      context->swapchain_arena, vk_semaphore_t, context->image_count);
  context->image_available = arena_alloc_zeroed(
      context->swapchain_arena, vk_semaphore_t, context->frames_in_flight);

  for (u32 i = 0; i < context->image_count; i++)
    if ((res = vkCreateSemaphore(context->device, &semaphore_info, null,
                                 &context->rendering_finished[i])) !=
        VK_SUCCESS) {
      butter_log_error("Could not create rendering finished semaphore: %d",
                       res);
      return false;
    }

  for (u32 i = 0; i < context->frames_in_flight; i++)
    if ((res = vkCreateSemaphore(context->device, &semaphore_info, null,
                                 &context->image_available[i])) != VK_SUCCESS) {
      butter_log_error("Could not create image available semaphore: %d", res);
      return false;
    }

  if (timeline) {
#ifdef VK_API_VERSION_1_2
    vk_semaphore_type_create_info_t semaphore_type_info = {0};
    semaphore_type_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    semaphore_type_info.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    semaphore_type_info.initialValue = 0;

    vk_semaphore_create_info_t timeline_info = {0};
    timeline_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    timeline_info.pNext = &semaphore_type_info;

    if ((res = vkCreateSemaphore(context->device, &timeline_info, null,
                                 &context->timeline_semaphore)) != VK_SUCCESS) {
      butter_log_error("Could not create timeline semaphore: %d", res);
      return false;
    }

    context->timeline_value = 0;
#else
    butter_log_fatal(
        "Timeline semaphores requested but Vulkan 1.2 unavailable");
    return false;
#endif
  } else {
    vk_fence_create_info_t fence_info = {0};
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    context->in_flight_fences = arena_alloc_zeroed(
        context->swapchain_arena, vk_fence_t, context->frames_in_flight);

    for (u32 i = 0; i < context->frames_in_flight; i++)
      if ((res = vkCreateFence(context->device, &fence_info, null,
                               &context->in_flight_fences[i])) != VK_SUCCESS) {
        butter_log_error("Could not create in flight fence: %d", res);
        return false;
      }
  }

  return true;
}

//
//
//

/**
 * @brief Allocates the frame command buffers.
 * @details Allocates one primary command buffer per in-flight slot from the
 * context command pool into swapchain-arena memory. Does nothing and succeeds
 * when the context has no command pool.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context with @c frames_in_flight
 * resolved.
 *
 * @return true on success, false on error.
 */
static b32 butter_create_command_buffers(butter_context_t *context) {
  if (context->cmd_pool == VK_NULL_HANDLE)
    return true;

  vk_command_buffer_allocate_info_t alloc_info = {0};
  alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  alloc_info.commandPool = context->cmd_pool;
  alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  alloc_info.commandBufferCount = context->frames_in_flight;

  context->cmds = arena_alloc_zeroed(
      context->swapchain_arena, vk_command_buffer_t, context->frames_in_flight);

  vk_result_t res =
      vkAllocateCommandBuffers(context->device, &alloc_info, context->cmds);
  if (res != VK_SUCCESS) {
    butter_log_error("Could not allocate command buffers: %d", res);
    return false;
  }

  return true;
}

//
//
//

/**
 * @brief Creates the effect descriptor pools.
 * @details Creates one descriptor pool per in-flight slot for effect
 * descriptors, sized for combined image sampler descriptors with individual
 * set freeing, and records the pool count. Does nothing and succeeds when the
 * context has no in-flight slots.
 *
 * @param context The butter context.
 *
 * @pre @c context must be a valid butter context with @c frames_in_flight
 * resolved.
 *
 * @return true on success, false on error.
 */
static b32 butter_create_effect_pools(butter_context_t *context) {
  if (context->frames_in_flight == 0)
    return true;

  context->effect_pools =
      arena_alloc_zeroed(context->swapchain_arena, vk_descriptor_pool_t,
                         context->frames_in_flight);
  context->effect_pool_cap = context->frames_in_flight;

  vk_descriptor_pool_size_t pool_size = {0};
  pool_size.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  pool_size.descriptorCount = BUTTER_EFFECT_POOL_SAMPLERS;

  vk_descriptor_pool_create_info_t pool_info = {0};
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
  pool_info.maxSets = BUTTER_EFFECT_POOL_MAX_SETS;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;

  for (u32 i = 0; i < context->frames_in_flight; i++)
    if (vkCreateDescriptorPool(context->device, &pool_info, null,
                               &context->effect_pools[i]) != VK_SUCCESS) {
      butter_log_error("Could not create effect descriptor pool");
      return false;
    }

  return true;
}

//
//
//

void butter_destroy_swapchain_resources(butter_context_t *context) {
  butter_destroy_framebuffers(context);
  butter_destroy_aa_resources(context);
  butter_destroy_depth_resources(context);
  butter_destroy_sync_primitives(context);
  butter_destroy_command_buffers(context);
  butter_destroy_effect_pools(context);

  if (context->image_views) {
    for (u32 i = 0; i < context->image_count; i++)
      if (context->image_views[i] != VK_NULL_HANDLE) {
        butter_log_debug("Destroying image view %p at index %d",
                         context->image_views, i);
        vkDestroyImageView(context->device, context->image_views[i], null);
        context->image_views[i] = VK_NULL_HANDLE;
      }
    context->image_count = 0;
    context->image_views = null;
  }
}

b32 butter_recreate_render_resources(butter_context_t *context) {
  vk_result_t res = vkDeviceWaitIdle(context->device);
  if (res != VK_SUCCESS)
    butter_log_error("Could not wait for device idle");

  butter_destroy_framebuffers(context);
  butter_destroy_aa_resources(context);
  butter_destroy_depth_resources(context);
  arena_clear(context->attachment_arena);

  if (context->render_pass) {
    vkDestroyRenderPass(context->device, context->render_pass, null);
    context->render_pass = VK_NULL_HANDLE;
  }

  if (context->render_pass_load) {
    vkDestroyRenderPass(context->device, context->render_pass_load, null);
    context->render_pass_load = VK_NULL_HANDLE;
  }

  if (context->render_pass_noclear) {
    vkDestroyRenderPass(context->device, context->render_pass_noclear, null);
    context->render_pass_noclear = VK_NULL_HANDLE;
  }

  if (context->render_pass_target) {
    vkDestroyRenderPass(context->device, context->render_pass_target, null);
    context->render_pass_target = VK_NULL_HANDLE;
  }

  context->aa_samples = butter_aa_resolve_budgeted(context);
  if (!butter_create_render_passes(context))
    return false;
  if (!butter_create_aa_resources(context))
    return false;
  if (context->enable_depth && !butter_create_depth_resources(context))
    return false;
  if (!butter_create_framebuffers(context))
    return false;
  if (!butter_rebuild_targets(context))
    return false;

  return true;
}

b32 butter_create_swapchain(butter_context_t *context, u32 latency_cap,
                            u32 desired_width, u32 desired_height) {
  butter_log_debug("Creating swapchain");
  arena_clear(context->swapchain_arena);
  arena_clear(context->attachment_arena);

  vk_surface_capabilities_khr_t caps;
  vk_result_t res = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
      context->physical_device, context->surface, &caps);
  if (res != VK_SUCCESS)
    butter_log_error("Could not get surface capabilities");

  vk_present_mode_khr_t chosen_mode = context->available_modes[0]; // fallback
  if (context->vsync) {
    for (u32 i = 0; i < context->available_mode_count; i++)
      if (context->available_modes[i] == VK_PRESENT_MODE_FIFO_KHR) {
        chosen_mode = VK_PRESENT_MODE_FIFO_KHR;
        break;
      }
  } else {
    for (u32 i = 0; i < context->available_mode_count; i++)
      if (context->available_modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) {
        chosen_mode = VK_PRESENT_MODE_MAILBOX_KHR;
        break;
      }

    if (chosen_mode != VK_PRESENT_MODE_MAILBOX_KHR)
      for (u32 i = 0; i < context->available_mode_count; i++)
        if (context->available_modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) {
          chosen_mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
          break;
        }
  }

  if (!context->format) {
    u32 format_count = 0;
    res = vkGetPhysicalDeviceSurfaceFormatsKHR(
        context->physical_device, context->surface, &format_count, null);
    if (res != VK_SUCCESS)
      butter_log_error("Could not get surface format count");

    vk_surface_format_khr_t *formats = arena_alloc_zeroed(
        context->arena, vk_surface_format_khr_t, format_count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(
        context->physical_device, context->surface, &format_count, formats);
    if (res != VK_SUCCESS)
      butter_log_error("Could not get surface formats");

    context->format = formats[0].format;
    for (u32 i = 0; i < format_count; i++)
      if (formats[i].format == VK_FORMAT_B8G8R8A8_SRGB &&
          formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
        context->format = formats[i].format;
        break;
      }
  }

  b32 caps_extent = caps.currentExtent.width != UINT32_MAX &&
                    caps.currentExtent.height != UINT32_MAX;
  if (caps_extent) {
    context->extent = caps.currentExtent;
  } else if (desired_width > 0 && desired_height > 0) {
    context->extent.width = desired_width;
    context->extent.height = desired_height;
  } else {
    context->extent.width = 800;
    context->extent.height = 600;
  }

  context->extent.width = MIN(context->extent.width, caps.maxImageExtent.width);
  context->extent.height =
      MIN(context->extent.height, caps.maxImageExtent.height);

  if (context->max_render_width > 0)
    context->extent.width =
        MIN(context->extent.width, context->max_render_width);
  if (context->max_render_height > 0)
    context->extent.height =
        MIN(context->extent.height, context->max_render_height);

  context->extent.width = MAX(context->extent.width, caps.minImageExtent.width);
  context->extent.height =
      MAX(context->extent.height, caps.minImageExtent.height);

  if (context->extent.width == 0)
    context->extent.width = 800;
  if (context->extent.height == 0)
    context->extent.height = 600;

  u32 image_count = caps.minImageCount;
  if (caps.maxImageCount > 0 && image_count > caps.maxImageCount)
    image_count = caps.maxImageCount;

  context->latency_cap = latency_cap;

  pthread_mutex_lock(&context->aa_mutex);
  context->aa_samples = butter_aa_resolve_budgeted(context);
  pthread_mutex_unlock(&context->aa_mutex);

  if (context->render_pass &&
      context->render_pass_samples != context->aa_samples) {
    vkDestroyRenderPass(context->device, context->render_pass, null);
    context->render_pass = VK_NULL_HANDLE;

    if (context->render_pass_load) {
      vkDestroyRenderPass(context->device, context->render_pass_load, null);
      context->render_pass_load = VK_NULL_HANDLE;
    }

    if (context->render_pass_noclear) {
      vkDestroyRenderPass(context->device, context->render_pass_noclear, null);
      context->render_pass_noclear = VK_NULL_HANDLE;
    }

    if (context->render_pass_target) {
      vkDestroyRenderPass(context->device, context->render_pass_target, null);
      context->render_pass_target = VK_NULL_HANDLE;
    }
  }

  vk_swapchain_create_info_khr_t swapchain_create_info = {0};
  swapchain_create_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
  swapchain_create_info.surface = context->surface;
  swapchain_create_info.minImageCount = image_count;
  swapchain_create_info.imageFormat = context->format;
  swapchain_create_info.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
  swapchain_create_info.imageExtent = context->extent;
  swapchain_create_info.imageArrayLayers = 1;
  swapchain_create_info.imageUsage =
      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  swapchain_create_info.preTransform = caps.currentTransform;
  swapchain_create_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
  swapchain_create_info.presentMode = chosen_mode;
  swapchain_create_info.clipped = VK_TRUE;
  swapchain_create_info.oldSwapchain = context->swapchain;

  vk_swapchain_khr_t new_swapchain;
  if ((res = vkCreateSwapchainKHR(context->device, &swapchain_create_info, null,
                                  &new_swapchain)) != VK_SUCCESS) {
    butter_log_error("Could not create swapchain: %d", res);
    return false;
  }

  if (context->swapchain != VK_NULL_HANDLE)
    vkDestroySwapchainKHR(context->device, context->swapchain, null);
  context->swapchain = new_swapchain;

  if ((res = vkGetSwapchainImagesKHR(context->device, context->swapchain,
                                     &image_count, null)) != VK_SUCCESS)
    butter_log_error("Could not get swapchain images count");

  context->image_count = image_count;
  u32 frame_depth = latency_cap > 0 && latency_cap != UINT32_MAX
                        ? MIN(image_count, latency_cap)
                        : image_count;
  context->frames_in_flight = MAX(frame_depth, 1u);

  context->images =
      arena_alloc_zeroed(context->swapchain_arena, vk_image_t, image_count);
  if ((res = vkGetSwapchainImagesKHR(context->device, context->swapchain,
                                     &image_count, context->images)) !=
      VK_SUCCESS)
    butter_log_error("Could not get swapchain images");

  context->image_views = arena_alloc_zeroed(
      context->swapchain_arena, vk_image_view_t, context->image_count);

  vk_image_view_create_info_t image_view_create_info = {0};
  image_view_create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  image_view_create_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  image_view_create_info.format = context->format;
  image_view_create_info.subresourceRange.aspectMask =
      VK_IMAGE_ASPECT_COLOR_BIT;
  image_view_create_info.subresourceRange.levelCount = 1;
  image_view_create_info.subresourceRange.layerCount = 1;

  for (u32 i = 0; i < context->image_count; i++) {
    image_view_create_info.image = context->images[i];

    butter_log_debug("Creating image view at index %d", i);
    if ((res = vkCreateImageView(context->device, &image_view_create_info, null,
                                 &context->image_views[i])) != VK_SUCCESS) {
      context->image_count = 0;
      context->images = null;
      context->framebuffers = null;
      butter_log_error("Could not create image view at index %d: %d", i, res);
      return false;
    }
  }

  if (!butter_create_aa_resources(context))
    return false;

  if (context->enable_depth && !butter_create_depth_resources(context))
    return false;

  if (!context->render_pass && !butter_create_render_passes(context))
    return false;

  if (!butter_create_framebuffers(context))
    return false;

  if (!butter_ensure_dynamic_buffers(context))
    return false;

  if (!butter_create_sync_primitives(context))
    return false;

  if (!butter_create_command_buffers(context))
    return false;

  if (!butter_create_effect_pools(context))
    return false;

  if (!butter_rebuild_targets(context))
    return false;

  context->swapchain_fresh = true;
  return true;
}

vk_result_t butter_update_surface(butter_context_t *context, u32 latency_cap,
                                  u32 desired_width, u32 desired_height) {
  vk_result_t res = vkDeviceWaitIdle(context->device);
  if (res != VK_SUCCESS)
    butter_log_error("Could not wait for device idle");

  butter_destroy_swapchain_resources(context);

  if (!butter_create_swapchain(context, latency_cap, desired_width,
                               desired_height)) {
    butter_log_debug("Could not create swapchain, probably out of date");
    return VK_ERROR_OUT_OF_DATE_KHR;
  }

  context->in_flight_frame_slot = 0;
  return VK_SUCCESS;
}
