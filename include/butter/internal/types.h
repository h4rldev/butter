#ifndef BUTTER_INTERNAL_TYPES_H
#define BUTTER_INTERNAL_TYPES_H

/***********************************/

#include <vulkan/vulkan.h>

#ifdef BUTTER_X11
#include <xcb/xcb.h>

#include <vulkan/vulkan_xcb.h>
#endif

#ifdef BUTTER_WAYLAND
#include <wayland-client.h>

#include <vulkan/vulkan_wayland.h>
#endif

#include <htils/arena.h>
#include <htils/atomic_types.h>
#include <htils/darray.h>
#include <htils/thread.h>

#include <butter/internal/vk_types.h>

/***********************************/

#define BUTTER_FEATURE_TIMELINE_SEMAPHORE (1 << 0)
#define BUTTER_FEATURE_SYNCHRONIZATION_2 (1 << 1)
#define BUTTER_FEATURE_PUSH_DESCRIPTORS (1 << 2)
#define BUTTER_FEATURE_MEMORY_BUDGET (1 << 3)
#define BUTTER_FEATURE_PRESENT_WAIT (1 << 4)

struct butter_pipeline_retained;

/**
 * @brief One created pipeline with the layout and manifest needed to rebuild
 * it.
 */
struct butter_pipeline {
  vk_pipeline_layout_t layout; /**< Pipeline layout built from the descriptor
                                  set layouts and push constant ranges. */
  vk_pipeline_t pipeline;      /**< The Vulkan pipeline handle. */
  b32 uses_descriptors;        /**< True when the pipeline declares at least one
                                  descriptor set layout; draws then bind set 0 first.
                                */
  vk_descriptor_set_layout_t
      set_layout0; /**< Descriptor set layout of set 0, kept for the per-draw
                      bind and rebuilds. */
  vk_shader_stage_flags_mask_t
      push_constant_stage_flags; /**< OR of every declared push constant range's
                                    stage flags; zero means the pipeline takes
                                    no push constants. */
  struct butter_pipeline_retained
      *retained; /**< Copy of the description the pipeline was built from, so it
                    can be rebuilt without the caller keeping it alive. */
};

/**
 * @brief The frame currently being recorded, handed to the draw callback.
 */
struct butter_frame {
  vk_command_buffer_t cmd; /**< Command buffer the frame is recorded into. */
  vk_framebuffer_t fb;     /**< Framebuffer the frame renders into. */
  vk_extent2d_t extent;    /**< Size of that framebuffer in pixels. */
  vk_render_pass_t rp;     /**< Render pass the frame is inside. */
  u64 frame_start_ns; /**< Monotonic start time of the frame, used for pacing
                         and CPU timing. */
  u32 image_index;    /**< Index of the swapchain image being rendered. */
};

enum butter_shader_stage {
  BUTTER_STAGE_VERTEX,
  BUTTER_STAGE_TESSELLATION_CONTROL,
  BUTTER_STAGE_TESSELLATION_EVALUATION,
  BUTTER_STAGE_GEOMETRY,
  BUTTER_STAGE_FRAGMENT,
  BUTTER_STAGE_MAX
};

/**
 * @brief A shader module registered for pipeline builds.
 */
struct butter_shader {
  const cstr *name; /**< Registry key the shader is looked up by. */
  enum butter_shader_stage
      stage;        /**< Pipeline stage its module is created for. */
  const void *code; /**< SPIR-V bytecode. */
  const vk_specialization_info_t
      *spec; /**< Specialization info applied to the module, or null. */
  const cstr *entry_point; /**< Entry point name inside the module. */
  u64 code_size;           /**< Size of @c code in bytes. */
};

/**
 * @brief A buffer and the memory bound to it.
 */
struct butter_buffer {
  vk_buffer_t handle;        /**< Vulkan buffer handle. */
  vk_device_memory_t memory; /**< Memory bound to the buffer. */
  u64 size;                  /**< Size in bytes. */
  void *mapped; /**< Persistent host pointer, or null when the memory is not
                   host visible. */
};

/**
 * @brief A descriptor set paired with the layout it came from.
 */
struct butter_descriptor_set {
  vk_descriptor_set_t set;           /**< The descriptor set handle. */
  vk_descriptor_set_layout_t layout; /**< Layout the set was allocated from. */
};

/**
 * @brief A sampled image with its view, memory, sampler and upload state.
 */
