#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// The frame is recorded as usual up to the end of the 3D scene. There the frame's command encoder is cut in two: the
// first half (the scene, then a pass that writes colour, depth and motion into textures shared with Direct3D 12) is
// submitted, DLSS or FSR runs on the same D3D12 queue, and the second half (its result, then the HUD) follows.
// One queue and simultaneous-access textures: they are back in the COMMON state between submits, so no fences are needed.
#include <dawn/native/D3D12Backend.h>

#include "upscale.hpp"
#include "../webgpu/final_pass.hpp"

#include "frame.hpp"
#include "recording.hpp"
#include "../gx/fifo.hpp"
#include "../gx/gx.hpp"
#include "../internal.hpp"
#include "../window.hpp"

#include <aurora/gfx.hpp>

#include <absl/container/flat_hash_map.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include <d3d12.h>
#include <wrl/client.h>

#include <nvsdk_ngx.h>
#include <nvsdk_ngx_defs.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_params.h>

#include <dx12/ffx_api_dx12.h>
#include <ffx_api.h>
#include <ffx_upscale.h>

extern "C" float g_fhPersp[6];

namespace aurora::gfx::upscale {
namespace {
constexpr Module Log{"aurora::upscale"};
using Microsoft::WRL::ComPtr;
using webgpu::g_device;
using webgpu::TextureWithSampler;
using Mtx = std::array<float, 12>; // three rows of four

enum Kind { Off = 0, Dlss = 1, Fsr = 2 };

std::atomic<uint32_t> g_failed{0}; // bit 0: DLSS, bit 1: FSR. Set once something in it refused to work.
std::wstring g_dataDir;            // where NGX may keep its files

// ---------------------------------------------------------------- main thread
struct Entry {
  std::array<Mat3x4<float>, gx::MaxPnMtx> pos;
  uint32_t next;
};
constexpr uint32_t EndOfList = UINT32_MAX;
struct History {
  absl::flat_hash_map<uint64_t, uint32_t> heads;
  std::vector<Entry> entries;
  void clear() {
    heads.clear();
    entries.clear();
  }
};

struct Main {
  int kind = Off;
  int quality = 0;
  float outScale = 0.f;
  float ratio = 1.f;

  bool active = false;   // this frame uses the upscaler
  bool inScene = false;  // between the camera set-up and the end of the 3D scene
  bool sceneDone = false;
  bool upscaling = false; // output is bigger than the render size
  TextureWithSampler motion;
  TextureWithSampler outColor;
  TextureWithSampler outDepth;

  uint64_t frame = 0;
  uint64_t lastSceneFrame = 0;
  uint32_t phase = 0;
  float jitterPx[2]{};
  float jitterNdc[2]{};
  float persp[6]{};
  float prevPersp[6]{};
  Mtx view{};
  Mtx prevView{};
  float offset[2]{};
  float prevOffset[2]{};
  Mtx reproject{};
  bool cut = true;
  std::chrono::steady_clock::time_point lastScene{};

  uint64_t drawKey = 0;
  uint32_t drawMtx = 0;
  History history[2];
  int cur = 0;
} m;

EncoderTaskId g_task = InvalidEncoderTask;
thread_local const TextureWithSampler* t_present = nullptr;

struct Payload {
  float persp[6];
  float prevPersp[6];
  float reproject[12];
  float jitterPx[2];
  float dtMs;
  uint16_t reset;
  uint8_t kind;
  uint8_t quality;
};
static_assert(sizeof(Payload) <= InlineDrawPayloadSize);

float halton(uint32_t index, uint32_t base) {
  float f = 1.f;
  float r = 0.f;
  while (index > 0) {
    f /= static_cast<float>(base);
    r += f * static_cast<float>(index % base);
    index /= base;
  }
  return r;
}

std::wstring exe_dir() {
  std::wstring path(1024, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
  const auto slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

bool file_there(const wchar_t* name) {
  return GetFileAttributesW((exe_dir() + L"\\" + name).c_str()) != INVALID_FILE_ATTRIBUTES;
}

// Bit 0: DLSS can be offered, bit 1: FSR can be offered.
uint32_t support() {
  if (!g_device || webgpu::g_backendType != wgpu::BackendType::D3D12 || webgpu::g_graphicsConfig.msaaSamples > 1 ||
      !g_device.HasFeature(wgpu::FeatureName::SharedTextureMemoryD3D12Resource)) {
    return 0;
  }
  static const uint32_t s_files =
      (file_there(L"nvngx_dlss.dll") ? 1u : 0u) |
      (file_there(L"amd_fidelityfx_loader_dx12.dll") && file_there(L"amd_fidelityfx_upscaler_dx12.dll") ? 2u : 0u);
  uint32_t mask = s_files;
  if (webgpu::g_adapterInfo.vendorID != 0x10DE ||
      std::string_view(webgpu::g_adapterInfo.device).find("RTX") == std::string_view::npos) {
    mask &= ~1u;
  }
  return mask & ~g_failed.load(std::memory_order_relaxed);
}

TextureWithSampler make_target(const char* label, uint32_t w, uint32_t h, wgpu::TextureFormat format) {
  const wgpu::Extent3D size{w, h, 1};
  const wgpu::TextureDescriptor desc{
      .label = label,
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
      .size = size,
      .format = format,
  };
  auto texture = g_device.CreateTexture(&desc);
  auto view = texture.CreateView();
  return {.texture = std::move(texture), .view = std::move(view), .size = size, .format = format};
}

bool same_size(const TextureWithSampler& t, uint32_t w, uint32_t h) {
  return t.texture && t.size.width == w && t.size.height == h;
}

// prevView * (move of the map origin) * inverse(view). Both views are a rotation and a move, so the inverse is simple.
Mtx make_reproject() {
  const Mtx& c = m.view;
  const Mtx& p = m.prevView;
  Mtx inv{};
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 3; ++k) {
      inv[r * 4 + k] = c[k * 4 + r];
    }
    inv[r * 4 + 3] = -(c[r] * c[3] + c[4 + r] * c[7] + c[8 + r] * c[11]);
  }
  inv[3] += m.offset[0] - m.prevOffset[0];
  inv[11] += m.offset[1] - m.prevOffset[1];
  Mtx out{};
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 4; ++k) {
      out[r * 4 + k] = p[r * 4] * inv[k] + p[r * 4 + 1] * inv[4 + k] + p[r * 4 + 2] * inv[8 + k] +
                       (k == 3 ? p[r * 4 + 3] : 0.f);
    }
  }
  return out;
}

