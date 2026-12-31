#ifdef _WIN32
#include "final_pass.hpp"

#include "../internal.hpp"
#include "../window.hpp"
#include <aurora/gfx.hpp>

#include <SDL3/SDL_video.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <initializer_list>
#include <vector>

namespace aurora::webgpu {
extern wgpu::BackendType g_backendType;
bool surface_supports(wgpu::TextureFormat format) noexcept;
}

namespace aurora::webgpu::final_pass {
namespace {
constexpr wgpu::TextureFormat HdrFormat = wgpu::TextureFormat::RGBA16Float; // scRGB: linear, 1.0 = 80 nits

std::atomic<int> g_wantHdr{0};
std::atomic<int> g_paperNits{0};      // 0: what Windows uses for normal apps
std::atomic<float> g_highlight{2.2f}; // how much brighter than normal white the brightest parts may get
std::atomic<int> g_smooth{0};
std::atomic<float> g_windowsWhite{2.5f}; // in units of 80 nits
std::atomic<float> g_headroom{1.f};      // the display's peak, as a multiple of g_windowsWhite
std::atomic<bool> g_displayHdr{false};
bool g_active = false; // the swapchain is HDR; only changes with the render worker idle
int g_asked = 0;       // frames until the surface may be asked for again

TextureWithSampler g_composed, g_overlay, g_scene;
bool g_sceneFresh = false; // worker: g_scene holds this frame's 3D picture
wgpu::RenderPipeline g_sdr, g_hdr;
wgpu::TextureFormat g_sdrFormat = wgpu::TextureFormat::Undefined;
wgpu::Buffer g_uniform;
gfx::EncoderTaskId g_task = gfx::InvalidEncoderTask;

constexpr const char* kShader = R"""(
struct U {
  view: vec4f,  // the picture's rectangle on screen
  look: vec4f,  // paper white (scRGB), highest gain, smooth on/off, radius scale
};
@group(0) @binding(0) var<uniform> u: U;
@group(0) @binding(1) var frame: texture_2d<f32>;
@group(0) @binding(2) var menus: texture_2d<f32>;
@group(0) @binding(3) var samp: sampler;
@group(0) @binding(4) var scene: texture_2d<f32>;
@group(0) @binding(5) var game: texture_2d<f32>;

@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
// Interleaved gradient noise: even over any small area and the same every frame, so it never crawls.
fn noise(p: vec2f) -> f32 {
  return fract(52.9829189 * fract(dot(p, vec2f(0.06711056, 0.00583715))));
}
// 8-bit fog and skies come out in visible steps. Where everything around a pixel is within a step or two of it, the
// pixel takes the average of its surroundings; anything with real detail is left exactly as it is.
fn smooth_steps(px: vec2i) -> vec3f {
  let c = textureLoad(frame, px, 0).rgb;
  if (u.look.z < 0.5) { return c; }
  let last = vec2i(textureDimensions(frame)) - vec2i(1);
  let limit = 2.5 / 255.0;
  var sum = c;
  var count = 1.0;
  var radius = array<f32, 3>(8.0, 22.0, 48.0);
  for (var i = 0; i < 3; i++) {
    let n = noise(vec2f(px) + f32(i) * vec2f(47.0, 17.0));
    let angle = n * 6.2831853;
    let d = vec2f(cos(angle), sin(angle)) * radius[i] * u.look.w * (0.5 + 0.5 * fract(n * 7.0));
    let a = vec2i(round(d));
    let b = vec2i(-a.y, a.x);
    let t0 = textureLoad(frame, clamp(px + a, vec2i(0), last), 0).rgb;
    let t1 = textureLoad(frame, clamp(px - a, vec2i(0), last), 0).rgb;
    let t2 = textureLoad(frame, clamp(px + b, vec2i(0), last), 0).rgb;
    let t3 = textureLoad(frame, clamp(px - b, vec2i(0), last), 0).rgb;
    let far = max(max(abs(t0 - c), abs(t1 - c)), max(abs(t2 - c), abs(t3 - c)));
    if (max(far.x, max(far.y, far.z)) > limit) { break; }
    sum += (t0 + t1 + t2 + t3) * 0.25;
    count += 1.0;
  }
  return sum / count;
}
@fragment fn fs_sdr(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let c = smooth_steps(vec2i(pos.xy));
  return vec4f(c + (noise(pos.xy) - 0.5) * 0.98 / 255.0, 1.0);
}
@fragment fn fs_hdr(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let px = vec2i(pos.xy);
  let c = smooth_steps(px);
  let menu = textureLoad(menus, px, 0);
  let uv = (pos.xy - u.view.xy) / u.view.zw;
  // Only the 3D picture gets brighter highlights: where the frame differs from it, the HUD or a fade is on top.
  let apart = abs(textureSampleLevel(scene, samp, uv, 0.0).rgb - textureSampleLevel(game, samp, uv, 0.0).rgb);
  var own = 1.0 - smoothstep(0.01, 0.12, max(apart.x, max(apart.y, apart.z)));
  if (any(uv < vec2f(0.0)) || any(uv > vec2f(1.0))) { own = 0.0; }
  let t = clamp((max(c.x, max(c.y, c.z)) - 0.65) / 0.35, 0.0, 1.0);
  let gain = 1.0 + (u.look.y - 1.0) * t * t * t * own * (1.0 - menu.a);
  let mixed = max(c * (1.0 - menu.a) + menu.rgb, vec3f(0.0));
  return vec4f(pow(mixed, vec3f(2.2)) * gain * u.look.x, 1.0);
}
)""";

bool supported() noexcept {
  return (g_backendType == wgpu::BackendType::D3D12 || g_backendType == wgpu::BackendType::D3D11) &&
         surface_supports(HdrFormat);
}
bool wanted() noexcept { return g_wantHdr.load() != 0 && g_displayHdr.load() && supported(); }

void read_display() {
  SDL_Window* window = window::get_sdl_window();
  if (window == nullptr) {
    return;
  }
  const SDL_PropertiesID props = SDL_GetWindowProperties(window);
  g_displayHdr = SDL_GetBooleanProperty(props, SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false);
  g_windowsWhite = std::clamp(SDL_GetFloatProperty(props, SDL_PROP_WINDOW_SDR_WHITE_LEVEL_FLOAT, 2.5f), 1.f, 8.f);
  g_headroom = std::max(1.f, SDL_GetFloatProperty(props, SDL_PROP_WINDOW_HDR_HEADROOM_FLOAT, 1.f));
}

wgpu::RenderPipeline make_pipeline(const char* label, const char* entry, wgpu::TextureFormat format) {
  wgpu::ShaderSourceWGSL wgsl{};
  wgsl.code = kShader;
  const wgpu::ShaderModuleDescriptor moduleDesc{.nextInChain = &wgsl, .label = label};
  const auto module = g_device.CreateShaderModule(&moduleDesc);
  const wgpu::ColorTargetState target{.format = format};
  const wgpu::FragmentState fragment{.module = module, .entryPoint = entry, .targetCount = 1, .targets = &target};
  const wgpu::RenderPipelineDescriptor desc{
      .label = label,
      .vertex = {.module = module, .entryPoint = "vs"},
      .fragment = &fragment,
  };
  return g_device.CreateRenderPipeline(&desc);
}

void ensure(TextureWithSampler& texture, uint32_t width, uint32_t height) {
  if (!texture.view || texture.size.width != width || texture.size.height != height ||
      texture.format != g_graphicsConfig.surfaceConfiguration.format) {
    texture = create_render_texture(width, height, false);
  }
}

void copy_scene(const gfx::EncoderTaskContext&, const wgpu::CommandEncoder& cmd, const void*, size_t, void*) {
  const auto& source = present_source();
  if (!g_active || !source.texture || g_graphicsConfig.msaaSamples > 1) {
    return;
  }
  ensure(g_scene, source.size.width, source.size.height);
  const wgpu::TexelCopyTextureInfo from{.texture = source.texture};
  const wgpu::TexelCopyTextureInfo to{.texture = g_scene.texture};
  const wgpu::Extent3D size{source.size.width, source.size.height, 1};
  cmd.CopyTextureToTexture(&from, &to, &size);
  g_sceneFresh = true;
}
} // namespace

void tick() {
  read_display();
  if (g_asked > 0) {
    --g_asked;
  } else if (wanted() != g_active) {
    g_asked = 120;
    window::push_custom_event(window::CustomEvent::RefreshSurface);
  }
}

void configure(wgpu::SurfaceConfiguration& config) {
  read_display();
  g_active = wanted();
  g_asked = 0;
  if (g_active) {
    config.format = HdrFormat;
  }
}

void scene_end() {
  if (!g_active) {
    return;
  }
  if (g_task == gfx::InvalidEncoderTask) {
    g_task = gfx::register_encoder_task_type({.label = "HDR scene copy", .callback = copy_scene});
  }
  gfx::push_encoder_task(g_task, nullptr, 0);
}

bool begin(uint32_t width, uint32_t height) {
  if ((!g_active && g_smooth.load() == 0) || width == 0 || height == 0) {
    g_composed = {};
    g_overlay = {};
    g_scene = {};
    g_sceneFresh = false;
    return false;
  }
  ensure(g_composed, width, height);
  if (g_active) {
    ensure(g_overlay, width, height);
  } else {
    g_overlay = {};
    g_scene = {};
  }
  return true;
}

const TextureWithSampler& composed() noexcept { return g_composed; }
const TextureWithSampler* overlay() noexcept { return g_active ? &g_overlay : nullptr; }

void encode(const wgpu::CommandEncoder& encoder, const wgpu::TextureView& target, const Viewport& viewport) {
  const auto format = g_graphicsConfig.surfaceConfiguration.format;
  if (g_active && !g_hdr) {
    g_hdr = make_pipeline("Final pass (HDR)", "fs_hdr", HdrFormat);
  } else if (!g_active && (!g_sdr || g_sdrFormat != format)) {
    g_sdr = make_pipeline("Final pass", "fs_sdr", format);
    g_sdrFormat = format;
  }
  if (!g_uniform) {
    const wgpu::BufferDescriptor desc{
        .label = "Final pass", .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, .size = 32};
    g_uniform = g_device.CreateBuffer(&desc);
  }
  const auto& game = present_source();
  const bool scene = g_active && g_sceneFresh && g_scene.view && g_scene.size.width == game.size.width &&
                     g_scene.size.height == game.size.height;
  g_sceneFresh = false;
  const float white = g_windowsWhite.load();
  const int nits = g_paperNits.load();
  const float paper = nits > 0 ? static_cast<float>(nits) / 80.f : white;
  const float peak = white * g_headroom.load();
  const std::array<float, 8> u{
      viewport.left,
      viewport.top,
      std::max(viewport.width, 1.f),
      std::max(viewport.height, 1.f),
      paper,
      scene ? std::clamp(peak / paper, 1.f, g_highlight.load()) : 1.f,
      g_smooth.load() != 0 ? 1.f : 0.f,
      std::clamp(static_cast<float>(g_composed.size.height) / 1440.f, 0.5f, 2.f),
  };
  g_queue.WriteBuffer(g_uniform, 0, u.data(), sizeof(u));
  const auto& pipeline = g_active ? g_hdr : g_sdr;
  std::vector<wgpu::BindGroupEntry> entries{
      {.binding = 0, .buffer = g_uniform, .size = sizeof(u)},
      {.binding = 1, .textureView = g_composed.view},
  };
  if (g_active) {
    entries.push_back({.binding = 2, .textureView = g_overlay.view});
    entries.push_back({.binding = 3, .sampler = g_composed.sampler});
    entries.push_back({.binding = 4, .textureView = scene ? g_scene.view : g_composed.view});
    entries.push_back({.binding = 5, .textureView = scene ? game.view : g_composed.view});
  }
  const wgpu::BindGroupDescriptor groupDesc{
      .layout = pipeline.GetBindGroupLayout(0), .entryCount = entries.size(), .entries = entries.data()};
  const auto group = g_device.CreateBindGroup(&groupDesc);
  const wgpu::RenderPassColorAttachment attachment{
      .view = target, .loadOp = wgpu::LoadOp::Clear, .storeOp = wgpu::StoreOp::Store};
  const wgpu::RenderPassDescriptor passDesc{
      .label = "Final pass", .colorAttachmentCount = 1, .colorAttachments = &attachment};
  const auto pass = encoder.BeginRenderPass(&passDesc);
  pass.SetPipeline(pipeline);
  pass.SetBindGroup(0, group);
  pass.Draw(3);
  pass.End();
}

void shutdown() noexcept {
  g_composed = {};
  g_overlay = {};
  g_scene = {};
  g_sdr = {};
  g_hdr = {};
  g_uniform = {};
  g_active = false;
}
} // namespace aurora::webgpu::final_pass

// paperNits: brightness of normal white, 0 = the one set in Windows. highlight: how many times brighter the brightest
// parts of the 3D picture may get (never above what the display can show).
extern "C" void aurora_fh_set_hdr(int on, int paperNits, float highlight) {
  using namespace aurora::webgpu::final_pass;
  g_wantHdr = on;
  g_paperNits = paperNits;
  g_highlight = std::clamp(highlight, 1.f, 8.f);
}
extern "C" void aurora_fh_set_smooth_gradients(int on) { aurora::webgpu::final_pass::g_smooth = on; }
// bit 0: this graphics API can do HDR. bit 1: the display is in HDR mode.
extern "C" int aurora_fh_hdr_support(void) {
  using namespace aurora::webgpu::final_pass;
  return (supported() ? 1 : 0) | (g_displayHdr.load() ? 2 : 0);
}
#endif