struct butter_texture {
  vk_image_t image;          /**< The image. */
  vk_image_view_t view;      /**< Image view used for sampling. */
  vk_device_memory_t memory; /**< Memory bound to the image. */
  u32 width;                 /**< Width in pixels. */
  u32 height;                /**< Height in pixels. */
  u32 mip_levels;            /**< Mip levels in the image (1 = none). */
  vk_format_t format;        /**< Image format. */
  struct butter_descriptor_set
      descriptor_set; /**< Set 0 holding this texture's combined image sampler
                         binding. */
  vk_descriptor_pool_t descriptor_pool; /**< Pool the set was allocated from. */
  vk_sampler_t sampler; /**< Sampler bound alongside the view. */

  atomic_b32 is_upload;     /**< True while the upload thread owns the texture's
                               contents. */
  atomic_b32 upload_ready;  /**< Set once the upload finished; the texture is
                               safe to draw. */
  atomic_b32 upload_failed; /**< Set when the upload failed; the texture stays
                               unusable. */
  atomic_b32
      upload_cancelled; /**< Set by a destructor while an upload is in flight,
                           so the upload thread drops the texture. */
};

/**
 * @brief Growth-tracked array of registered shaders.
 */
struct butter_shader_registry {
  struct butter_shader *shaders; /**< Registered shaders. */
  u32 capacity;                  /**< Allocated slots. */
  u32 count;                     /**< Slots in use. */
};

/**
 * @brief One live texture and the id it was registered under.
 */
struct butter_texture_registry_entry {
  struct butter_texture *texture; /**< The texture. */
  u32 id; /**< Id returned to the consumer by the create call. */
};

/**
 * @brief Dense array of live textures with stable ids.
 */
struct butter_texture_registry {
  struct butter_texture_registry_entry *entries; /**< Live entries. */
  u32 capacity;                                  /**< Allocated slots. */
  u32 count;                                     /**< Slots in use. */
  u32 next_id; /**< Id handed out to the next registered texture; never reused.
                */
};

/**
 * @brief A texture upload queued for the upload thread.
 */
typedef struct {
  struct butter_texture *texture; /**< Destination texture. */
  struct butter_buffer
      staging_buffer; /**< Host-visible buffer the rows are packed into. */
  i32 offset_x;       /**< Destination x of the copied region. */
  i32 offset_y;       /**< Destination y of the copied region. */
  u32 region_width;   /**< Width of the copied region. */
  u32 region_height;  /**< Height of the copied region. */
  b32 ready;          /**< Set by the upload thread when the copy is ready to be
                         submitted. */
  b32 failed;    /**< Set when the copy could not be prepared; the texture is
                    marked failed. */
  b32 cancelled; /**< Set when the texture was destroyed before the copy ran. */
} butter_upload_t;

/**
 * @brief Consumer-supplied init parameters.
 */
struct butter_init_config {
  const cstr *app_name;      /**< Application name passed to Vulkan. */
  b32 use_validation_layers; /**< Enable the validation layer when it is
                                available. */
  u32 latency_cap; /**< Maximum frames in flight; 0 means butter's default, @c
                      UINT32_MAX means no cap. */
  u32 width;       /**< Initial width in pixels. */
  u32 height;      /**< Initial height in pixels. */
  u64 dynamic_vbo_size; /**< Bytes for the per-frame vertex arena; 0 means the
                           default. */
  u64 dynamic_ibo_size; /**< Bytes for the per-frame index arena; 0 means the
                           default. */
  const cstr *pipeline_cache_path; /**< Where to read and write the pipeline
                                      cache; null means no cache file. */
  b32 enable_depth; /**< Create depth resources and a depth-tested render pass.
                     */
  u32 aa_mode; /**< Requested anti-aliasing mode (see @ref butter_aa_mode). */
  u32 aa_samples; /**< Requested sample count for MSAA; 0 means pick the best
                     available. */
  u32 max_render_width;  /**< Upper bound applied to the swapchain and AA target
                            widths. */
  u32 max_render_height; /**< Upper bound applied to the swapchain and AA target
                            heights. */
  u64 aa_vram_budget;    /**< VRAM budget the AA sample count is chosen under; 0
                            means the built-in 256 MiB default. */
};

typedef void (*butter_draw_callback_t)(vk_command_buffer_t cmd,
                                       const struct butter_frame *frame,
                                       void *userdata);

/**
 * @brief Atomics shared between the render thread and the reader of @ref
 * butter_get_stats.
 */