// ---------------------------------------------------------------- render worker
struct Shared {
  ComPtr<ID3D12Resource> resource;
  wgpu::SharedTextureMemory memory;
  wgpu::Texture texture;
  wgpu::TextureView view;
};

struct Worker {
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12Fence> fence;
  uint64_t fenceValue = 0;
  static constexpr size_t Ring = 6;
  std::array<ComPtr<ID3D12CommandAllocator>, Ring> allocators;
  std::array<uint64_t, Ring> allocatorFence{};
  size_t slot = 0;
  ComPtr<ID3D12GraphicsCommandList> list;

  int kind = Off;
  int quality = -1;
  uint32_t inW = 0, inH = 0, outW = 0, outH = 0;
  Shared color, depth, motion, mask, output;

  bool ngxReady = false;
  NVSDK_NGX_Parameter* ngxParams = nullptr;
  NVSDK_NGX_Handle* dlss = nullptr;

  HMODULE ffxModule = nullptr;
  PfnFfxCreateContext ffxCreate = nullptr;
  PfnFfxDestroyContext ffxDestroy = nullptr;
  PfnFfxDispatch ffxDispatch = nullptr;
  ffxContext fsr = nullptr;

  wgpu::Buffer prepUniform;
  wgpu::Sampler sampler;
  wgpu::RenderPipeline prep, compose, composeDepth;
  wgpu::TextureFormat composeFormat = wgpu::TextureFormat::Undefined;

  bool pending = false;
  bool fresh = true;
  Payload job{};
  wgpu::CommandBuffer firstHalf;
} w;

void fail(int kind, const char* what, uint32_t code) {
  Log.error("{}: {} ({:#x}). It is off until the next start.", kind == Dlss ? "DLSS" : "FSR", what, code);
  g_failed.fetch_or(kind == Dlss ? 1u : 2u, std::memory_order_relaxed);
}

void wait_native(uint64_t value) {
  if (!w.fence || w.fence->GetCompletedValue() >= value) {
    return;
  }
  if (HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr)) {
    if (SUCCEEDED(w.fence->SetEventOnCompletion(value, event))) {
      WaitForSingleObject(event, 5000);
    }
    CloseHandle(event);
  }
}

bool open_list() {
  w.slot = (w.slot + 1) % Worker::Ring;
  wait_native(w.allocatorFence[w.slot]);
  auto& allocator = w.allocators[w.slot];
  if (!allocator) {
    if (FAILED(w.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)))) {
      return false;
    }
  }
  if (FAILED(allocator->Reset())) {
    return false;
  }
  if (!w.list) {
    return SUCCEEDED(w.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                                 IID_PPV_ARGS(&w.list)));
  }
  return SUCCEEDED(w.list->Reset(allocator.Get(), nullptr));
}

bool run_list() {
  if (FAILED(w.list->Close())) {
    return false;
  }
  ID3D12CommandList* lists[] = {w.list.Get()};
  w.queue->ExecuteCommandLists(1, lists);
  w.allocatorFence[w.slot] = ++w.fenceValue;
  return SUCCEEDED(w.queue->Signal(w.fence.Get(), w.fenceValue));
}

void release_feature() {
  wait_native(w.fenceValue);
  if (w.dlss != nullptr) {
    NVSDK_NGX_D3D12_ReleaseFeature(w.dlss);
    w.dlss = nullptr;
  }
  if (w.fsr != nullptr && w.ffxDestroy != nullptr) {
    w.ffxDestroy(&w.fsr, nullptr);
    w.fsr = nullptr;
  }
  w.color = {};
  w.depth = {};
  w.motion = {};
  w.mask = {};
  w.output = {};
  w.kind = Off;
  w.quality = -1;
}

bool make_shared(Shared& out, const char* label, uint32_t width, uint32_t height, DXGI_FORMAT dxgi,
                 wgpu::TextureFormat format, bool written) {
  const D3D12_HEAP_PROPERTIES heap{.Type = D3D12_HEAP_TYPE_DEFAULT};
  const D3D12_RESOURCE_DESC desc{
      .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
      .Width = width,
      .Height = height,
      .DepthOrArraySize = 1,
      .MipLevels = 1,
      .Format = dxgi,
      .SampleDesc = {1, 0},
      .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
      .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET |
               (written ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE),
  };
  const HRESULT hr = w.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_SHARED, &desc,
                                                       D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&out.resource));
  if (FAILED(hr)) {
    Log.error("{}: no texture ({:#x})", label, static_cast<uint32_t>(hr));
    return false;
  }
  dawn::native::d3d12::SharedTextureMemoryD3D12ResourceDescriptor d3d;
  d3d.resource = out.resource;
  const wgpu::SharedTextureMemoryDescriptor memoryDesc{.nextInChain = &d3d, .label = label};
  out.memory = g_device.ImportSharedTextureMemory(&memoryDesc);
  if (!out.memory) {
    return false;
  }
  const wgpu::TextureDescriptor textureDesc{
      .label = label,
      .usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding,
      .size = {width, height, 1},
      .format = format,
  };
  out.texture = out.memory.CreateTexture(&textureDesc);
  if (!out.texture) {
    return false;
  }
  wgpu::SharedTextureMemoryBeginAccessDescriptor begin{};
  begin.concurrentRead = false;
  begin.initialized = true;
  begin.fenceCount = 0;
  if (!out.memory.BeginAccess(out.texture, &begin)) {
    Log.error("{}: the renderer could not use the shared texture", label);
    return false;
  }
  out.view = out.texture.CreateView();
  return true;
}

