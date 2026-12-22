#ifndef BUTTER_TYPES_H
#define BUTTER_TYPES_H

/***********************************/

#include <butter/internal/types.h>

/***********************************/

typedef enum {
  BUTTER_LOG_DEBUG,
  BUTTER_LOG_INFO,
  BUTTER_LOG_WARNING,
  BUTTER_LOG_ERROR,
  BUTTER_LOG_FATAL,
} butter_log_level_t;

typedef enum butter_backend {
  BUTTER_BACKEND_XCB,
  BUTTER_BACKEND_WAYLAND,
} butter_backend_t;

typedef struct butter_surface_info {
  butter_backend_t
      backend;   /**< The windowing backend handle and display belong to. */
  void *handle;  /**< The native window handle (an xcb_window_t, or a wl_surface
                  *). */
  void *display; /**< The native display the handle came from (xcb_connection_t
                  * or wl_display *). */
} butter_surface_info_t;

typedef butter_context_t butter_t;
typedef struct butter_frame butter_frame_t;

typedef enum {
  BUTTER_ATTRIB_POSITION_2D, // vec2 (float x, y)
  BUTTER_ATTRIB_POSITION_3D, // vec3
  BUTTER_ATTRIB_UV,          // vec2
  BUTTER_ATTRIB_COLOR,       // vec4 (float r,g,b,a)
  BUTTER_ATTRIB_NORMAL,      // vec3
  BUTTER_ATTRIB_TANGENT,     // vec3
  BUTTER_ATTRIB_MAX
} butter_attribute_type_t;

typedef struct {
  u32 location; /**< The shader input location this attribute feeds. */
  u32 offset;   /**< Byte offset of the attribute inside a vertex. */
  butter_attribute_type_t
      type; /**< The attribute's component count and component type. */
} butter_attribute_t;

typedef enum {
  BUTTER_TOPOLOGY_POINT_LIST,
  BUTTER_TOPOLOGY_LINE_LIST,
  BUTTER_TOPOLOGY_LINE_STRIP,
  BUTTER_TOPOLOGY_TRIANGLE_LIST,
  BUTTER_TOPOLOGY_TRIANGLE_STRIP,
  BUTTER_TOPOLOGY_TRIANGLE_FAN,
  BUTTER_TOPOLOGY_LINE_LIST_ADJ,
  BUTTER_TOPOLOGY_LINE_STRIP_ADJ,
  BUTTER_TOPOLOGY_TRIANGLE_LIST_ADJ,
  BUTTER_TOPOLOGY_TRIANGLE_STRIP_ADJ,
  BUTTER_TOPOLOGY_MAX
} butter_primitive_topology_t;

typedef enum {
  BUTTER_CULL_NONE,
  BUTTER_CULL_FRONT,
  BUTTER_CULL_BACK,
  BUTTER_CULL_BOTH,
  BUTTER_CULL_MAX
} butter_cull_mode_t;

typedef enum {
  BUTTER_POLYGON_MODE_FILL,
  BUTTER_POLYGON_MODE_LINE,
  BUTTER_POLYGON_MODE_POINT,
  BUTTER_POLYGON_MODE_MAX
} butter_polygon_mode_t;

typedef enum {
  BUTTER_BLEND_NONE,
  BUTTER_BLEND_ALPHA,
  BUTTER_BLEND_ADDITIVE,
  BUTTER_BLEND_PREMULTIPLIED,
  BUTTER_BLEND_MULTIPLY,
  BUTTER_BLEND_SCREEN,
  BUTTER_BLEND_MIN,
  BUTTER_BLEND_MAX,
  BUTTER_BLEND_COUNT,
} butter_blend_mode_t;

typedef enum {
  BUTTER_FRONT_FACE_CLOCKWISE,
  BUTTER_FRONT_FACE_COUNTER_CLOCKWISE,
  BUTTER_FRONT_FACE_MAX
} butter_front_face_t;

typedef enum butter_shader_stage butter_shader_stage_t;
typedef struct butter_shader butter_shader_t;