typedef struct butter_stats_state {
  vk_query_pool_t
      timestamp_pool; /**< Query pool holding the frame's timestamp pair. */
  atomic_f32 timestamp_period_ns;  /**< Nanoseconds per timestamp tick, from the
                                      device limits. */
  atomic_b32 timestamps_supported; /**< False when the timestamp query could not
                                      be created. */
  atomic_b32 stats_valid; /**< True once a completed frame's timestamps have
                             been read back. */
  atomic_f32 last_cpu_frame_ms; /**< CPU time of the last completed frame. */
  atomic_f32 last_gpu_frame_ms; /**< GPU time of the last completed frame. */
  atomic_f32 last_frame_rate; /**< Frames per second measured over the last rate
                                 window. */
  atomic_u64 last_frame_start_ns; /**< Monotonic start of the last frame, used
                                     for pacing. */
  atomic_u64 vram_total;          /**< Total device-local heap size in bytes. */
  atomic_u64 vram_used;           /**< Device-local heap in use, in bytes. */
  atomic_u64 vram_budget;       /**< Driver-reported budget for the device-local
                                   heaps, in bytes. */
  atomic_b32 vram_budget_valid; /**< True when the budget query is available on
                                   this device. */
  u32 draws_frame; /**< Draws submitted by the frame in progress, reset in @ref
                      butter_begin_frame. */
  atomic_u32 last_draws; /**< Draws submitted by the last completed frame. */
  atomic_u32 fps_frame_count; /**< Frames counted in the current rate window. */
  atomic_u64 fps_window_start_ns; /**< Start of the current rate window. */
} butter_stats_state_t;

enum butter_aa_mode {
  BUTTER_AA_NONE,
  BUTTER_AA_MSAA,
  BUTTER_AA_MODE_MAX,
};

/**
 * @brief An offscreen render target, optionally following the frame size.
 */
struct butter_target {
  u32 width;   /**< Width in pixels; ignored when @c follow_width is set. */
  u32 height;  /**< Height in pixels; ignored when @c follow_height is set. */
  u32 samples; /**< Sample count of the MSAA colour image; 1 means no MSAA. */
  b32 follow_width;  /**< True when the width follows the frame width scaled by
                        @c scale. */
  b32 follow_height; /**< True when the height follows the frame height scaled
                        by @c scale. */
  f32 scale;         /**< Fraction of the frame size this target follows at. */
  vk_framebuffer_t framebuffer;  /**< Framebuffer the target renders into. */
  struct butter_texture texture; /**< Colour attachment, also the sampled image
                                    other passes read. */
  vk_image_t
      msaa_image; /**< Multisample colour image resolved into @c texture. */
  vk_image_view_t msaa_view; /**< View of the multisample colour image. */
  vk_device_memory_t
      msaa_memory;        /**< Memory bound to the multisample colour image. */
  vk_image_t depth_image; /**< Depth attachment. */
  vk_image_view_t depth_view;      /**< View of the depth attachment. */
  vk_device_memory_t depth_memory; /**< Memory bound to the depth attachment. */
  struct butter_target *next; /**< Next target in the context's target list. */
};

/**
 * @brief The butter render context.
 * @details Owns the Vulkan instance, device, surface, swapchain, and every
 * per-context resource. The draw callback, render thread, dynamic buffers,
 * texture/shader registries and stats all hang off it.
 *
 * The index spaces exist and are NOT interchangable, even though their arrays
 * are often the same length:
 * - @c in_flight_frame_slot: (0..frames_in_flight-1). Indexes per-frame
 * resources: cmds, in_flight_fences, image_available, and the dynamic
 * vbos/ibos. Advances each submitted frame, wrapping modulo frames_in_flight.
 * - @c image_index: (returned by acquire): the swapchain image actually being
 * rendered (0..image_count-1). Indexes per-image resources: images,
 * image_views, framebuffers, and rendering_finished (which gates present).
 *
 * @c frames_in_flight is derived (= min(latency_cap, image_count)); you cannot
 * render more frames ahead than there are swapchain images.
 */
