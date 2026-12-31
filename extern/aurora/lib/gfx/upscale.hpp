#pragma once
// DLSS / DLAA (NVIDIA NGX) and FSR (AMD FidelityFX) for the Windows Direct3D 12 build. Everywhere else, and whenever the
// setting is off, every query below answers "no" and the renderer behaves exactly as it did without this file.

#include "../webgpu/gpu.hpp"

#include <aurora/math.hpp>

#include <cstddef>
#include <cstdint>

namespace aurora {
class ByteBuffer;
}

namespace aurora::gfx::upscale {
inline constexpr wgpu::TextureFormat MotionFormat = wgpu::TextureFormat::RGBA16Float; // xy: motion, w: how see-through what was drawn there is
inline constexpr wgpu::TextureFormat SharedMotionFormat = wgpu::TextureFormat::RG16Float;
// Written where a pixel has no motion of its own: the camera's motion is used there instead.
inline constexpr float NoMotion = 100.f;

#ifdef _WIN32
// --- main thread
void begin_frame();                                 // before a frame is recorded
bool motion_target() noexcept;                      // the EFB carries the motion attachment right now
bool output_target() noexcept;                      // the EFB is the full-size one right now (after the 3D scene)
const webgpu::TextureWithSampler& motion_buffer() noexcept;
const webgpu::TextureWithSampler& output_color() noexcept;
const webgpu::TextureWithSampler& output_depth() noexcept;
bool jitter(float& x, float& y) noexcept;           // clip-space offset for the scene's perspective draws
float lod_bias() noexcept;
void note_draw(const uint8_t* vertices, size_t size, uint32_t count, bool matrixIndexed) noexcept;
void append_motion(ByteBuffer& buf, bool perspective); // per-draw uniforms: flags, then last frame's matrices
// --- either thread
const webgpu::TextureWithSampler* present_override() noexcept;
// --- render worker
void before_submit();
void shutdown() noexcept;
#else
inline void begin_frame() {}
inline bool motion_target() noexcept { return false; }
inline bool output_target() noexcept { return false; }
inline const webgpu::TextureWithSampler* present_override() noexcept { return nullptr; }
inline void before_submit() {}
inline void shutdown() noexcept {}
#endif
} // namespace aurora::gfx::upscale