constexpr const char* kPrepShader = R"""(
struct P {
  cur: vec4f, curz: vec4f, prv: vec4f, prvz: vec4f,
  r0: vec4f, r1: vec4f, r2: vec4f, size: vec4f,
};
@group(0) @binding(0) var colorTex: texture_2d<f32>;
@group(0) @binding(1) var depthTex: texture_depth_2d;
@group(0) @binding(2) var motionTex: texture_2d<f32>;
@group(0) @binding(3) var<uniform> u: P;
@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
struct Out {
  @location(0) color: vec4f,
  @location(1) depth: vec4f,
  @location(2) motion: vec4f,
  @location(3) mask: vec4f,
};
@fragment fn fs(@builtin(position) pos: vec4f) -> Out {
  let px = vec2i(pos.xy);
  let d = textureLoad(depthTex, px, 0);
  let drawn = textureLoad(motionTex, px, 0);
  var mv = drawn.xy;
  if (mv.x > 50.0) {
    // No motion of its own: where was this point of the world on screen last frame?
    let ndc = vec2f(pos.x / u.size.x * 2.0 - 1.0, 1.0 - pos.y / u.size.y * 2.0) - u.curz.zw;
    let z = u.curz.y / max(d - u.curz.x, 1e-7);
    let p = vec4f((ndc.x * -z - u.cur.y * z) / u.cur.x, (ndc.y * -z - u.cur.w * z) / u.cur.z, z, 1.0);
    let q = vec3f(dot(u.r0, p), dot(u.r1, p), dot(u.r2, p));
    mv = vec2f(0.0);
    if (q.z < -0.1) {
      let old = vec2f(u.prv.x * q.x + u.prv.y * q.z, u.prv.z * q.y + u.prv.w * q.z) / -q.z;
      mv = (old - ndc) * vec2f(0.5, -0.5);
    }
  }
  var out: Out;
  out.color = textureLoad(colorTex, px, 0);
  out.depth = vec4f(d, 0.0, 0.0, 1.0);
  out.motion = vec4f(clamp(mv, vec2f(-2.0), vec2f(2.0)), 0.0, 1.0);
  // Water, fire and magic have no motion of their own to follow: lean on the new frame there, so they do not smear.
  out.mask = vec4f(clamp(drawn.w, 0.0, 1.0) * 0.5, 0.0, 0.0, 1.0);
  return out;
}
)""";

constexpr const char* kComposeShader = R"""(
@group(0) @binding(0) var samp: sampler;
@group(0) @binding(1) var result: texture_2d<f32>;
@group(0) @binding(2) var scene: texture_2d<f32>;
struct V { @builtin(position) pos: vec4f, @location(0) uv: vec2f };
@vertex fn vs(@builtin(vertex_index) i: u32) -> V {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  var v: V;
  v.pos = vec4f(p * 2.0 - 1.0, 0.0, 1.0);
  v.uv = vec2f(p.x, 1.0 - p.y);
  return v;
}
@fragment fn fs(v: V) -> @location(0) vec4f {
  return vec4f(textureSampleLevel(result, samp, v.uv, 0.0).rgb, textureSampleLevel(scene, samp, v.uv, 0.0).a);
}
)""";

constexpr const char* kComposeDepthShader = R"""(
@group(0) @binding(0) var samp: sampler;
@group(0) @binding(1) var result: texture_2d<f32>;
@group(0) @binding(2) var scene: texture_2d<f32>;
@group(0) @binding(3) var depthTex: texture_2d<f32>;
struct V { @builtin(position) pos: vec4f, @location(0) uv: vec2f };
@vertex fn vs(@builtin(vertex_index) i: u32) -> V {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  var v: V;
  v.pos = vec4f(p * 2.0 - 1.0, 0.0, 1.0);
  v.uv = vec2f(p.x, 1.0 - p.y);
  return v;
}
struct Out { @location(0) color: vec4f, @builtin(frag_depth) depth: f32 };
@fragment fn fs(v: V) -> Out {
  let size = vec2i(textureDimensions(depthTex));
  let px = clamp(vec2i(v.uv * vec2f(size)), vec2i(0), size - vec2i(1));
  var out: Out;
  out.color = vec4f(textureSampleLevel(result, samp, v.uv, 0.0).rgb, textureSampleLevel(scene, samp, v.uv, 0.0).a);
  out.depth = textureLoad(depthTex, px, 0).r;
  return out;
}
)""";

wgpu::RenderPipeline make_pipeline(const char* label, const char* source, std::initializer_list<wgpu::TextureFormat> formats,
                                   bool depth) {
  wgpu::ShaderSourceWGSL wgsl{};
  wgsl.code = source;
  const wgpu::ShaderModuleDescriptor moduleDesc{.nextInChain = &wgsl, .label = label};
  const auto module = g_device.CreateShaderModule(&moduleDesc);
  std::array<wgpu::ColorTargetState, 4> targets{};
  size_t count = 0;
  for (const auto format : formats) {
    targets[count++].format = format;
  }
  const wgpu::FragmentState fragment{
      .module = module, .entryPoint = "fs", .targetCount = count, .targets = targets.data()};
  const wgpu::DepthStencilState depthState{
      .format = webgpu::g_graphicsConfig.depthFormat,
      .depthWriteEnabled = true,
      .depthCompare = wgpu::CompareFunction::Always,
  };
  const wgpu::RenderPipelineDescriptor desc{
      .label = label,
      .vertex = {.module = module, .entryPoint = "vs"},
      .depthStencil = depth ? &depthState : nullptr,
      .fragment = &fragment,
  };
  return g_device.CreateRenderPipeline(&desc);
}

