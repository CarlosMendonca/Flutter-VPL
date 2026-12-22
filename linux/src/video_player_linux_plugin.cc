// Copyright 2026 The Flutter Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "video_player_linux/video_player_linux_plugin.h"

#include <flutter_linux/flutter_linux.h>
#include <gst/gst.h>
#include <limits.h>
#include <unistd.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "gst_video_player.h"
#include "missing_plugin_parser.h"
#include "uri_validator.h"

namespace {

constexpr char kControlChannelName[] = "plugins.flutter.io/video_player_linux";

using video_player_linux::AudioTrackInfo;
using video_player_linux::DiagnosticsSnapshot;
using video_player_linux::GstVideoPlayer;
using video_player_linux::PlayerCreateOptions;
using video_player_linux::VideoTrackInfo;
namespace err_code = video_player_linux::error_code;

struct PluginState {
  FlPluginRegistrar* registrar = nullptr;
  FlMethodChannel* channel = nullptr;
  int64_t next_player_id = 1;
  bool gstreamer_initialized = false;
  bool allow_background_playback = false;
  std::map<int64_t, std::unique_ptr<GstVideoPlayer>> players;

  void DisposeAllPlayers() {
    for (auto& [id, player] : players) {
      if (player != nullptr) {
        player->Dispose();
      }
    }
    players.clear();
  }
};

std::string ResolveFlutterAssetsDirectory() {
  char exe_path[PATH_MAX];
  const ssize_t len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
  if (len <= 0) {
    return "";
  }
  exe_path[len] = '\0';
  g_autofree gchar* exe_dir = g_path_get_dirname(exe_path);
  if (exe_dir == nullptr) {
    return "";
  }
  g_autofree gchar* assets_dir =
      g_build_filename(exe_dir, "data", "flutter_assets", nullptr);
  return assets_dir != nullptr ? std::string(assets_dir) : std::string();
}

FlMethodResponse* MakeError(const std::string& code,
                            const std::string& message,
                            FlValue* details = nullptr) {
  const std::string non_empty =
      message.empty() ? "Unexpected video_player_linux error." : message;
  return FL_METHOD_RESPONSE(
      fl_method_error_response_new(code.c_str(), non_empty.c_str(), details));
}

FlMethodResponse* MakeSuccess(FlValue* result = nullptr) {
  return FL_METHOD_RESPONSE(fl_method_success_response_new(result));
}

FlValue* LookupMap(FlValue* args, const char* key) {
  if (args == nullptr || fl_value_get_type(args) != FL_VALUE_TYPE_MAP) {
    return nullptr;
  }
  return fl_value_lookup_string(args, key);
}

std::optional<int64_t> GetIntArg(FlValue* args, const char* key) {
  FlValue* val = LookupMap(args, key);
  if (val == nullptr || fl_value_get_type(val) != FL_VALUE_TYPE_INT) {
    return std::nullopt;
  }
  return fl_value_get_int(val);
}

std::optional<double> GetDoubleArg(FlValue* args, const char* key) {
  FlValue* val = LookupMap(args, key);
  if (val == nullptr) {
    return std::nullopt;
  }
  if (fl_value_get_type(val) == FL_VALUE_TYPE_FLOAT) {
    return fl_value_get_float(val);
  }
  if (fl_value_get_type(val) == FL_VALUE_TYPE_INT) {
    return static_cast<double>(fl_value_get_int(val));
  }
  return std::nullopt;
}

std::optional<bool> GetBoolArg(FlValue* args, const char* key) {
  FlValue* val = LookupMap(args, key);
  if (val == nullptr || fl_value_get_type(val) != FL_VALUE_TYPE_BOOL) {
    return std::nullopt;
  }
  return fl_value_get_bool(val) != FALSE;
}

std::optional<std::string> GetStringArg(FlValue* args, const char* key) {
  FlValue* val = LookupMap(args, key);
  if (val == nullptr || fl_value_get_type(val) != FL_VALUE_TYPE_STRING) {
    return std::nullopt;
  }
  const gchar* s = fl_value_get_string(val);
  return s != nullptr ? std::optional<std::string>(s) : std::nullopt;
}

GstVideoPlayer* LookupPlayer(PluginState* state,
                             FlValue* args,
                             FlMethodResponse** out_error) {
  const auto player_id = GetIntArg(args, "playerId");
  if (!player_id.has_value()) {
    *out_error = MakeError(err_code::kInvalidArgument,
                           "Missing required integer argument 'playerId'.");
    return nullptr;
  }
  auto it = state->players.find(*player_id);
  if (it == state->players.end() || it->second == nullptr) {
    *out_error = MakeError(
        err_code::kInvalidPlayerId,
        "Unknown or disposed playerId: " + std::to_string(*player_id));
    return nullptr;
  }
  return it->second.get();
}

bool EnsureGStreamerInitialized(PluginState* state, std::string* out_error) {
  if (state->gstreamer_initialized || gst_is_initialized()) {
    state->gstreamer_initialized = true;
    return true;
  }
  g_autoptr(GError) gst_err = nullptr;
  if (!gst_init_check(nullptr, nullptr, &gst_err)) {
    if (out_error != nullptr) {
      *out_error = (gst_err != nullptr && gst_err->message != nullptr)
                       ? std::string("GStreamer initialization failed: ") +
                             gst_err->message
                       : "GStreamer initialization failed.";
    }
    return false;
  }
  state->gstreamer_initialized = true;
  return true;
}

FlValue* AudioTracksToFlValue(const std::vector<AudioTrackInfo>& tracks) {
  FlValue* list = fl_value_new_list();
  for (const auto& t : tracks) {
    FlValue* map = fl_value_new_map();
    fl_value_set_string_take(map, "id", fl_value_new_string(t.id.c_str()));
    fl_value_set_string_take(map, "isSelected",
                             fl_value_new_bool(t.is_selected));
    if (t.label.has_value()) {
      fl_value_set_string_take(map, "label",
                               fl_value_new_string(t.label->c_str()));
    }
    if (t.language.has_value()) {
      fl_value_set_string_take(map, "language",
                               fl_value_new_string(t.language->c_str()));
    }
    if (t.bitrate.has_value()) {
      fl_value_set_string_take(map, "bitrate", fl_value_new_int(*t.bitrate));
    }
    if (t.sample_rate.has_value()) {
      fl_value_set_string_take(map, "sampleRate",
                               fl_value_new_int(*t.sample_rate));
    }
    if (t.channel_count.has_value()) {
      fl_value_set_string_take(map, "channelCount",
                               fl_value_new_int(*t.channel_count));
    }
    if (t.codec.has_value()) {
      fl_value_set_string_take(map, "codec",
                               fl_value_new_string(t.codec->c_str()));
    }
    fl_value_append_take(list, map);
  }
  return list;
}

FlValue* VideoTracksToFlValue(const std::vector<VideoTrackInfo>& tracks) {
  FlValue* list = fl_value_new_list();
  for (const auto& t : tracks) {
    FlValue* map = fl_value_new_map();
    fl_value_set_string_take(map, "id", fl_value_new_string(t.id.c_str()));
    fl_value_set_string_take(map, "isSelected",
                             fl_value_new_bool(t.is_selected));
    if (t.label.has_value()) {
      fl_value_set_string_take(map, "label",
                               fl_value_new_string(t.label->c_str()));
    }
    if (t.bitrate.has_value()) {
      fl_value_set_string_take(map, "bitrate", fl_value_new_int(*t.bitrate));
    }
    if (t.width.has_value()) {
      fl_value_set_string_take(map, "width", fl_value_new_int(*t.width));
    }
    if (t.height.has_value()) {
      fl_value_set_string_take(map, "height", fl_value_new_int(*t.height));
    }
    if (t.frame_rate.has_value()) {
      fl_value_set_string_take(map, "frameRate",
                               fl_value_new_float(*t.frame_rate));
    }
    if (t.codec.has_value()) {
      fl_value_set_string_take(map, "codec",
                               fl_value_new_string(t.codec->c_str()));
    }
    fl_value_append_take(list, map);
  }
  return list;
}

FlValue* DiagnosticsToFlValue(const DiagnosticsSnapshot& diag) {
  FlValue* map = fl_value_new_map();
  fl_value_set_string_take(map, "playerId", fl_value_new_int(diag.player_id));
  fl_value_set_string_take(map, "textureId", fl_value_new_int(diag.texture_id));
  fl_value_set_string_take(map, "rendererType",
                           fl_value_new_string(diag.renderer_type.c_str()));
  if (diag.fallback_reason.has_value()) {
    fl_value_set_string_take(map, "fallbackReason",
                             fl_value_new_string(diag.fallback_reason->c_str()));
  } else {
    fl_value_set_string_take(map, "fallbackReason", fl_value_new_null());
  }
  fl_value_set_string_take(map, "gstreamerVersion",
                           fl_value_new_string(diag.gstreamer_version.c_str()));
  if (diag.video_codec.has_value()) {
    fl_value_set_string_take(map, "videoCodec",
                             fl_value_new_string(diag.video_codec->c_str()));
  } else {
    fl_value_set_string_take(map, "videoCodec", fl_value_new_null());
  }
  if (diag.audio_codec.has_value()) {
    fl_value_set_string_take(map, "audioCodec",
                             fl_value_new_string(diag.audio_codec->c_str()));
  } else {
    fl_value_set_string_take(map, "audioCodec", fl_value_new_null());
  }
  fl_value_set_string_take(map, "isLive", fl_value_new_bool(diag.is_live));
  fl_value_set_string_take(map, "hardwareAccelerated",
                           fl_value_new_bool(diag.hardware_accelerated));
  return map;
}

FlMethodResponse* HandleCreate(PluginState* state, FlValue* args) {
  std::string init_err;
  if (!EnsureGStreamerInitialized(state, &init_err)) {
    return MakeError(err_code::kGstreamerInitFailed, init_err);
  }

  const auto source_type = GetStringArg(args, "sourceType");
  if (!source_type.has_value()) {
    return MakeError(err_code::kInvalidArgument,
                     "Missing required string argument 'sourceType'.");
  }

  PlayerCreateOptions options;
  options.format_hint = GetStringArg(args, "formatHint");
  FlValue* raw_back_buffer = LookupMap(args, "backBufferDurationMs");
  if (raw_back_buffer != nullptr &&
      fl_value_get_type(raw_back_buffer) != FL_VALUE_TYPE_NULL) {
    if (fl_value_get_type(raw_back_buffer) != FL_VALUE_TYPE_INT) {
      return MakeError(err_code::kInvalidArgument,
                       "'backBufferDurationMs' must be an integer or null.");
    }
    const auto valid_back_buf = video_player_linux::ValidatePositionMs(
        fl_value_get_int(raw_back_buffer));
    if (!valid_back_buf.ok) {
      return MakeError(valid_back_buf.error_code, valid_back_buf.error_message);
    }
    options.back_buffer_duration_ms = valid_back_buf.value;
  }
  options.allow_background_playback = state->allow_background_playback;

  // Parse and sanitize HTTP headers if present.
  FlValue* raw_headers = LookupMap(args, "httpHeaders");
  if (raw_headers != nullptr &&
      fl_value_get_type(raw_headers) == FL_VALUE_TYPE_MAP) {
    std::vector<std::pair<std::string, std::string>> header_pairs;
    const size_t n = fl_value_get_length(raw_headers);
    header_pairs.reserve(n);
    for (size_t i = 0; i < n; ++i) {
      FlValue* k = fl_value_get_map_key(raw_headers, i);
      FlValue* v = fl_value_get_map_value(raw_headers, i);
      if (fl_value_get_type(k) != FL_VALUE_TYPE_STRING ||
          fl_value_get_type(v) != FL_VALUE_TYPE_STRING) {
        return MakeError(err_code::kInvalidArgument,
                         "All 'httpHeaders' keys and values must be strings.");
      }
      header_pairs.emplace_back(fl_value_get_string(k), fl_value_get_string(v));
    }
    const auto sanitized = video_player_linux::SanitizeHttpHeaders(header_pairs);
    if (!sanitized.ok) {
      return MakeError(sanitized.error_code, sanitized.error_message);
    }
    options.http_headers = sanitized.value;
  }

  // Validate and resolve media URI based on sourceType.
  if (*source_type == "contentUri") {
    return MakeError(err_code::kUnsupportedSource,
                     "DataSourceType.contentUri is not supported on Linux.");
  } else if (*source_type == "network") {
    const auto uri = GetStringArg(args, "uri");
    if (!uri.has_value()) {
      return MakeError(err_code::kInvalidArgument,
                       "Network data source requires a 'uri' string.");
    }
    const auto validated = video_player_linux::ValidateMediaUri(*uri);
    if (!validated.ok) {
      return MakeError(validated.error_code, validated.error_message);
    }
    options.uri = validated.value;
  } else if (*source_type == "file") {
    const auto uri = GetStringArg(args, "uri");
    if (!uri.has_value()) {
      return MakeError(err_code::kInvalidArgument,
                       "File data source requires a 'uri' path or file:// URI.");
    }
    const auto resolved = video_player_linux::ResolveFileSourceToUri(*uri);
    if (!resolved.ok) {
      return MakeError(resolved.error_code, resolved.error_message);
    }
    options.uri = resolved.value;
  } else if (*source_type == "asset") {
    const auto asset = GetStringArg(args, "asset");
    if (!asset.has_value()) {
      return MakeError(err_code::kInvalidArgument,
                       "Asset data source requires an 'asset' path.");
    }
    const std::string pkg = GetStringArg(args, "packageName").value_or("");
    const std::string assets_dir = ResolveFlutterAssetsDirectory();
    const auto resolved = video_player_linux::ResolveAssetPathToUri(
        assets_dir, *asset, pkg);
    if (!resolved.ok) {
      return MakeError(resolved.error_code, resolved.error_message);
    }
    options.uri = resolved.value;
  } else {
    return MakeError(err_code::kUnsupportedSource,
                     "Unsupported sourceType: '" + *source_type + "'.");
  }

  const int64_t player_id = state->next_player_id++;
  FlBinaryMessenger* messenger =
      fl_plugin_registrar_get_messenger(state->registrar);
  FlTextureRegistrar* tex_registrar =
      fl_plugin_registrar_get_texture_registrar(state->registrar);
  FlView* view = fl_plugin_registrar_get_view(state->registrar);

  auto player = std::make_unique<GstVideoPlayer>(player_id, messenger,
                                                 tex_registrar, view);
  std::string create_err_code;
  std::string create_err_msg;
  if (!player->Create(options, &create_err_code, &create_err_msg)) {
    return MakeError(create_err_code.empty() ? err_code::kPlaybackError
                                             : create_err_code,
                     create_err_msg);
  }

  const int64_t texture_id = player->texture_id();
  state->players.emplace(player_id, std::move(player));

  g_autoptr(FlValue) response = fl_value_new_map();
  fl_value_set_string_take(response, "playerId", fl_value_new_int(player_id));
  fl_value_set_string_take(response, "textureId", fl_value_new_int(texture_id));
  return MakeSuccess(response);
}

}  // namespace

