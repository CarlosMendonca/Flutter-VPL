// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#ifndef VIDEO_PLAYER_LINUX_FALLBACK_POLICY_H_
#define VIDEO_PLAYER_LINUX_FALLBACK_POLICY_H_

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace video_player_linux {

// Active Flutter texture renderer tier.
enum class RendererType {
  // Tier 1: FlTextureGL + Flutter-shared GstGLContext.
  kGlTexture,
  // Tier 2: FlPixelBufferTexture (or CPU-upload fallback) + RGBA appsink.
  kPixelBuffer,
};

// Caller/environment renderer preference from VIDEO_PLAYER_LINUX_RENDERER.
enum class RendererPreference {
  kAuto,
  kGl,
  kSoftware,
};

// Emitted when a player degrades from one renderer tier to another at runtime.
struct RendererFallbackTransition {
  RendererType from_renderer;
  RendererType to_renderer;
  std::string reason;
};

// Decision returned by EvaluateGlContextProbe() after inspecting Flutter's
// active EGL context and GL_RENDERER string on the raster thread.
struct GlContextProbeDecision {
  bool usable_for_gl_texture = false;
  std::string fallback_reason;
};

// Wire string representation matching VideoPlayerLinuxRendererType.
std::string RendererTypeToWireString(RendererType type);

// Parses VIDEO_PLAYER_LINUX_RENDERER ("software", "gl", "auto", etc.).
RendererPreference ParseRendererPreference(
    const std::optional<std::string>& env_value);

// Returns true if `renderer` (from GL_RENDERER) identifies a CPU/software
// OpenGL rasterizer (llvmpipe, softpipe, swrast, lavapipe, swiftshader),
// matched case-insensitively.
bool IsSoftwareGlRenderer(std::string_view renderer);

// Formats the canonical diagnostic fallbackReason string when a software GL
// renderer is detected.
std::string FormatSoftwareGlFallbackReason(std::string_view renderer);

// Evaluates Flutter's raster-thread EGL context probe result. Software GL
// renderers, missing EGL contexts, and missing GL_RENDERER strings are always
// routed to Tier 2 pixel_buffer rendering.
GlContextProbeDecision EvaluateGlContextProbe(bool has_valid_egl_context,
                                              std::string_view gl_renderer);

// Checks well-known Mesa/OpenGL environment variables (LIBGL_ALWAYS_SOFTWARE,
// GALLIUM_DRIVER, MESA_LOADER_DRIVER_OVERRIDE) to detect software GL before
// creating a GL pipeline. Returns a diagnostic fallbackReason if software GL
// is explicitly configured, or std::nullopt otherwise.
std::optional<std::string> DetectSoftwareGlFromEnv(
    const std::optional<std::string>& libgl_always_software,
    const std::optional<std::string>& gallium_driver,
    const std::optional<std::string>& mesa_loader_driver_override);

// Returns true if a GStreamer element factory name or klass represents a
// hardware-accelerated video decoder (e.g. va*, vaapi*, nv*, v4l2*, or klass
// containing "Hardware").
bool IsHardwareDecoderFactory(const std::string& factory_name,
                              const std::string& klass = "");

// Returns the ordered list of pure-C Linux GStreamer audio sink element
// factory names safe to probe inside a Flutter Linux process.
//
// Deliberately excludes `openalsink` (from gstreamer1.0-plugins-bad), which
// links `libopenal.so.1` (C++): on headless systems with no audio daemon,
// `alcOpenDevice()` throws an internal C++ exception whose unwind is
// intercepted by `libflutter_linux_gtk.so`'s exported `_Unwind_RaiseException`,
// terminating the process with SIGABRT.
const std::vector<std::string_view>& SafeLinuxAudioSinkCandidates();

// Stateful tiered degradation controller for a single video player instance.
class FallbackPolicy {
 public:
  FallbackPolicy() = default;

  // Selects the initial renderer tier based on compile-time GL availability,
  // environment override, and runtime EGL context availability.
  RendererType Initialize(bool compile_time_gl_available,
                          RendererPreference preference,
                          bool runtime_gl_context_available,
                          const std::string& gl_unavailable_reason = "");

  // Handles a runtime GL renderer failure. Transitions kGlTexture ->
  // kPixelBuffer once and returns the transition descriptor; returns
  // std::nullopt if already on kPixelBuffer (caller must fail with
  // renderer_fallback_failed).
  std::optional<RendererFallbackTransition> OnGlRendererFailure(
      const std::string& reason);

  // Applies a raster-thread GL context probe decision. If the probed context
  // is unusable (e.g. software GL renderer or missing EGL context), degrades
  // kGlTexture -> kPixelBuffer with decision.fallback_reason.
  std::optional<RendererFallbackTransition> OnGlContextProbeResult(
      const GlContextProbeDecision& decision);

  // Rejects an unshared/invalid GL texture ID detected via glIsTexture() on
  // Flutter's raster thread and transitions kGlTexture -> kPixelBuffer once.
  std::optional<RendererFallbackTransition> OnUnsharedGlTextureRejected(
      const std::string& detail = "");

  // Handles a preroll/decode failure when a hardware decoder was active.
  // Returns true at most once per player, signaling the caller to deprioritize
  // hardware decoders and retry preroll with software decoding.
  bool ShouldRetryWithSoftwareDecode(bool is_preroll_or_decode_error,
                                     bool hardware_decoder_active);

  // Handles an audio sink failure. Transitions once to silent fakesink
  // fallback and returns true; returns false if already on fakesink.
  bool OnAudioSinkFailure(const std::string& reason);

  RendererType active_renderer() const { return active_renderer_; }
  const std::optional<std::string>& fallback_reason() const {
    return fallback_reason_;
  }
  bool software_decode_forced() const { return software_decode_forced_; }
  bool hw_decode_retry_attempted() const { return hw_decode_retry_attempted_; }
  bool audio_muted_to_fakesink() const { return audio_muted_to_fakesink_; }
  const std::optional<std::string>& audio_fallback_reason() const {
    return audio_fallback_reason_;
  }

 private:
  RendererType active_renderer_ = RendererType::kPixelBuffer;
  std::optional<std::string> fallback_reason_;
  bool software_decode_forced_ = false;
  bool hw_decode_retry_attempted_ = false;
  bool audio_muted_to_fakesink_ = false;
  std::optional<std::string> audio_fallback_reason_;
};

// Tracks whether video decoding is hardware-accelerated without flickering to
// false during an in-flight pipeline rebuild (such as the lazy CPU -> GL sink
// upgrade).
class HardwareAccelerationState {
 public:
  HardwareAccelerationState() = default;

  // Called when a GStreamer pipeline build starts. Always resets the
  // per-pipeline hardware decoder observation, while preserving the last
  // confirmed diagnostics state across non-forced rebuilds until the rebuilt
  // pipeline finishes prerolling.
  void OnPipelineBuildStarted(bool is_rebuild, bool software_decode_forced);

  // Called when a hardware video decoder element is plugged into the active
  // pipeline.
  void OnHardwareDecoderPlugged();

  // Called when the active pipeline finishes prerolling (ASYNC_DONE). Commits
  // the current pipeline's observed hardware decoder state so a rebuilt
  // pipeline that fell back to software decoding truthfully reports false.
  void OnPipelinePrerolled();

  bool is_hardware_accelerated() const { return confirmed_hw_; }

 private:
  bool pipeline_hw_ = false;
  bool confirmed_hw_ = false;
};

}  // namespace video_player_linux

#endif  // VIDEO_PLAYER_LINUX_FALLBACK_POLICY_H_