void ensure_pipelines() {
  if (!w.prep) {
    w.prep = make_pipeline("Upscaler input", kPrepShader,
                           {wgpu::TextureFormat::RGBA8Unorm, wgpu::TextureFormat::R32Float, SharedMotionFormat,
                            wgpu::TextureFormat::R8Unorm}, false);
    const wgpu::BufferDescriptor bufferDesc{
        .label = "Upscaler camera",
        .usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst,
        .size = 128,
    };
    w.prepUniform = g_device.CreateBuffer(&bufferDesc);
    const wgpu::SamplerDescriptor samplerDesc{
        .magFilter = wgpu::FilterMode::Linear,
        .minFilter = wgpu::FilterMode::Linear,
    };
    w.sampler = g_device.CreateSampler(&samplerDesc);
  }
  const auto format = webgpu::g_frameBuffer.format;
  if (w.composeFormat != format) {
    w.compose = make_pipeline("Upscaler output", kComposeShader, {format}, false);
    w.composeDepth = make_pipeline("Upscaler output + depth", kComposeDepthShader, {format}, true);
    w.composeFormat = format;
  }
}

bool create_dlss(int quality) {
  if (!w.ngxReady) {
    static const std::wstring s_dir = exe_dir();
    static const wchar_t* s_paths[] = {s_dir.c_str()};
    NVSDK_NGX_FeatureCommonInfo info{};
    info.PathListInfo.Path = s_paths;
    info.PathListInfo.Length = 1;
    info.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_OFF;
    const std::wstring& data = g_dataDir.empty() ? s_dir : g_dataDir;
    auto result = NVSDK_NGX_D3D12_Init_with_ProjectID("7d1f0c52-93ab-4e0e-8c1c-2f6a5b0d9e47", NVSDK_NGX_ENGINE_TYPE_CUSTOM,
                                                      "1.0", data.c_str(), w.device.Get(), &info);
    if (NVSDK_NGX_FAILED(result)) {
      fail(Dlss, "NVIDIA NGX did not start", static_cast<uint32_t>(result));
      return false;
    }
    result = NVSDK_NGX_D3D12_GetCapabilityParameters(&w.ngxParams);
    if (NVSDK_NGX_FAILED(result) || w.ngxParams == nullptr) {
      fail(Dlss, "no NGX parameters", static_cast<uint32_t>(result));
      return false;
    }
    w.ngxReady = true;
  }
  int available = 0;
  w.ngxParams->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);
  if (available == 0) {
    int reason = 0;
    w.ngxParams->Get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &reason);
    fail(Dlss, "not available on this card or driver", static_cast<uint32_t>(reason));
    return false;
  }
  static constexpr NVSDK_NGX_PerfQuality_Value kQuality[] = {
      NVSDK_NGX_PerfQuality_Value_DLAA, NVSDK_NGX_PerfQuality_Value_MaxQuality, NVSDK_NGX_PerfQuality_Value_Balanced,
      NVSDK_NGX_PerfQuality_Value_MaxPerf};
  NVSDK_NGX_DLSS_Create_Params create{};
  create.Feature.InWidth = w.inW;
  create.Feature.InHeight = w.inH;
  create.Feature.InTargetWidth = w.outW;
  create.Feature.InTargetHeight = w.outH;
  create.Feature.InPerfQualityValue = kQuality[quality];
  create.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_DepthInverted;
  if (!open_list()) {
    fail(Dlss, "no command list", 0);
    return false;
  }
  const auto result = NGX_D3D12_CREATE_DLSS_EXT(w.list.Get(), 1, 1, &w.dlss, w.ngxParams, &create);
  const bool ran = run_list();
  if (NVSDK_NGX_FAILED(result) || !ran) {
    w.dlss = nullptr;
    fail(Dlss, "could not be created", static_cast<uint32_t>(result));
    return false;
  }
  return true;
}

bool create_fsr() {
  if (w.ffxModule == nullptr) {
    w.ffxModule = LoadLibraryW((exe_dir() + L"\\amd_fidelityfx_loader_dx12.dll").c_str());
    if (w.ffxModule != nullptr) {
      w.ffxCreate = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(w.ffxModule, "ffxCreateContext"));
      w.ffxDestroy = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(w.ffxModule, "ffxDestroyContext"));
      w.ffxDispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(w.ffxModule, "ffxDispatch"));
    }
  }
  if (w.ffxCreate == nullptr || w.ffxDestroy == nullptr || w.ffxDispatch == nullptr) {
    fail(Fsr, "the AMD library did not load", GetLastError());
    return false;
  }
  ffxCreateBackendDX12Desc backend{};
  backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
  backend.device = w.device.Get();
  ffxCreateContextDescUpscaleVersion version{};
  version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
  version.header.pNext = &backend.header;
  version.version = FFX_UPSCALER_VERSION;
  ffxCreateContextDescUpscale create{};
  create.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
  create.header.pNext = &version.header;
  create.flags = FFX_UPSCALE_ENABLE_DEPTH_INVERTED | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE |
                 FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE;
  create.maxRenderSize = {w.inW, w.inH};
  create.maxUpscaleSize = {w.outW, w.outH};
  const auto result = w.ffxCreate(&w.fsr, &create.header, nullptr);
  if (result != FFX_API_RETURN_OK) {
    w.fsr = nullptr;
    fail(Fsr, "could not be created", result);
    return false;
  }
  return true;
}

