// Copyright 2026 Carlos Mendonça
// SPDX-License-Identifier: BSD-3-Clause

#include "fallback_policy.h"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

#include "test_harness.h"

namespace video_player_linux {
namespace {

TEST(FallbackPolicyTest, ParsesRendererPreferenceEnvValues) {
  EXPECT_EQ(ParseRendererPreference(std::nullopt), RendererPreference::kAuto);
  EXPECT_EQ(ParseRendererPreference(std::string("")),
            RendererPreference::kAuto);
  EXPECT_EQ(ParseRendererPreference(std::string("auto")),
            RendererPreference::kAuto);
  EXPECT_EQ(ParseRendererPreference(std::string("software")),
            RendererPreference::kSoftware);
  EXPECT_EQ(ParseRendererPreference(std::string("SOFTWARE")),
            RendererPreference::kSoftware);
  EXPECT_EQ(ParseRendererPreference(std::string("pixel_buffer")),
            RendererPreference::kSoftware);
  EXPECT_EQ(ParseRendererPreference(std::string("gl")), RendererPreference::kGl);
  EXPECT_EQ(ParseRendererPreference(std::string("gl_texture")),
            RendererPreference::kGl);
}

TEST(FallbackPolicyTest, SelectsGlWhenAvailableAndNotOverridden) {
  FallbackPolicy policy;
  const auto selected =
      policy.Initialize(/*compile_time_gl_available=*/true,
                        RendererPreference::kAuto,
                        /*runtime_gl_context_available=*/true);
  EXPECT_EQ(selected, RendererType::kGlTexture);
  EXPECT_EQ(RendererTypeToWireString(selected), "gl_texture");
  EXPECT_FALSE(policy.fallback_reason().has_value());
}

TEST(FallbackPolicyTest, HonorsSoftwareEnvOverride) {
  FallbackPolicy policy;
  const auto selected =
      policy.Initialize(/*compile_time_gl_available=*/true,
                        RendererPreference::kSoftware,
                        /*runtime_gl_context_available=*/true);
  EXPECT_EQ(selected, RendererType::kPixelBuffer);
  EXPECT_EQ(RendererTypeToWireString(selected), "pixel_buffer");
  ASSERT_TRUE(policy.fallback_reason().has_value());
  EXPECT_FALSE(policy.fallback_reason()->empty());
}

TEST(FallbackPolicyTest, FallsBackWhenCompileOrRuntimeGlUnavailable) {
  FallbackPolicy no_compile_gl;
  EXPECT_EQ(no_compile_gl.Initialize(false, RendererPreference::kAuto, true),
            RendererType::kPixelBuffer);
  EXPECT_TRUE(no_compile_gl.fallback_reason().has_value());

  FallbackPolicy no_runtime_gl;
  EXPECT_EQ(no_runtime_gl.Initialize(true, RendererPreference::kAuto, false,
                                     "Headless Xvfb without EGL"),
            RendererType::kPixelBuffer);
  ASSERT_TRUE(no_runtime_gl.fallback_reason().has_value());
  EXPECT_EQ(*no_runtime_gl.fallback_reason(), "Headless Xvfb without EGL");
}

TEST(FallbackPolicyTest, RuntimeGlFailureTransitionsOnceToPixelBuffer) {
  FallbackPolicy policy;
  ASSERT_EQ(policy.Initialize(true, RendererPreference::kAuto, true),
            RendererType::kGlTexture);

  const auto transition = policy.OnGlRendererFailure("glsinkbin link failed");
  ASSERT_TRUE(transition.has_value());
  EXPECT_EQ(transition->from_renderer, RendererType::kGlTexture);
  EXPECT_EQ(transition->to_renderer, RendererType::kPixelBuffer);
  EXPECT_EQ(transition->reason, "glsinkbin link failed");
  EXPECT_EQ(policy.active_renderer(), RendererType::kPixelBuffer);
  ASSERT_TRUE(policy.fallback_reason().has_value());

  // Second failure cannot degrade further.
  EXPECT_FALSE(policy.OnGlRendererFailure("appsink failed").has_value());
}

TEST(FallbackPolicyTest, RetriesSoftwareDecodeAtMostOnceOnHardwareFailure) {
  FallbackPolicy policy;
  // Non-hardware or non-decode error should not trigger retry.
  EXPECT_FALSE(policy.ShouldRetryWithSoftwareDecode(false, true));
  EXPECT_FALSE(policy.ShouldRetryWithSoftwareDecode(true, false));
  EXPECT_FALSE(policy.software_decode_forced());

  // First hardware decode preroll failure triggers single retry.
  EXPECT_TRUE(policy.ShouldRetryWithSoftwareDecode(true, true));
  EXPECT_TRUE(policy.software_decode_forced());
  EXPECT_TRUE(policy.hw_decode_retry_attempted());

  // Second failure must not loop.
  EXPECT_FALSE(policy.ShouldRetryWithSoftwareDecode(true, true));
}

TEST(FallbackPolicyTest, DetectsHardwareDecoderFactoriesAccurately) {
  EXPECT_TRUE(IsHardwareDecoderFactory("vah264dec"));
  EXPECT_TRUE(IsHardwareDecoderFactory("vaapih264dec"));
  EXPECT_TRUE(IsHardwareDecoderFactory("vaapidecodebin"));
  EXPECT_TRUE(IsHardwareDecoderFactory("nvh264dec"));
  EXPECT_TRUE(IsHardwareDecoderFactory("nvdec"));
  EXPECT_TRUE(IsHardwareDecoderFactory("nvv4l2decoder"));
  EXPECT_TRUE(IsHardwareDecoderFactory("v4l2h264dec"));
  EXPECT_TRUE(
      IsHardwareDecoderFactory("customdec", "Codec/Decoder/Video/Hardware"));

  EXPECT_FALSE(IsHardwareDecoderFactory("avdec_h264", "Codec/Decoder/Video"));
  EXPECT_FALSE(IsHardwareDecoderFactory("vp8dec", "Codec/Decoder/Video"));
  EXPECT_FALSE(IsHardwareDecoderFactory("vp9dec", "Codec/Decoder/Video"));
  EXPECT_FALSE(IsHardwareDecoderFactory("vorbisdec", "Codec/Decoder/Audio"));
  EXPECT_FALSE(IsHardwareDecoderFactory("dav1ddec", "Codec/Decoder/Video"));
  EXPECT_FALSE(IsHardwareDecoderFactory("openh264dec", "Codec/Decoder/Video"));
}

TEST(FallbackPolicyTest, AudioSinkFallbackTransitionsOnceToFakesink) {
  FallbackPolicy policy;
  EXPECT_FALSE(policy.audio_muted_to_fakesink());
  EXPECT_TRUE(policy.OnAudioSinkFailure("No PulseAudio/PipeWire daemon"));
  EXPECT_TRUE(policy.audio_muted_to_fakesink());
  ASSERT_TRUE(policy.audio_fallback_reason().has_value());
  EXPECT_FALSE(policy.OnAudioSinkFailure("fakesink error"));
}

TEST(FallbackPolicyTest, DetectsSoftwareGlRenderersCaseInsensitively) {
  // Known CPU/software OpenGL renderers in lowercase, uppercase, mixed-case,
  // and realistic Mesa/Vulkan-over-CPU renderer strings.
  EXPECT_TRUE(IsSoftwareGlRenderer("llvmpipe"));
  EXPECT_TRUE(IsSoftwareGlRenderer("LLVMPIPE"));
  EXPECT_TRUE(IsSoftwareGlRenderer("llvmpipe (LLVM 21.1.8, 256 bits)"));
  EXPECT_TRUE(IsSoftwareGlRenderer("softpipe"));
  EXPECT_TRUE(IsSoftwareGlRenderer("SoftPipe (Gallium 0.4)"));
  EXPECT_TRUE(IsSoftwareGlRenderer("swrast"));
  EXPECT_TRUE(IsSoftwareGlRenderer("Gallium 0.4 on SWRAST"));
  EXPECT_TRUE(IsSoftwareGlRenderer("lavapipe"));
  EXPECT_TRUE(IsSoftwareGlRenderer("zink Vulkan 1.3(llvmpipe (LLVM 19.1.0))"));
  EXPECT_TRUE(IsSoftwareGlRenderer("LavaPipe CPU Vulkan"));
  EXPECT_TRUE(IsSoftwareGlRenderer("SwiftShader"));
  EXPECT_TRUE(IsSoftwareGlRenderer("Google SwiftShader"));
  EXPECT_TRUE(IsSoftwareGlRenderer("SWIFTSHADER Device (Subzero)"));

  // Real hardware GPUs and empty strings must not match.
  EXPECT_FALSE(IsSoftwareGlRenderer(""));
  EXPECT_FALSE(IsSoftwareGlRenderer("Mesa Intel(R) Xe Graphics"));
  EXPECT_FALSE(IsSoftwareGlRenderer("Mesa Intel(R) UHD Graphics 630 (CFL GT2)"));
  EXPECT_FALSE(IsSoftwareGlRenderer("AMD Radeon RX 7900"));
  EXPECT_FALSE(IsSoftwareGlRenderer("AMD Radeon RX 7900 XTX (radeonsi, navi31)"));
  EXPECT_FALSE(IsSoftwareGlRenderer("NVIDIA GeForce RTX 4090"));
  EXPECT_FALSE(IsSoftwareGlRenderer("NVIDIA GeForce RTX 4090/PCIe/SSE2"));
  EXPECT_FALSE(IsSoftwareGlRenderer("Mali-G78"));
  EXPECT_FALSE(IsSoftwareGlRenderer("Apple M2"));
}

TEST(FallbackPolicyTest, FormatsSoftwareGlFallbackReasonClearly) {
  EXPECT_EQ(
      FormatSoftwareGlFallbackReason("llvmpipe (LLVM 21.1.8, 256 bits)"),
      "Software GL renderer detected (llvmpipe (LLVM 21.1.8, 256 bits)); "
      "using pixel buffer renderer");
  EXPECT_EQ(FormatSoftwareGlFallbackReason(""),
            "Software GL renderer detected; using pixel buffer renderer");
}

TEST(FallbackPolicyTest, EvaluatesGlContextProbeDecisions) {
  const auto no_egl = EvaluateGlContextProbe(false, "Mesa Intel(R) Xe Graphics");
  EXPECT_FALSE(no_egl.usable_for_gl_texture);
  EXPECT_FALSE(no_egl.fallback_reason.empty());

  const auto empty_renderer = EvaluateGlContextProbe(true, "");
  EXPECT_FALSE(empty_renderer.usable_for_gl_texture);
  EXPECT_FALSE(empty_renderer.fallback_reason.empty());

  const auto llvmpipe =
      EvaluateGlContextProbe(true, "llvmpipe (LLVM 21.1.8, 256 bits)");
  EXPECT_FALSE(llvmpipe.usable_for_gl_texture);
  EXPECT_EQ(
      llvmpipe.fallback_reason,
      "Software GL renderer detected (llvmpipe (LLVM 21.1.8, 256 bits)); "
      "using pixel buffer renderer");

  const auto hw_gpu =
      EvaluateGlContextProbe(true, "Mesa Intel(R) Xe Graphics");
  EXPECT_TRUE(hw_gpu.usable_for_gl_texture);
  EXPECT_TRUE(hw_gpu.fallback_reason.empty());
}

TEST(FallbackPolicyTest, DetectsSoftwareGlFromEnvironmentHints) {
  EXPECT_FALSE(DetectSoftwareGlFromEnv(std::nullopt, std::nullopt, std::nullopt)
                   .has_value());
  EXPECT_FALSE(DetectSoftwareGlFromEnv(std::string("0"), std::string("radeonsi"),
                                       std::string("iris"))
                   .has_value());

  const auto always_sw =
      DetectSoftwareGlFromEnv(std::string("1"), std::nullopt, std::nullopt);
  ASSERT_TRUE(always_sw.has_value());
  EXPECT_NE(always_sw->find("LIBGL_ALWAYS_SOFTWARE"), std::string::npos);

  const auto always_sw_true =
      DetectSoftwareGlFromEnv(std::string("TRUE"), std::nullopt, std::nullopt);
  EXPECT_TRUE(always_sw_true.has_value());

  const auto gallium_sw = DetectSoftwareGlFromEnv(
      std::nullopt, std::string("llvmpipe"), std::nullopt);
  ASSERT_TRUE(gallium_sw.has_value());
  EXPECT_NE(gallium_sw->find("llvmpipe"), std::string::npos);

  const auto loader_sw = DetectSoftwareGlFromEnv(
      std::nullopt, std::nullopt, std::string("swrast"));
  ASSERT_TRUE(loader_sw.has_value());
  EXPECT_NE(loader_sw->find("swrast"), std::string::npos);
}

TEST(FallbackPolicyTest, RoutesSoftwareGlProbeResultToPixelBuffer) {
  FallbackPolicy policy;
  ASSERT_EQ(policy.Initialize(true, RendererPreference::kAuto, true),
            RendererType::kGlTexture);

  // Hardware GPU probe keeps GL texture renderer active.
  const auto hw_decision =
      EvaluateGlContextProbe(true, "AMD Radeon RX 7900");
  EXPECT_FALSE(policy.OnGlContextProbeResult(hw_decision).has_value());
  EXPECT_EQ(policy.active_renderer(), RendererType::kGlTexture);
  EXPECT_FALSE(policy.fallback_reason().has_value());

  // Software GL probe transitions to pixel_buffer with clear reason.
  const auto sw_decision =
      EvaluateGlContextProbe(true, "llvmpipe (LLVM 21.1.8, 256 bits)");
  const auto transition = policy.OnGlContextProbeResult(sw_decision);
  ASSERT_TRUE(transition.has_value());
  EXPECT_EQ(transition->from_renderer, RendererType::kGlTexture);
  EXPECT_EQ(transition->to_renderer, RendererType::kPixelBuffer);
  EXPECT_EQ(transition->reason, sw_decision.fallback_reason);
  EXPECT_EQ(policy.active_renderer(), RendererType::kPixelBuffer);
  ASSERT_TRUE(policy.fallback_reason().has_value());
  EXPECT_EQ(*policy.fallback_reason(), sw_decision.fallback_reason);
}

TEST(FallbackPolicyTest, RejectsUnsharedGlTextureAndFallsBackOnce) {
  FallbackPolicy policy;
  ASSERT_EQ(policy.Initialize(true, RendererPreference::kGl, true),
            RendererType::kGlTexture);

  const auto transition = policy.OnUnsharedGlTextureRejected();
  ASSERT_TRUE(transition.has_value());
  EXPECT_EQ(transition->from_renderer, RendererType::kGlTexture);
  EXPECT_EQ(transition->to_renderer, RendererType::kPixelBuffer);
  EXPECT_NE(transition->reason.find("Unshared OpenGL texture ID"),
            std::string::npos);
  EXPECT_EQ(policy.active_renderer(), RendererType::kPixelBuffer);
  ASSERT_TRUE(policy.fallback_reason().has_value());
  EXPECT_EQ(*policy.fallback_reason(), transition->reason);

  // Repeated rejection after fallback returns nullopt (no duplicate events).
  EXPECT_FALSE(policy.OnUnsharedGlTextureRejected().has_value());
}

TEST(FallbackPolicyTest, SafeAudioSinkCandidatesPreferStandardPureCSinks) {
  const auto& candidates = SafeLinuxAudioSinkCandidates();
  ASSERT_FALSE(candidates.empty());
  EXPECT_EQ(candidates.front(), "pulsesink");

  auto contains = [&](std::string_view name) {
    return std::find(candidates.begin(), candidates.end(), name) !=
           candidates.end();
  };
  EXPECT_TRUE(contains("pulsesink"));
  EXPECT_TRUE(contains("pipewiresink"));
  EXPECT_TRUE(contains("alsasink"));
  // openalsink must never be probed because libopenal.so.1 C++ exceptions
  // conflict with libflutter_linux_gtk.so's exported unwinder on headless
  // Linux systems.
  EXPECT_FALSE(contains("openalsink"));
  EXPECT_FALSE(contains("autoaudiosink"));
}

TEST(HardwareAccelerationStateTest, TracksInitialStartupLifecycle) {
  HardwareAccelerationState state;
  EXPECT_FALSE(state.is_hardware_accelerated());

  state.OnPipelineBuildStarted(/*is_rebuild=*/false,
                               /*software_decode_forced=*/false);
  EXPECT_FALSE(state.is_hardware_accelerated());

  state.OnHardwareDecoderPlugged();
  EXPECT_TRUE(state.is_hardware_accelerated());

  state.OnPipelinePrerolled();
  EXPECT_TRUE(state.is_hardware_accelerated());
}

TEST(HardwareAccelerationStateTest, PreservesTrueAcrossGlUpgradeRebuild) {
  HardwareAccelerationState state;
  state.OnPipelineBuildStarted(/*is_rebuild=*/false,
                               /*software_decode_forced=*/false);
  state.OnHardwareDecoderPlugged();
  state.OnPipelinePrerolled();
  ASSERT_TRUE(state.is_hardware_accelerated());

  // During a CPU -> GL sink upgrade rebuild, diagnostics must not flicker to
  // false before the rebuilt pipeline plugs its hardware decoder.
  state.OnPipelineBuildStarted(/*is_rebuild=*/true,
                               /*software_decode_forced=*/false);
  EXPECT_TRUE(state.is_hardware_accelerated());

  state.OnHardwareDecoderPlugged();
  EXPECT_TRUE(state.is_hardware_accelerated());

  state.OnPipelinePrerolled();
  EXPECT_TRUE(state.is_hardware_accelerated());
}

TEST(HardwareAccelerationStateTest,
     ClearsToFalseOnRebuildPrerollWithoutHardwareDecoder) {
  HardwareAccelerationState state;
  state.OnPipelineBuildStarted(/*is_rebuild=*/false,
                               /*software_decode_forced=*/false);
  state.OnHardwareDecoderPlugged();
  state.OnPipelinePrerolled();
  ASSERT_TRUE(state.is_hardware_accelerated());

  // Rebuilding preserves the last confirmed state while prerolling...
  state.OnPipelineBuildStarted(/*is_rebuild=*/true,
                               /*software_decode_forced=*/false);
  EXPECT_TRUE(state.is_hardware_accelerated());

  // ...but if the rebuilt pipeline finishes prerolling without plugging any
  // hardware decoder, it truthfully switches back to false.
  state.OnPipelinePrerolled();
  EXPECT_FALSE(state.is_hardware_accelerated());
}

TEST(HardwareAccelerationStateTest,
     ResetsImmediatelyWhenSoftwareDecodeIsForced) {
  HardwareAccelerationState state;
  state.OnPipelineBuildStarted(/*is_rebuild=*/false,
                               /*software_decode_forced=*/false);
  state.OnHardwareDecoderPlugged();
  state.OnPipelinePrerolled();
  ASSERT_TRUE(state.is_hardware_accelerated());

  state.OnPipelineBuildStarted(/*is_rebuild=*/true,
                               /*software_decode_forced=*/true);
  EXPECT_FALSE(state.is_hardware_accelerated());

  state.OnPipelinePrerolled();
  EXPECT_FALSE(state.is_hardware_accelerated());
}

}  // namespace
}  // namespace video_player_linux
