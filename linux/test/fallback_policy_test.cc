// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "fallback_policy.h"

#include <optional>
#include <string>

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

}  // namespace
}  // namespace video_player_linux
