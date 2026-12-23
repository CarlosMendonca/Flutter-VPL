// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#include "fallback_policy.h"

#include <algorithm>
#include <cctype>

namespace video_player_linux {
namespace {

std::string ToLowerAscii(std::string_view sv) {
  std::string s(sv);
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

bool IsTruthyEnvValue(std::string_view value) {
  const std::string lower = ToLowerAscii(value);
  return lower == "1" || lower == "true" || lower == "yes" || lower == "on";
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

bool IsSoftwareGlRenderer(std::string_view renderer) {
  if (renderer.empty()) {
    return false;
  }
  const std::string lower = ToLowerAscii(renderer);
  constexpr std::string_view kSoftwareRenderers[] = {
      "llvmpipe",
      "softpipe",
      "swrast",
      "lavapipe",
      "swiftshader",
  };
  for (const std::string_view token : kSoftwareRenderers) {
    if (lower.find(token) != std::string::npos) {
      return true;
    }
  }
  return false;
}

std::string FormatSoftwareGlFallbackReason(std::string_view renderer) {
  if (renderer.empty()) {
    return "Software GL renderer detected; using pixel buffer renderer";
  }
  return "Software GL renderer detected (" + std::string(renderer) +
         "); using pixel buffer renderer";
}

GlContextProbeDecision EvaluateGlContextProbe(bool has_valid_egl_context,
                                              std::string_view gl_renderer) {
  if (!has_valid_egl_context) {
    return GlContextProbeDecision{
        /*usable_for_gl_texture=*/false,
        "No active Flutter EGL context available; using pixel buffer renderer",
    };
  }
  if (gl_renderer.empty()) {
    return GlContextProbeDecision{
        /*usable_for_gl_texture=*/false,
        "OpenGL renderer string unavailable; using pixel buffer renderer",
    };
  }
  if (IsSoftwareGlRenderer(gl_renderer)) {
    return GlContextProbeDecision{
        /*usable_for_gl_texture=*/false,
        FormatSoftwareGlFallbackReason(gl_renderer),
    };
  }
  return GlContextProbeDecision{
      /*usable_for_gl_texture=*/true,
      "",
  };
}

std::optional<std::string> DetectSoftwareGlFromEnv(
    const std::optional<std::string>& libgl_always_software,
    const std::optional<std::string>& gallium_driver,
    const std::optional<std::string>& mesa_loader_driver_override) {
  if (libgl_always_software.has_value() &&
      IsTruthyEnvValue(*libgl_always_software)) {
    return "Software GL renderer configured via LIBGL_ALWAYS_SOFTWARE; "
           "using pixel buffer renderer";
  }
  if (gallium_driver.has_value() && IsSoftwareGlRenderer(*gallium_driver)) {
    return FormatSoftwareGlFallbackReason(*gallium_driver);
  }
  if (mesa_loader_driver_override.has_value() &&
      IsSoftwareGlRenderer(*mesa_loader_driver_override)) {
    return FormatSoftwareGlFallbackReason(*mesa_loader_driver_override);
  }
  return std::nullopt;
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

const std::vector<std::string_view>& SafeLinuxAudioSinkCandidates() {
  static const std::vector<std::string_view> kCandidates = {
      "pulsesink",
      "pipewiresink",
      "alsasink",
      "osssink",
      "oss4sink",
  };
  return kCandidates;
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

std::optional<RendererFallbackTransition>
FallbackPolicy::OnGlContextProbeResult(const GlContextProbeDecision& decision) {
  if (decision.usable_for_gl_texture) {
    return std::nullopt;
  }
  return OnGlRendererFailure(decision.fallback_reason);
}

std::optional<RendererFallbackTransition>
FallbackPolicy::OnUnsharedGlTextureRejected(const std::string& detail) {
  const std::string reason =
      detail.empty()
          ? "Unshared OpenGL texture ID rejected in Flutter context; "
            "using pixel buffer renderer"
          : detail;
  return OnGlRendererFailure(reason);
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

void HardwareAccelerationState::OnPipelineBuildStarted(
    bool is_rebuild,
    bool software_decode_forced) {
  pipeline_hw_ = false;
  if (!is_rebuild || software_decode_forced) {
    confirmed_hw_ = false;
  }
}

void HardwareAccelerationState::OnHardwareDecoderPlugged() {
  pipeline_hw_ = true;
  confirmed_hw_ = true;
}

void HardwareAccelerationState::OnPipelinePrerolled() {
  confirmed_hw_ = pipeline_hw_;
}

}  // namespace video_player_linux
