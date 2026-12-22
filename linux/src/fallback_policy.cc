// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "fallback_policy.h"

#include <algorithm>
#include <cctype>

namespace video_player_linux {
namespace {

std::string ToLowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

bool StartsWith(const std::string& s, const std::string& prefix) {
  return s.rfind(prefix, 0) == 0;
}

bool EndsWith(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

std::string RendererTypeToWireString(RendererType type) {
  switch (type) {
    case RendererType::kGlTexture:
      return "gl_texture";
    case RendererType::kPixelBuffer:
      return "pixel_buffer";
  }
  return "pixel_buffer";
}

RendererPreference ParseRendererPreference(
    const std::optional<std::string>& env_value) {
  if (!env_value.has_value() || env_value->empty()) {
    return RendererPreference::kAuto;
  }
  const std::string lower = ToLowerAscii(*env_value);
  if (lower == "software" || lower == "pixel_buffer" || lower == "cpu") {
    return RendererPreference::kSoftware;
  }
  if (lower == "gl" || lower == "gl_texture" || lower == "hardware") {
    return RendererPreference::kGl;
  }
  return RendererPreference::kAuto;
}

bool IsHardwareDecoderFactory(const std::string& factory_name,
                              const std::string& klass) {
  const std::string lower_klass = ToLowerAscii(klass);
  if (lower_klass.find("hardware") != std::string::npos) {
    return true;
  }

  const std::string lower = ToLowerAscii(factory_name);
  if (lower.empty()) {
    return false;
  }

  // VA-API (legacy gstreamer-vaapi and modern gst-plugins-bad va plugin).
  if (StartsWith(lower, "vaapi")) {
    return true;
  }
  if (StartsWith(lower, "va") &&
      (EndsWith(lower, "dec") || StartsWith(lower, "vah26") ||
       StartsWith(lower, "vavp") || StartsWith(lower, "vaav1") ||
       StartsWith(lower, "vampeg") || StartsWith(lower, "vajpeg") ||
       StartsWith(lower, "vavc1"))) {
    return true;
  }

  // NVIDIA NVDEC / NVCodec / Jetson nvv4l2.
  if (StartsWith(lower, "nv") &&
      (lower.find("dec") != std::string::npos || StartsWith(lower, "nvv4l2") ||
       StartsWith(lower, "nvcodec"))) {
    return true;
  }

  // Video4Linux2 stateless/stateful hardware decoders.
  if (StartsWith(lower, "v4l2") && lower.find("dec") != std::string::npos) {
    return true;
  }

  return false;
}

RendererType FallbackPolicy::Initialize(
    bool compile_time_gl_available,
    RendererPreference preference,
    bool runtime_gl_context_available,
    const std::string& gl_unavailable_reason) {
  if (preference == RendererPreference::kSoftware) {
    active_renderer_ = RendererType::kPixelBuffer;
    fallback_reason_ =
        "Forced software renderer via VIDEO_PLAYER_LINUX_RENDERER=software";
    return active_renderer_;
  }

  if (!compile_time_gl_available) {
    active_renderer_ = RendererType::kPixelBuffer;
    fallback_reason_ =
        "Plugin built without GStreamer OpenGL support (gstreamer-gl-1.0)";
    return active_renderer_;
  }

  if (!runtime_gl_context_available) {
    active_renderer_ = RendererType::kPixelBuffer;
    fallback_reason_ = gl_unavailable_reason.empty()
                           ? "Shared OpenGL context unavailable at runtime"
                           : gl_unavailable_reason;
    return active_renderer_;
  }

  active_renderer_ = RendererType::kGlTexture;
  fallback_reason_ = std::nullopt;
  return active_renderer_;
}

std::optional<RendererFallbackTransition> FallbackPolicy::OnGlRendererFailure(
    const std::string& reason) {
  if (active_renderer_ != RendererType::kGlTexture) {
    return std::nullopt;
  }
  const std::string effective_reason =
      reason.empty() ? "OpenGL texture pipeline failed at runtime" : reason;
  active_renderer_ = RendererType::kPixelBuffer;
  fallback_reason_ = effective_reason;
  return RendererFallbackTransition{
      RendererType::kGlTexture,
      RendererType::kPixelBuffer,
      effective_reason,
  };
}

bool FallbackPolicy::ShouldRetryWithSoftwareDecode(
    bool is_preroll_or_decode_error,
    bool hardware_decoder_active) {
  if (!is_preroll_or_decode_error || !hardware_decoder_active ||
      hw_decode_retry_attempted_) {
    return false;
  }
  hw_decode_retry_attempted_ = true;
  software_decode_forced_ = true;
  return true;
}

bool FallbackPolicy::OnAudioSinkFailure(const std::string& reason) {
  if (audio_muted_to_fakesink_) {
    return false;
  }
  audio_muted_to_fakesink_ = true;
  audio_fallback_reason_ =
      reason.empty() ? "Audio sink unavailable; continuing with silent fakesink"
                     : reason;
  return true;
}

}  // namespace video_player_linux