#define VIDEO_PLAYER_LINUX_PLUGIN(obj)                                     \
  (G_TYPE_CHECK_INSTANCE_CAST((obj), video_player_linux_plugin_get_type(), \
                              VideoPlayerLinuxPlugin))

struct _VideoPlayerLinuxPlugin {
  GObject parent_instance;
  PluginState* state;
};

G_DEFINE_TYPE(VideoPlayerLinuxPlugin,
              video_player_linux_plugin,
              g_object_get_type())

static void video_player_linux_plugin_handle_method_call(
    VideoPlayerLinuxPlugin* self,
    FlMethodCall* method_call) {
  g_autoptr(FlMethodResponse) response = nullptr;
  const gchar* method = fl_method_call_get_name(method_call);
  FlValue* args = fl_method_call_get_args(method_call);
  PluginState* state = self->state;

  if (std::strcmp(method, "init") == 0) {
    state->DisposeAllPlayers();
    std::string init_err;
    if (!EnsureGStreamerInitialized(state, &init_err)) {
      response = MakeError(err_code::kGstreamerInitFailed, init_err);
    } else {
      response = MakeSuccess();
    }
  } else if (std::strcmp(method, "create") == 0) {
    response = HandleCreate(state, args);
  } else if (std::strcmp(method, "dispose") == 0) {
    const auto player_id = GetIntArg(args, "playerId");
    if (!player_id.has_value()) {
      response = MakeError(err_code::kInvalidArgument,
                           "Missing required integer argument 'playerId'.");
    } else {
      auto it = state->players.find(*player_id);
      if (it == state->players.end()) {
        response = MakeError(
            err_code::kInvalidPlayerId,
            "Unknown or disposed playerId: " + std::to_string(*player_id));
      } else {
        it->second->Dispose();
        state->players.erase(it);
        response = MakeSuccess();
      }
    }
  } else if (std::strcmp(method, "setLooping") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      const auto looping = GetBoolArg(args, "looping");
      if (!looping.has_value()) {
        response = MakeError(err_code::kInvalidArgument,
                             "Missing required boolean argument 'looping'.");
      } else {
        player->SetLooping(*looping);
        response = MakeSuccess();
      }
    }
  } else if (std::strcmp(method, "play") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      std::string err_msg;
      if (!player->Play(&err_msg)) {
        response = MakeError(err_code::kPlaybackError, err_msg);
      } else {
        response = MakeSuccess();
      }
    }
  } else if (std::strcmp(method, "pause") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      std::string err_msg;
      if (!player->Pause(&err_msg)) {
        response = MakeError(err_code::kPlaybackError, err_msg);
      } else {
        response = MakeSuccess();
      }
    }
  } else if (std::strcmp(method, "setVolume") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      const auto volume = GetDoubleArg(args, "volume");
      if (!volume.has_value()) {
        response = MakeError(err_code::kInvalidArgument,
                             "Missing required numeric argument 'volume'.");
      } else {
        const auto valid = video_player_linux::ValidateVolume(*volume);
        if (!valid.ok) {
          response = MakeError(valid.error_code, valid.error_message);
        } else {
          player->SetVolume(valid.value);
          response = MakeSuccess();
        }
      }
    }
  } else if (std::strcmp(method, "setPlaybackSpeed") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      const auto speed = GetDoubleArg(args, "speed");
      if (!speed.has_value()) {
        response = MakeError(err_code::kInvalidArgument,
                             "Missing required numeric argument 'speed'.");
      } else {
        const auto valid = video_player_linux::ValidatePlaybackSpeed(*speed);
        if (!valid.ok) {
          response = MakeError(valid.error_code, valid.error_message);
        } else {
          std::string err_msg;
          if (!player->SetPlaybackSpeed(valid.value, &err_msg)) {
            response = MakeError(err_code::kPlaybackError, err_msg);
          } else {
            response = MakeSuccess();
          }
        }
      }
    }
  } else if (std::strcmp(method, "seekTo") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      const auto pos = GetIntArg(args, "positionMs");
      if (!pos.has_value()) {
        response = MakeError(err_code::kInvalidArgument,
                             "Missing required integer argument 'positionMs'.");
      } else {
        const auto valid = video_player_linux::ValidatePositionMs(*pos);
        if (!valid.ok) {
          response = MakeError(valid.error_code, valid.error_message);
        } else {
          std::string err_msg;
          if (!player->SeekTo(valid.value, &err_msg)) {
            response = MakeError(err_code::kPlaybackError, err_msg);
          } else {
            response = MakeSuccess();
          }
        }
      }
    }
  } else if (std::strcmp(method, "getPosition") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      g_autoptr(FlValue) pos = fl_value_new_int(player->GetPositionMs());
      response = MakeSuccess(pos);
    }
  } else if (std::strcmp(method, "setMixWithOthers") == 0) {
    // Desktop Linux audio servers (PipeWire/PulseAudio) mix streams by default.
    response = MakeSuccess();
  } else if (std::strcmp(method, "setAllowBackgroundPlayback") == 0) {
    const auto allow = GetBoolArg(args, "allowBackgroundPlayback");
    if (!allow.has_value()) {
      response = MakeError(
          err_code::kInvalidArgument,
          "Missing required boolean argument 'allowBackgroundPlayback'.");
    } else {
      state->allow_background_playback = *allow;
      response = MakeSuccess();
    }
  } else if (std::strcmp(method, "setPreventsDisplaySleep") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      const auto prevent = GetBoolArg(args, "preventsDisplaySleep");
      if (!prevent.has_value()) {
        response = MakeError(
            err_code::kInvalidArgument,
            "Missing required boolean argument 'preventsDisplaySleep'.");
      } else {
        player->SetPreventsDisplaySleep(*prevent);
        response = MakeSuccess();
      }
    }
  } else if (std::strcmp(method, "getAudioTracks") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      g_autoptr(FlValue) list = AudioTracksToFlValue(player->GetAudioTracks());
      response = MakeSuccess(list);
    }
  } else if (std::strcmp(method, "selectAudioTrack") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      const auto track_id = GetStringArg(args, "trackId");
      if (!track_id.has_value()) {
        response = MakeError(err_code::kInvalidArgument,
                             "Missing required string argument 'trackId'.");
      } else {
        const auto parsed = video_player_linux::ValidateTrackId(*track_id);
        if (!parsed.ok) {
          response = MakeError(parsed.error_code, parsed.error_message);
        } else {
          std::string err_msg;
          if (!player->SelectAudioTrack(parsed.value, &err_msg)) {
            response = MakeError(err_code::kInvalidArgument, err_msg);
          } else {
            response = MakeSuccess();
          }
        }
      }
    }
  } else if (std::strcmp(method, "getVideoTracks") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      g_autoptr(FlValue) list = VideoTracksToFlValue(player->GetVideoTracks());
      response = MakeSuccess(list);
    }
  } else if (std::strcmp(method, "selectVideoTrack") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      FlValue* raw_track = LookupMap(args, "trackId");
      std::optional<int> parsed_index;
      if (raw_track != nullptr &&
          fl_value_get_type(raw_track) != FL_VALUE_TYPE_NULL) {
        if (fl_value_get_type(raw_track) != FL_VALUE_TYPE_STRING) {
          response = MakeError(err_code::kInvalidArgument,
                               "'trackId' must be a string or null.");
        } else {
          const auto parsed = video_player_linux::ValidateTrackId(
              fl_value_get_string(raw_track));
          if (!parsed.ok) {
            response = MakeError(parsed.error_code, parsed.error_message);
          } else {
            parsed_index = parsed.value;
          }
        }
      }
      if (response == nullptr) {
        std::string err_msg;
        if (!player->SelectVideoTrack(parsed_index, &err_msg)) {
          response = MakeError(err_code::kInvalidArgument, err_msg);
        } else {
          response = MakeSuccess();
        }
      }
    }
  } else if (std::strcmp(method, "getDiagnostics") == 0) {
    FlMethodResponse* lookup_err = nullptr;
    GstVideoPlayer* player = LookupPlayer(state, args, &lookup_err);
    if (player == nullptr) {
      response = lookup_err;
    } else {
      g_autoptr(FlValue) diag = DiagnosticsToFlValue(player->GetDiagnostics());
      response = MakeSuccess(diag);
    }
  } else {
    response = FL_METHOD_RESPONSE(fl_method_not_implemented_response_new());
  }

  g_autoptr(GError) respond_error = nullptr;
  if (!fl_method_call_respond(method_call, response, &respond_error)) {
    g_warning("video_player_linux: failed to respond to '%s': %s", method,
              respond_error != nullptr ? respond_error->message : "unknown");
  }
}