typedef struct butter_context {
  vk_instance_t instance;        /**< Vulkan instance owning the device. */
  u32 available_vulkan_features; /**< BUTTER_FEATURE_* bits this instance and
                                    device support. */
  u32 driver_version;            /**< Driver version, as Vulkan reports it. */

  vk_physical_device_t physical_device; /**< Physical device chosen at init. */
  vk_device_t device;                   /**< Logical device. */
  vk_queue_t queue; /**< Queue used for rendering and present. */
  vk_pipeline_cache_t pipeline_cache; /**< Pipeline cache, persisted when a path
                                         is configured. */
  u32 queue_family;                   /**< Family index @c queue belongs to. */

  vk_surface_khr_t
      surface; /**< Window surface built from the backend handle. */
  vk_swapchain_khr_t swapchain; /**< Swapchain currently presenting. */
  vk_format_t format;           /**< Format the swapchain and targets use. */
  vk_extent2d_t extent;     /**< Current swapchain extent, in device pixels. */
  u32 image_count;          /**< Number of swapchain images. */
  u32 frames_in_flight;     /**< Frames that may be outstanding. */
  u32 in_flight_frame_slot; /**< Slot the next frame uses; see the index notes
                               above. */

  const cstr
      *pipeline_cache_path; /**< Cache file path, or null for no cache. */

  vk_image_t *images;             /**< Swapchain image per index. */
  vk_image_view_t *image_views;   /**< View per swapchain image. */
  vk_framebuffer_t *framebuffers; /**< Framebuffer per swapchain image. */

  vk_image_t *depth_images;           /**< Depth image per swapchain image. */
  vk_image_view_t *depth_image_views; /**< View per depth image. */
  vk_device_memory_t *depth_memories; /**< Memory bound to each depth image. */
  b32 enable_depth; /**< False when the swapchain is built without a depth
                       attachment. */

  vk_render_pass_t render_pass; /**< Pass that clears the colour attachment. */
  vk_render_pass_t
      render_pass_load; /**< Pass that loads the colour attachment. */
  vk_render_pass_t render_pass_noclear; /**< Pass that leaves the colour
                                           attachment undefined. */
  vk_render_pass_t
      render_pass_target;  /**< Pass for offscreen target framebuffers. */
  u32 render_pass_samples; /**< Sample count the passes were built for. */

  vk_fence_t *in_flight_fences;    /**< Fence per in-flight slot, used when the
                                      timeline semaphore is unavailable. */
  vk_semaphore_t *image_available; /**< Acquire semaphore per in-flight slot. */
  vk_semaphore_t
      *rendering_finished; /**< Present semaphore per swapchain image. */

  vk_semaphore_t timeline_semaphore; /**< Serialises frame completion, or
                                        VK_NULL_HANDLE when unavailable. */
  u64 timeline_value; /**< Timeline value of the last submitted frame. */

  u64 present_id; /**< Last present id handed to VK_KHR_present_wait. */
  pfn_vk_wait_for_present_khr_t
      wait_for_present; /**< Present-wait entry point, or
                           null when unsupported. */
  b32 swapchain_fresh;  /**< True until the first present after a swapchain
                           recreation. */

  vk_command_pool_t
      cmd_pool; /**< Pool the per-frame command buffers come from. */
  vk_command_buffer_t *cmds;    /**< Command buffer per in-flight slot. */
  vk_clear_value_t clear_color; /**< Colour the frame clear uses. */
  b32 frame_clear;              /**< Whether the frame pass clears the colour
                                   attachment. */

  vk_descriptor_pool_t *effect_pools; /**< Effect descriptor pool per in-flight
                                         slot. */
  u32 effect_pool_cap; /**< Number of entries in @c effect_pools. */

  vk_framebuffer_t
      pass_framebuffer; /**< Framebuffer of the currently open pass. */
  u32 pass_image_index; /**< Swapchain image the open pass renders to. */
  u32 pass_depth;       /**< Nesting depth of the open passes. */

  struct butter_target *pass_target; /**< Target of the open pass, or null when
                                        it renders to the swapchain. */
  vk_extent2d_t pass_extent;         /**< Extent of the open pass. */
  struct butter_target *targets;     /**< Offscreen target list. */

  vk_present_mode_khr_t
      *available_modes;     /**< Present modes the surface reports. */
  u32 available_mode_count; /**< Number of entries in @c available_modes. */

  htils_thread_t render_thread; /**< Thread that renders frames. */
  htils_mutex_t render_mutex;   /**< Guards the render thread handshake. */
  htils_cond_t frame_ready;     /**< Signalled when a frame may start. */
  htils_cond_t frame_done; /**< Signalled when a frame has been submitted. */

  atomic_b32 render_running;  /**< True while the render thread is alive. */
  atomic_b32 frame_requested; /**< Set by @ref butter_request_frame. */
  atomic_b32 frame_completed; /**< Set when the last frame finished. */
  atomic_b32 vsync;           /**< Whether vsync pacing is requested. */
  atomic_f32
      target_refresh_rate; /**< Frame-rate cap in fps; 0 means unlimited. */

  arena_t *arena;        /**< Persistent arena for the context itself. */
  arena_t *render_arena; /**< Arena reset every frame. */
  arena_t
      *swapchain_arena; /**< Arena holding swapchain-generation resources. */
  arena_t *attachment_arena; /**< Arena holding attachment resources. */

  butter_draw_callback_t draw_callback; /**< Consumer draw callback. */
  void *draw_userdata;                  /**< Userdata passed to the callback. */

  butter_stats_state_t
      stats; /**< Atomics published through @ref butter_get_stats. */

  u32 pending_width;   /**< Width the next swapchain recreation targets. */
  u32 pending_height;  /**< Height the next swapchain recreation targets. */
  b32 resize_pending;  /**< True when a swapchain recreation is due. */
  b32 swapchain_dirty; /**< True when the swapchain is out of date. */

  htils_thread_t upload_thread; /**< Thread that uploads texture data. */
  htils_mutex_t upload_mutex;   /**< Guards the upload queue. */
  htils_cond_t upload_ready;    /**< Signalled when an upload is queued. */
  b32 upload_thread_running;    /**< True while the upload thread is alive. */

  butter_upload_t *upload_queue; /**< Ring of pending texture uploads. */
  u32 upload_queue_cap;          /**< Capacity of @c upload_queue. */
  u32 upload_queue_head;         /**< Index of the oldest pending upload. */
  u32 upload_queue_tail;         /**< Index the next upload is written at. */

  vk_command_pool_t upload_pool_async; /**< Pool for upload-thread commands. */
  vk_command_pool_t upload_pool_sync;  /**< Pool for synchronous uploads. */

  struct butter_buffer *dynamic_vbos; /**< Dynamic vertex buffer per in-flight
                                         slot. */
  u32 dynamic_vbo_size;   /**< Size of one dynamic vertex buffer, in bytes. */
  u64 dynamic_vbo_offset; /**< Write offset into the current vertex buffer. */

  struct butter_buffer *dynamic_ibos; /**< Dynamic index buffer per in-flight
                                         slot. */
  u32 dynamic_ibo_size;   /**< Size of one dynamic index buffer, in bytes. */
  u64 dynamic_ibo_offset; /**< Write offset into the current index buffer. */

  u32 dynamic_cap; /**< Number of entries in the dynamic buffer arrays. */

  struct butter_shader_registry
      *shader_registry; /**< Registered shader programs. */

  struct butter_pipeline **pipelines; /**< Registered pipelines. */
  u32 pipeline_count;                 /**< Number of registered pipelines. */
  u32 pipeline_cap;                   /**< Capacity of @c pipelines. */

  u32 aa_mode;                /**< Active anti-aliasing mode. */
  u32 aa_samples;             /**< Sample count in use; 1 means no MSAA. */
  u32 aa_requested_samples;   /**< Sample count the consumer asked for. */
  u32 aa_color_sample_counts; /**< Bitmask of the sample counts the colour
                                 format supports. */
  u32 aa_max_samples;     /**< Highest supported sample count; 1 when none. */
  atomic_b32 aa_dirty;    /**< Set when the sample count must be re-resolved. */
  htils_mutex_t aa_mutex; /**< Guards the AA resources. */

  u32 max_render_width;  /**< Largest render width the swapchain may take. */
  u32 max_render_height; /**< Largest render height the swapchain may take. */
  u64 aa_vram_budget;    /**< VRAM budget AA sample resolution stays under; 0
                            disables the limit (init always sets a non-zero value).
                          */

  vk_image_t *aa_color_images; /**< Multisample colour image per swapchain
                                  image. */
  vk_image_view_t
      *aa_color_image_views; /**< View per multisample colour image. */
  vk_device_memory_t *aa_color_memories; /**< Memory bound to each multisample
                                            colour image. */

  struct butter_texture_registry texture_registry; /**< Registered textures. */
  vk_descriptor_pool_t
      *texture_descriptor_pools;     /**< Texture descriptor pools. */
  u32 texture_descriptor_pool_count; /**< Number of entries in @c
                                        texture_descriptor_pools. */
  htils_mutex_t
      texture_descriptor_mutex; /**< Guards texture descriptor allocation. */
  vk_descriptor_set_layout_t
      texture_descriptor_set_layout; /**< Layout shared by
                                        the texture sets. */
  vk_sampler_t default_sampler; /**< Sampler used when a texture sets none. */
  u32 latency_cap; /**< The latency cap from init, reused on every swapchain
                      recreation. */
} butter_context_t;

#endif // !BUTTER_INTERNAL_TYPES_H