bool ensure_engine(int kind, int quality, uint32_t inW, uint32_t inH, uint32_t outW, uint32_t outH) {
  if ((g_failed.load(std::memory_order_relaxed) & (kind == Dlss ? 1u : 2u)) != 0) {
    return false;
  }
  if (w.kind == kind && w.quality == quality && w.inW == inW && w.inH == inH && w.outW == outW && w.outH == outH) {
    return true;
  }
  if (!w.device) {
    w.device = dawn::native::d3d12::GetD3D12Device(g_device.Get());
    w.queue = dawn::native::d3d12::GetD3D12CommandQueue(g_device.Get());
    if (!w.device || !w.queue || FAILED(w.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&w.fence)))) {
      fail(kind, "no Direct3D 12 device", 0);
      return false;
    }
  }
  release_feature();
  w.inW = inW;
  w.inH = inH;
  w.outW = outW;
  w.outH = outH;
  if (!make_shared(w.color, "Upscaler colour", inW, inH, DXGI_FORMAT_R8G8B8A8_UNORM, wgpu::TextureFormat::RGBA8Unorm, false) ||
      !make_shared(w.depth, "Upscaler depth", inW, inH, DXGI_FORMAT_R32_FLOAT, wgpu::TextureFormat::R32Float, false) ||
      !make_shared(w.motion, "Upscaler motion", inW, inH, DXGI_FORMAT_R16G16_FLOAT, SharedMotionFormat, false) ||
      !make_shared(w.mask, "Upscaler effects mask", inW, inH, DXGI_FORMAT_R8_UNORM, wgpu::TextureFormat::R8Unorm, false) ||
      !make_shared(w.output, "Upscaler output", outW, outH, DXGI_FORMAT_R8G8B8A8_UNORM, wgpu::TextureFormat::RGBA8Unorm, true)) {
    fail(kind, "no shared textures", 0);
    release_feature();
    return false;
  }
  if (!(kind == Dlss ? create_dlss(quality) : create_fsr())) {
    release_feature();
    return false;
  }
  w.kind = kind;
  w.quality = quality;
  w.fresh = true;
  Log.info("{} on: {}x{} -> {}x{}", kind == Dlss ? (quality == 0 ? "DLAA" : "DLSS") : "FSR", inW, inH, outW, outH);
  return true;
}

wgpu::BindGroup bind(const wgpu::RenderPipeline& pipeline, std::initializer_list<wgpu::BindGroupEntry> entries) {
  const std::vector<wgpu::BindGroupEntry> list{entries};
  const wgpu::BindGroupDescriptor desc{
      .layout = pipeline.GetBindGroupLayout(0), .entryCount = list.size(), .entries = list.data()};
  return g_device.CreateBindGroup(&desc);
}

// Runs at the end of the 3D scene, on the frame's encoder.
void encode(const EncoderTaskContext& ctx, const wgpu::CommandEncoder& cmd, const void* payload, size_t, void*) {
  Payload job;
  std::memcpy(&job, payload, sizeof(job));
  const auto& fb = webgpu::g_frameBuffer;
  const bool bigger = m.upscaling; // only changes in begin_frame, after the worker has gone idle
  const auto& target = bigger ? m.outColor : fb;
  if (!fb.texture || !target.texture || !m.motion.texture) {
    return;
  }
  ensure_pipelines();
  if (job.kind == Dlss && !bigger) {
    return; // DLSS at full resolution is DLAA, and the graphics card kept freezing inside it: never run it
  }
  const bool ready = ensure_engine(job.kind, job.quality, fb.size.width, fb.size.height, target.size.width, target.size.height);
  if (bigger) {
    t_present = &m.outColor;
  }
  if (!ready && !bigger) {
    return; // the scene stays as it was drawn
  }

  if (ready) {
    const float width = static_cast<float>(fb.size.width);
    const float height = static_cast<float>(fb.size.height);
    std::array<float, 32> u{};
    std::memcpy(&u[0], job.persp, 4 * sizeof(float));
    u[4] = job.persp[4];
    u[5] = job.persp[5];
    u[6] = 2.f * job.jitterPx[0] / width;
    u[7] = -2.f * job.jitterPx[1] / height;
    std::memcpy(&u[8], job.prevPersp, 4 * sizeof(float));
    std::memcpy(&u[16], job.reproject, sizeof(job.reproject));
    u[28] = width;
    u[29] = height;
    ctx.queue.WriteBuffer(w.prepUniform, 0, u.data(), sizeof(u));

    const auto group = bind(w.prep, {{.binding = 0, .textureView = fb.view},
                                     {.binding = 1, .textureView = webgpu::g_depthBuffer.view},
                                     {.binding = 2, .textureView = m.motion.view},
                                     {.binding = 3, .buffer = w.prepUniform, .size = sizeof(u)}});
    const std::array attachments{
        wgpu::RenderPassColorAttachment{
            .view = w.color.view, .loadOp = wgpu::LoadOp::Clear, .storeOp = wgpu::StoreOp::Store},
        wgpu::RenderPassColorAttachment{
            .view = w.depth.view, .loadOp = wgpu::LoadOp::Clear, .storeOp = wgpu::StoreOp::Store},
        wgpu::RenderPassColorAttachment{
            .view = w.motion.view, .loadOp = wgpu::LoadOp::Clear, .storeOp = wgpu::StoreOp::Store},
        wgpu::RenderPassColorAttachment{
            .view = w.mask.view, .loadOp = wgpu::LoadOp::Clear, .storeOp = wgpu::StoreOp::Store},
    };
    const wgpu::RenderPassDescriptor passDesc{
        .label = "Upscaler input", .colorAttachmentCount = attachments.size(), .colorAttachments = attachments.data()};
    {
      const auto pass = cmd.BeginRenderPass(&passDesc);
      pass.SetPipeline(w.prep);
      pass.SetBindGroup(0, group);
      pass.Draw(3);
      pass.End();
    }
    // Cut the frame here. `cmd` is the frame packet's own encoder, so what follows is recorded into the new one.
    auto& encoder = const_cast<wgpu::CommandEncoder&>(cmd);
    w.firstHalf = encoder.Finish();
    const wgpu::CommandEncoderDescriptor encoderDesc{.label = "Redraw encoder (after the upscaler)"};
    encoder = g_device.CreateCommandEncoder(&encoderDesc);
    w.job = job;
    w.pending = true;
  }

  // Without a working upscaler the low-size picture is simply stretched, for the frame or two until it is switched off.
  const auto& result = ready ? w.output.view : fb.view;
  const auto& scene = ready ? w.color.view : fb.view;
  wgpu::RenderPassColorAttachment colorAttachment{
      .view = target.view, .loadOp = wgpu::LoadOp::Clear, .storeOp = wgpu::StoreOp::Store};
  const wgpu::RenderPassDepthStencilAttachment depthAttachment{
      .view = m.outDepth.view,
      .depthLoadOp = wgpu::LoadOp::Clear,
      .depthStoreOp = wgpu::StoreOp::Store,
      .depthClearValue = 0.f,
  };
  const bool withDepth = bigger && ready;
  const auto& pipeline = withDepth ? w.composeDepth : w.compose;
  const auto group = withDepth ? bind(pipeline, {{.binding = 0, .sampler = w.sampler},
                                                 {.binding = 1, .textureView = result},
                                                 {.binding = 2, .textureView = scene},
                                                 {.binding = 3, .textureView = w.depth.view}})
                               : bind(pipeline, {{.binding = 0, .sampler = w.sampler},
                                                 {.binding = 1, .textureView = result},
                                                 {.binding = 2, .textureView = scene}});
  const wgpu::RenderPassDescriptor passDesc{
      .label = "Upscaler output",
      .colorAttachmentCount = 1,
      .colorAttachments = &colorAttachment,
      .depthStencilAttachment = withDepth ? &depthAttachment : nullptr,
  };
  const auto pass = cmd.BeginRenderPass(&passDesc);
  pass.SetPipeline(pipeline);
  pass.SetBindGroup(0, group);
  pass.Draw(3);
  pass.End();
}