static void method_call_cb(FlMethodChannel* /*channel*/,
                           FlMethodCall* method_call,
                           gpointer user_data) {
  auto* plugin = VIDEO_PLAYER_LINUX_PLUGIN(user_data);
  video_player_linux_plugin_handle_method_call(plugin, method_call);
}

static void video_player_linux_plugin_dispose(GObject* object) {
  auto* self = VIDEO_PLAYER_LINUX_PLUGIN(object);
  if (self->state != nullptr) {
    self->state->DisposeAllPlayers();
    if (self->state->channel != nullptr) {
      fl_method_channel_set_method_call_handler(self->state->channel, nullptr,
                                                nullptr, nullptr);
      g_clear_object(&self->state->channel);
    }
    g_clear_object(&self->state->registrar);
    delete self->state;
    self->state = nullptr;
  }
  G_OBJECT_CLASS(video_player_linux_plugin_parent_class)->dispose(object);
}

static void video_player_linux_plugin_class_init(
    VideoPlayerLinuxPluginClass* klass) {
  G_OBJECT_CLASS(klass)->dispose = video_player_linux_plugin_dispose;
}

static void video_player_linux_plugin_init(VideoPlayerLinuxPlugin* self) {
  self->state = new PluginState();
}

void video_player_linux_plugin_register_with_registrar(
    FlPluginRegistrar* registrar) {
  VideoPlayerLinuxPlugin* plugin = VIDEO_PLAYER_LINUX_PLUGIN(
      g_object_new(video_player_linux_plugin_get_type(), nullptr));

  plugin->state->registrar = FL_PLUGIN_REGISTRAR(g_object_ref(registrar));

  g_autoptr(FlStandardMethodCodec) codec = fl_standard_method_codec_new();
  plugin->state->channel = fl_method_channel_new(
      fl_plugin_registrar_get_messenger(registrar), kControlChannelName,
      FL_METHOD_CODEC(codec));
  fl_method_channel_set_method_call_handler(
      plugin->state->channel, method_call_cb, g_object_ref(plugin),
      g_object_unref);

  g_object_unref(plugin);
}
