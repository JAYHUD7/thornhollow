#pragma once
// Windows only: the very last pass of a frame. With HDR or Smooth Gradients on, the finished picture is first drawn
// into an 8-bit texture; this pass then hides colour banding and writes the swapchain (8-bit, or 16-bit float for HDR).
// With both off nothing here runs and frames go straight to the swapchain as before.
#include "gpu.hpp"

namespace aurora::webgpu::final_pass {
#ifdef _WIN32
// --- main thread
void tick();                                          // once a frame: follows the settings and the display's HDR switch
void configure(wgpu::SurfaceConfiguration& config);   // picks the swapchain format
void scene_end();                                     // the 3D picture is complete, the HUD comes next
// --- render worker
bool begin(uint32_t width, uint32_t height);          // true: draw the frame into composed() instead of the swapchain
const TextureWithSampler& composed() noexcept;
const TextureWithSampler* overlay() noexcept;         // HDR: menus go in a layer of their own (null: draw them on top)
void encode(const wgpu::CommandEncoder& encoder, const wgpu::TextureView& target, const Viewport& viewport);
void shutdown() noexcept;
#else
inline void configure(wgpu::SurfaceConfiguration&) {}
inline void shutdown() noexcept {}
#endif
} // namespace aurora::webgpu::final_pass