typedef struct {
  butter_shader_t
      *shaders;      /**< The shader stages the pipeline is built from. */
  u64 shaders_count; /**< Number of entries in shaders. */

  const butter_attribute_t
      *attributes;     /**< Vertex attributes the pipeline consumes. */
  u32 attribute_count; /**< Number of entries in attributes. */
  u32 vertex_stride;   /**< Bytes between consecutive vertices. */

  const vk_descriptor_set_layout_t
      *descriptor_set_layouts;     /**< Descriptor set layouts, in set order. */
  u32 descriptor_set_layout_count; /**< Number of entries in
                                      descriptor_set_layouts. */

  const vk_push_constant_range_t
      *push_constant_ranges; /**< Push constant ranges the pipeline declares. */
  u32 push_constant_range_count; /**< Number of entries in push_constant_ranges.
                                  */

  butter_primitive_topology_t
      topology; /**< Primitive topology the pipeline rasterizes. */
  butter_polygon_mode_t polygon_mode; /**< Polygon rasterization mode. */
  butter_cull_mode_t cull_mode;       /**< Which faces are culled. */
  butter_blend_mode_t blend_mode; /**< Colour blending applied to the output. */
  butter_front_face_t
      front_face;  /**< Winding order that counts as front-facing. */
  b32 depth_test;  /**< Whether fragments are depth-tested. */
  b32 depth_write; /**< Whether passing fragments write depth. */
} butter_pipeline_desc_t;

typedef struct butter_pipeline butter_pipeline_t;
typedef struct butter_buffer butter_buffer_t;
typedef struct butter_descriptor_set butter_descriptor_set_t;

typedef struct {
  vk_buffer_t buffer; /**< The buffer the allocation was carved from. */
  u64 offset;         /**< Byte offset of the allocation inside buffer. */
  void *mapped; /**< Host pointer for the allocation, or null when the buffer is
                   not host-visible. */
  b32 ok;       /**< Whether the allocation succeeded. */
} butter_allocation_t;

typedef struct {
  vk_filter_t mag_filter; /**< Filtering used when magnifying. */
  vk_filter_t min_filter; /**< Filtering used when minifying. */
  vk_sampler_mipmap_mode_t
      mipmap_mode; /**< Interpolation between mip levels. */
  vk_sampler_address_mode_t address_mode_u; /**< Addressing along u. */
  vk_sampler_address_mode_t address_mode_v; /**< Addressing along v. */
  vk_sampler_address_mode_t address_mode_w; /**< Addressing along w. */
  f32 max_anisotropy; /**< Anisotropy clamp; 0 or 1 disables anisotropic
                         filtering. */
  f32 max_lod;        /**< Highest mip LOD sampled; VK_LOD_CLAMP_NONE uses every
                         available level. */
  b32 compare_enable; /**< Whether the sampler acts as a comparison sampler. */
  vk_compare_op_t
      compare_op; /**< Comparison used when compare_enable is set. */
} butter_sampler_desc_t;

typedef struct butter_init_config butter_init_config_t;

typedef struct butter_texture butter_texture_t;
typedef struct butter_texture_registry butter_texture_registry_t;
typedef struct butter_texture_registry_entry butter_texture_registry_entry_t;
typedef struct butter_target butter_target_t;

typedef struct {
  u32 width;  /**< Target width in pixels; 0 uses the frame width. */
  u32 height; /**< Target height in pixels; 0 uses the frame height. */
  f32 scale;  /**< Fraction of the frame size used when a dimension is 0; 0
                 means 1.0. */
} butter_target_desc_t;