void barriers(bool begin) {
  std::array<D3D12_RESOURCE_BARRIER, 5> list{};
  ID3D12Resource* resources[] = {w.color.resource.Get(), w.depth.resource.Get(), w.motion.resource.Get(),
                                 w.mask.resource.Get(), w.output.resource.Get()};
  for (size_t i = 0; i < list.size(); ++i) {
    const auto used = i == 4 ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    list[i].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    list[i].Transition.pResource = resources[i];
    list[i].Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    list[i].Transition.StateBefore = begin ? D3D12_RESOURCE_STATE_COMMON : used;
    list[i].Transition.StateAfter = begin ? used : D3D12_RESOURCE_STATE_COMMON;
  }
  w.list->ResourceBarrier(static_cast<UINT>(list.size()), list.data());
}

void evaluate() {
  const Payload& job = w.job;
  const bool reset = job.reset != 0 || w.fresh;
  if (!open_list()) {
    fail(w.kind, "no command list", 0);
    return;
  }
  barriers(true);
  uint32_t error = 0;
  bool ok = false;
  if (w.kind == Dlss) {
    NVSDK_NGX_D3D12_DLSS_Eval_Params eval{};
    eval.Feature.pInColor = w.color.resource.Get();
    eval.Feature.pInOutput = w.output.resource.Get();
    eval.pInDepth = w.depth.resource.Get();
    eval.pInMotionVectors = w.motion.resource.Get();
    // Not given the effects mask: since it was added the graphics card kept hanging inside DLSS (four times in half an
    // hour on 2026-12-29, the last one caught in the act by gpu_crash.cpp). FSR still gets it.
    eval.InJitterOffsetX = job.jitterPx[0];
    eval.InJitterOffsetY = job.jitterPx[1];
    eval.InRenderSubrectDimensions = {w.inW, w.inH};
    eval.InReset = reset ? 1 : 0;
    eval.InMVScaleX = static_cast<float>(w.inW);
    eval.InMVScaleY = static_cast<float>(w.inH);
    eval.InFrameTimeDeltaInMsec = job.dtMs;
    const auto result = NGX_D3D12_EVALUATE_DLSS_EXT(w.list.Get(), w.dlss, w.ngxParams, &eval);
    ok = !NVSDK_NGX_FAILED(result);
    error = static_cast<uint32_t>(result);
  } else {
    const float m22 = job.persp[4];
    const float m23 = job.persp[5];
    const float farPlane = m23 / m22;
    ffxDispatchDescUpscale dispatch{};
    dispatch.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
    dispatch.commandList = w.list.Get();
    dispatch.color = ffxApiGetResourceDX12(w.color.resource.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
    dispatch.depth = ffxApiGetResourceDX12(w.depth.resource.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
    dispatch.motionVectors = ffxApiGetResourceDX12(w.motion.resource.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
    dispatch.reactive = ffxApiGetResourceDX12(w.mask.resource.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ);
    dispatch.output = ffxApiGetResourceDX12(w.output.resource.Get(), FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    dispatch.jitterOffset = {job.jitterPx[0], job.jitterPx[1]};
    dispatch.motionVectorScale = {static_cast<float>(w.inW), static_cast<float>(w.inH)};
    dispatch.renderSize = {w.inW, w.inH};
    dispatch.upscaleSize = {w.outW, w.outH};
    dispatch.enableSharpening = true;
    dispatch.sharpness = 0.3f;
    dispatch.frameTimeDelta = job.dtMs;
    dispatch.preExposure = 1.f;
    dispatch.reset = reset;
    dispatch.cameraFar = farPlane;
    dispatch.cameraNear = m22 * farPlane / (m22 - 1.f);
    dispatch.cameraFovAngleVertical = 2.f * std::atan(1.f / std::max(job.persp[2], 0.01f));
    dispatch.viewSpaceToMetersFactor = 0.03f; // Fox is about 60 units tall
    dispatch.flags = FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
    const auto result = w.ffxDispatch(&w.fsr, &dispatch.header);
    ok = result == FFX_API_RETURN_OK;
    error = result;
  }
  barriers(false);
  if (!run_list()) {
    ok = false;
  }
  w.fresh = false;
  if (!ok) {
    fail(w.kind, "a frame failed", error);
  }
}
} // namespace

// ---------------------------------------------------------------- render worker entry points
void before_submit() {
  t_present = nullptr;
  if (!w.pending) {
    return;
  }
  w.pending = false;
  webgpu::g_queue.Submit(1, &w.firstHalf);
  w.firstHalf = {};
  evaluate();
}

void shutdown() noexcept {
  if (w.device) {
    release_feature();
    if (w.ngxReady) {
      NVSDK_NGX_D3D12_DestroyParameters(w.ngxParams);
      NVSDK_NGX_D3D12_Shutdown1(w.device.Get());
    }
  }
  w = {};
  m.motion = {};
  m.outColor = {};
  m.outDepth = {};
  m.active = false;
  t_present = nullptr;
}

const TextureWithSampler* present_override() noexcept { return t_present; }

// ---------------------------------------------------------------- main thread entry points
void begin_frame() {
  ++m.frame;
  m.inScene = false;
  m.sceneDone = false;
  m.drawKey = 0;
  t_present = nullptr;
  const auto& fb = webgpu::g_frameBuffer;
  const uint32_t bit = m.kind == Dlss ? 1u : 2u;
  const bool want = m.kind != Off && fb.texture && (support() & bit) != 0;
  if (!want) {
    if (m.active) {
      gpu_synchronize();
      m.motion = {};
      m.outColor = {};
      m.outDepth = {};
      m.upscaling = false;
      m.history[0].clear();
      m.history[1].clear();
      m.active = false;
    }
    return;
  }
  uint32_t outW = fb.size.width;
  uint32_t outH = fb.size.height;
  if (m.ratio > 1.01f) {
    const auto size = window::frame_buffer_size_for_scale(m.outScale);
    // Both sizes come from the same rules; until the smaller one is in place there is nothing to upscale.
    if (size.x > outW && size.y > outH) {
      outW = size.x;
      outH = size.y;
    }
  }
  const bool bigger = outW != fb.size.width || outH != fb.size.height;
  if (!m.active || bigger != m.upscaling || !same_size(m.motion, fb.size.width, fb.size.height) ||
      (bigger && !same_size(m.outColor, outW, outH))) {
    gpu_synchronize();
    m.motion = make_target("Motion vectors", fb.size.width, fb.size.height, MotionFormat);
    m.outColor = {};
    m.outDepth = {};
    if (bigger) {
      m.outColor = webgpu::create_render_texture(outW, outH, false);
      m.outDepth = make_target("Full-size depth", outW, outH, webgpu::g_graphicsConfig.depthFormat);
    }
    m.upscaling = bigger;
    m.active = true;
    m.cut = true;
  }
  m.cur ^= 1;
  m.history[m.cur].clear();
}

bool motion_target() noexcept { return m.active && !m.sceneDone; }
bool output_target() noexcept { return m.active && m.sceneDone && m.upscaling; }
const TextureWithSampler& motion_buffer() noexcept { return m.motion; }
const TextureWithSampler& output_color() noexcept { return m.outColor; }
const TextureWithSampler& output_depth() noexcept { return m.outDepth; }

bool jitter(float& x, float& y) noexcept {
  if (!m.inScene) {
    return false;
  }
  x = m.jitterNdc[0];
  y = m.jitterNdc[1];
  return true;
}

float lod_bias() noexcept { return m.inScene && m.upscaling ? -std::log2(m.ratio) : 0.f; }

// A mesh is recognised from one frame to the next by the start of its vertex data (indices, the same every frame, also
// for characters, whose vertex arrays alternate between two buffers).
void note_draw(const uint8_t* vertices, size_t size, uint32_t count, bool matrixIndexed) noexcept {
  if (!m.inScene) {
    m.drawKey = 0;
    return;
  }
  const uint32_t meta[2] = {count, static_cast<uint32_t>(size)};
  m.drawKey = xxh3_hash_s(vertices, std::min<size_t>(size, 64), xxh3_hash_s(meta, sizeof(meta)));
  m.drawMtx = std::min<uint32_t>(matrixIndexed && size != 0 ? vertices[0] / 3u : gx::g_gxState.currentPnMtx, gx::MaxPnMtx - 1);
}

void append_motion(ByteBuffer& buf, bool perspective) {
  const auto& now = gx::g_gxState.pnMtx;
  const Entry* match = nullptr;
  if (m.inScene && perspective && m.drawKey != 0) {
    auto& cur = m.history[m.cur];
    const auto& old = m.history[m.cur ^ 1];
    const auto& p = now[m.drawMtx].pos;
    const float x = p.m0[3], y = p.m1[3], z = p.m2[3];
    if (!m.cut) {
      if (const auto it = old.heads.find(m.drawKey); it != old.heads.end()) {
        // Several objects can share a mesh: take the one nearest to where this one would have been standing still.
        const auto& r = m.reproject;
        const float ex = r[0] * x + r[1] * y + r[2] * z + r[3];
        const float ey = r[4] * x + r[5] * y + r[6] * z + r[7];
        const float ez = r[8] * x + r[9] * y + r[10] * z + r[11];
        const float reach = std::max(60.f, 0.2f * std::sqrt(ex * ex + ey * ey + ez * ez));
        float best = reach * reach;
        uint32_t left = 64;
        for (uint32_t i = it->second; i != EndOfList && left-- != 0; i = old.entries[i].next) {
          const auto& q = old.entries[i].pos[m.drawMtx];
          const float dx = q.m0[3] - ex, dy = q.m1[3] - ey, dz = q.m2[3] - ez;
          const float d = dx * dx + dy * dy + dz * dz;
          if (d < best) {
            best = d;
            match = &old.entries[i];
          }
        }
      }
    }
    const auto index = static_cast<uint32_t>(cur.entries.size());
    auto [head, inserted] = cur.heads.try_emplace(m.drawKey, index);
    auto& entry = cur.entries.emplace_back();
    entry.next = inserted ? EndOfList : head->second;
    head->second = index;
    for (uint32_t i = 0; i < gx::MaxPnMtx; ++i) {
      entry.pos[i] = now[i].pos;
    }
  }
  buf.append(Vec4<float>{match != nullptr ? 1.f : 0.f, 0.f, 0.f, 0.f});
  for (uint32_t i = 0; i < gx::MaxPnMtx; ++i) {
    buf.append(match != nullptr ? match->pos[i] : now[i].pos);
  }
}
} // namespace aurora::gfx::upscale

using namespace aurora::gfx;
using namespace aurora::gfx::upscale;

// kind: 0 off, 1 DLSS, 2 FSR. quality: 0 native (DLAA / FSR Native AA), 1 quality, 2 balanced, 3 performance.
// outScale: the size the finished picture gets, as a render scale; ratio: how much smaller the scene is drawn.
extern "C" void aurora_fh_set_temporal(int kind, int quality, float outScale, float ratio) {
  m.kind = std::clamp(kind, 0, 2);
  m.quality = std::clamp(quality, 0, 3);
  m.outScale = outScale;
  m.ratio = ratio;
}
extern "C" int aurora_fh_temporal_support(void) { return static_cast<int>(support()); }
extern "C" void aurora_fh_temporal_dir(const wchar_t* dir) { g_dataDir = dir != nullptr ? dir : L""; }

// The game has set up its camera and is about to draw the 3D scene.
extern "C" void aurora_fh_scene_camera(const float* view, float offsetX, float offsetZ) {
  if (!m.active || m.sceneDone) {
    return;
  }
  aurora::gx::fifo::drain();
  std::memcpy(m.view.data(), view, sizeof(m.view));
  std::memcpy(m.persp, g_fhPersp, sizeof(m.persp));
  m.offset[0] = offsetX;
  m.offset[1] = offsetZ;
  m.cut = m.lastSceneFrame + 1 != m.frame;
  if (!m.cut) {
    m.reproject = make_reproject();
    const auto& r = m.reproject;
    const float moved = r[3] * r[3] + r[7] * r[7] + r[11] * r[11];
    m.cut = !(moved < 250.f * 250.f) || r[10] < 0.8f; // another camera angle: nothing of the last picture is useful
  }
  if (m.cut) {
    m.reproject = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    std::memcpy(m.prevPersp, m.persp, sizeof(m.prevPersp));
  }
  const auto& fb = aurora::webgpu::g_frameBuffer.size;
  const float ratio = m.upscaling ? m.ratio : 1.f;
  const uint32_t phases = std::max(16u, static_cast<uint32_t>(std::ceil(8.f * ratio * ratio)));
  m.phase = (m.phase + 1) % phases;
  m.jitterPx[0] = halton(m.phase + 1, 2) - 0.5f;
  m.jitterPx[1] = halton(m.phase + 1, 3) - 0.5f;
  if (m.kind == Dlss && !m.upscaling) {
    m.jitterPx[0] = m.jitterPx[1] = 0.f; // nothing will smooth the shake out
  }
  m.jitterNdc[0] = 2.f * m.jitterPx[0] / static_cast<float>(fb.width);
  m.jitterNdc[1] = -2.f * m.jitterPx[1] / static_cast<float>(fb.height);
  m.inScene = true;
  aurora::gx::g_gxState.dirty |= aurora::gx::DirtyUniform;
}

// The 3D scene is complete; the HUD comes next.
static void upscaler_scene_end() {
  if (!m.active || !m.inScene) {
    return;
  }
  if (g_task == InvalidEncoderTask) {
    g_task = register_encoder_task_type({.label = "Upscaler", .callback = encode});
  }
  const auto now = std::chrono::steady_clock::now();
  Payload job{};
  std::memcpy(job.persp, m.persp, sizeof(job.persp));
  std::memcpy(job.prevPersp, m.prevPersp, sizeof(job.prevPersp));
  std::memcpy(job.reproject, m.reproject.data(), sizeof(job.reproject));
  std::memcpy(job.jitterPx, m.jitterPx, sizeof(job.jitterPx));
  job.dtMs = std::clamp(std::chrono::duration<float, std::milli>(now - m.lastScene).count(), 1.f, 100.f);
  job.reset = m.cut ? 1 : 0;
  job.kind = static_cast<uint8_t>(m.kind);
  job.quality = static_cast<uint8_t>(m.upscaling ? m.quality : 0);
  if (!push_encoder_task(g_task, &job, sizeof(job))) { // also draws everything still queued, with the jitter on
    m.inScene = false;
    return;
  }
  m.inScene = false;
  m.sceneDone = true;
  m.lastScene = now;
  m.lastSceneFrame = m.frame;
  m.prevView = m.view;
  std::memcpy(m.prevPersp, m.persp, sizeof(m.prevPersp));
  std::memcpy(m.prevOffset, m.offset, sizeof(m.prevOffset));
  if (m.upscaling) {
    t_present = &m.outColor;
  }
  retarget_efb();
}
extern "C" void aurora_fh_scene_end(void) {
  upscaler_scene_end();
  aurora::webgpu::final_pass::scene_end();
}
#endif
