// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIDEO_PLAYER_LINUX_FALLBACK_POLICY_H_
#define VIDEO_PLAYER_LINUX_FALLBACK_POLICY_H_

#include <optional>
#include <string>

namespace video_player_linux {

// Active Flutter texture renderer tier.
enum class RendererType {
  // Tier 1: FlTextureGL + shared GstGLContext.
  kGlTexture,
  // Tier 2: FlPixelBufferTexture + RGBA appsink.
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

// Wire string representation matching VideoPlayerLinuxRendererType.
std::string RendererTypeToWireString(RendererType type);

// Parses VIDEO_PLAYER_LINUX_RENDERER ("software", "gl", "auto", etc.).
RendererPreference ParseRendererPreference(
    const std::optional<std::string>& env_value);

// Returns true if a GStreamer element factory name or klass represents a
// hardware-accelerated video decoder (e.g. va*, vaapi*, nv*, v4l2*, or klass
// containing "Hardware").
bool IsHardwareDecoderFactory(const std::string& factory_name,
                              const std::string& klass = "");

// Stateful tiered degradation controller for a single video player instance.
class FallbackPolicy {
 public:
  FallbackPolicy() = default;

  // Selects the initial renderer tier based on compile-time GL availability,
  // environment override, and runtime EGL/GLX context probing.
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

}  // namespace video_player_linux

#endif  // VIDEO_PLAYER_LINUX_FALLBACK_POLICY_H_