typedef struct {
  butter_pipeline_t *pipeline; /**< The pipeline the draw uses. */
  vk_buffer_t vertex_buffer;   /**< Vertex buffer bound for the draw. */
  u32 vertex_count;            /**< Number of vertices to draw. */
  u64 vertex_offset; /**< Byte offset of the first vertex inside vertex_buffer.
                      */
  vk_buffer_t index_buffer; /**< Index buffer bound for the draw. */
  u32 index_count;  /**< Number of indices to draw; 0 draws non-indexed. */
  u64 index_offset; /**< Byte offset of the first index inside index_buffer. */
  vk_index_type_t index_type; /**< Width of one index (u16 or u32). */
  const butter_descriptor_set_t *
      descriptor_sets; /**< Descriptor sets bound for the draw, in set order. */
  u32 descriptor_set_count; /**< Number of entries in descriptor_sets. */
  u32 texture_id; /**< Registry id of the texture bound to the draw's own
                     sampler slot; 0 binds none. */

  butter_texture_t *const
      *input_textures; /**< Textures filling the combined image samplers of set
                          0, in binding order. */
  u32 input_texture_count; /**< Number of entries in input_textures. */

  const void *push_constants; /**< Push constant data forwarded before the draw,
                                 or null for none. */
  u32 push_constant_size;     /**< Size of push_constants in bytes. */

  vk_rect2d_t scissor; /**< Clip rectangle for the draw, in device pixels. */
  b32 scissor_enabled; /**< Whether scissor is applied to the draw. */
} butter_draw_cmd_t;

typedef struct {
  f32 cpu_frame_ms;  /**< CPU time spent recording the last frame, in
                        milliseconds. */
  f32 gpu_frame_ms;  /**< GPU time the last frame took, in milliseconds. */
  f32 gpu_usage_pct; /**< gpu_frame_ms as a percentage of the frame budget,
                        clamped to 100. */
  f32 frame_rate;    /**< Frames per second over the last stats window. */
  u32 draws;         /**< Draw commands submitted in the last frame. */
  u64 vram_total;    /**< Device-local heap size in bytes. */
  u64 vram_used;     /**< Device-local bytes in use. */
  u64 vram_budget;   /**< Device-local budget in bytes. */
  b32 memory_budget_valid; /**< Whether the three vram_* values were filled this
                              frame. */
} butter_stats_t;

typedef struct {
  u64 reserved;  /**< Bytes reserved from the OS. */
  u64 committed; /**< Bytes currently committed, header included. */
  u64 used;      /**< Bytes currently handed out, header excluded. */
  u64 peak;      /**< Largest @c used since the arena was created. */
  b32 valid;     /**< False when the arena is not present. */
} butter_arena_stats_t;

typedef struct {
  butter_arena_stats_t context;    /**< Persistent arena given to
                                      @ref butter_init; includes any caller
                                      allocations from the same arena. */
  butter_arena_stats_t swapchain;  /**< Swapchain-generation resources. */
  butter_arena_stats_t attachment; /**< Swapchain attachment resources. */
  butter_arena_stats_t render;     /**< Per-frame arena given to
                                      @ref butter_start_render_thread. */
  butter_arena_stats_t total;      /**< Sum of the valid arenas. */
} butter_memory_stats_t;

typedef enum butter_aa_mode butter_aa_mode_t;

typedef struct {
  u32 color_sample_counts; /**< Whether the three vram_* values were filled this
                              frame. */
  u32 max_samples;         /**< The highest supported sample count. */
} butter_aa_caps_t;

/**
 * @brief A single fullscreen effect draw.
 * @details Runs @c pipeline as a fullscreen triangle (three vertices derived
 * from @c gl_VertexIndex, no vertex buffer) into the current pass, sampling
 * @c inputs[i] at descriptor binding @c i of set 0. The effect pipeline's set 0
 * must declare exactly @c input_count combined image samplers in the fragment
 * stage, and its vertex shader must emit the triangle from @c gl_VertexIndex.
 * @c push_constants are forwarded verbatim; their layout is the caller's to
 * define in the pipeline description. Disable depth testing on effect
 * pipelines unless the effect needs it.
 */
typedef struct {
  butter_pipeline_t *pipeline; /**< The pipeline the effect is drawn with. */
  butter_texture_t *const
      *inputs;     /**< Textures sampled at set 0 bindings 0..input_count-1. */
  u32 input_count; /**< Number of entries in inputs. */
  const void *push_constants; /**< Push constant data for the effect, or null
                                 for none. */
  u32 push_constant_size;     /**< Size of push_constants in bytes. */
  vk_rect2d_t scissor; /**< Device-pixel clip for the effect's triangle. */
  b32 scissor_enabled; /**< Whether @c scissor is applied. */
} butter_effect_t;

#endif // !BUTTER_TYPES_H
