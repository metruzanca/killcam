#include <gst/gst.h>
#include <gst/app/gstappsink.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KILLCAM_MAX_AUDIO_STREAMS 16

typedef struct _KillcamMixerBin {
    GstBin parent;
    GstElement *mixer;
    GstElement *converters[KILLCAM_MAX_AUDIO_STREAMS];
    GstPad *mixer_pads[KILLCAM_MAX_AUDIO_STREAMS];
} KillcamMixerBin;

typedef struct _KillcamMixerBinClass {
    GstBinClass parent_class;
} KillcamMixerBinClass;

static void killcam_mixer_bin_init(KillcamMixerBin *self);
static void killcam_mixer_bin_class_init(KillcamMixerBinClass *klass);
G_DEFINE_TYPE(KillcamMixerBin, killcam_mixer_bin, GST_TYPE_BIN)

static GstStaticPadTemplate killcam_mixer_sink_template =
    GST_STATIC_PAD_TEMPLATE("sink_%u", GST_PAD_SINK, GST_PAD_REQUEST,
                            GST_STATIC_CAPS("audio/x-raw"));

static int killcam_mixer_pad_index(const gchar *name) {
    if (!name || strncmp(name, "sink_", 5u) != 0) return -1;
    const char *p = name + 5;
    if (!*p) return -1;
    char *end = NULL;
    long v = strtol(p, &end, 10);
    if (!end || *end != '\0' || v < 0 || v >= KILLCAM_MAX_AUDIO_STREAMS) return -1;
    return (int)v;
}

static GstPad *killcam_mixer_bin_request_new_pad(GstElement *element, GstPadTemplate *templ, const gchar *name, const GstCaps *caps) {
    (void)templ;
    (void)caps;
    KillcamMixerBin *self = (KillcamMixerBin *)element;
    if (!self->mixer) return NULL;
    int idx = killcam_mixer_pad_index(name);
    if (idx < 0) {
        for (int i = 0; i < KILLCAM_MAX_AUDIO_STREAMS; i++) {
            if (!self->converters[i]) { idx = i; break; }
        }
    }
    if (idx < 0 || self->converters[idx]) return NULL;
    GstElement *conv = gst_element_factory_make("audioconvert", NULL);
    if (!conv) return NULL;
    if (!gst_bin_add(GST_BIN(self), conv)) return NULL;
    GstPad *sink = gst_element_get_static_pad(conv, "sink");
    GstPad *src = gst_element_get_static_pad(conv, "src");
    GstPad *mpad = gst_element_request_pad_simple(self->mixer, "sink_%u");
    if (!sink || !src || !mpad) {
        if (sink) gst_object_unref(sink);
        if (src) gst_object_unref(src);
        if (mpad) gst_object_unref(mpad);
        gst_bin_remove(GST_BIN(self), conv);
        return NULL;
    }
    gchar *gname = g_strdup_printf("sink_%d", idx);
    GstPad *ghost = gst_ghost_pad_new(gname, sink);
    g_free(gname);
    gst_object_unref(sink);
    if (!ghost) {
        gst_element_release_request_pad(self->mixer, mpad);
        gst_object_unref(mpad);
        gst_object_unref(src);
        gst_bin_remove(GST_BIN(self), conv);
        return NULL;
    }
    if (!gst_element_add_pad(element, ghost)) {
        gst_object_unref(ghost);
        gst_element_release_request_pad(self->mixer, mpad);
        gst_object_unref(mpad);
        gst_object_unref(src);
        gst_bin_remove(GST_BIN(self), conv);
        return NULL;
    }
    if (gst_pad_link(src, mpad) != GST_PAD_LINK_OK) {
        gst_element_remove_pad(element, ghost);
        gst_element_release_request_pad(self->mixer, mpad);
        gst_object_unref(mpad);
        gst_object_unref(src);
        gst_bin_remove(GST_BIN(self), conv);
        return NULL;
    }
    gst_object_unref(src);
    self->converters[idx] = conv;
    self->mixer_pads[idx] = mpad;
    gst_element_sync_state_with_parent(conv);
    return ghost;
}

static void killcam_mixer_bin_release_pad(GstElement *element, GstPad *pad) {
    KillcamMixerBin *self = (KillcamMixerBin *)element;
    int idx = killcam_mixer_pad_index(GST_PAD_NAME(pad));
    if (idx >= 0 && idx < KILLCAM_MAX_AUDIO_STREAMS) {
        if (self->mixer_pads[idx]) {
            gst_element_release_request_pad(self->mixer, self->mixer_pads[idx]);
            gst_object_unref(self->mixer_pads[idx]);
            self->mixer_pads[idx] = NULL;
        }
        if (self->converters[idx]) {
            GstElement *conv = self->converters[idx];
            self->converters[idx] = NULL;
            gst_element_set_state(conv, GST_STATE_NULL);
            gst_bin_remove(GST_BIN(self), conv);
        }
    }
    gst_element_remove_pad(element, pad);
}

static void killcam_mixer_bin_init(KillcamMixerBin *self) {
    memset(self->converters, 0, sizeof(self->converters));
    memset(self->mixer_pads, 0, sizeof(self->mixer_pads));
    self->mixer = gst_element_factory_make("audiomixer", NULL);
    if (!self->mixer) return;
    gst_bin_add(GST_BIN(self), self->mixer);
    GstPad *src = gst_element_get_static_pad(self->mixer, "src");
    if (src) {
        GstPad *ghost = gst_ghost_pad_new("src", src);
        if (ghost) gst_element_add_pad(GST_ELEMENT(self), ghost);
        gst_object_unref(src);
    }
}

static void killcam_mixer_bin_class_init(KillcamMixerBinClass *klass) {
    GstElementClass *ec = GST_ELEMENT_CLASS(klass);
    gst_element_class_set_static_metadata(ec, "Killcam audio mixer", "Generic/Audio",
                                          "Mixes clip audio sources with per-track mute", "Killcam");
    gst_element_class_add_static_pad_template(ec, &killcam_mixer_sink_template);
    ec->request_new_pad = killcam_mixer_bin_request_new_pad;
    ec->release_pad = killcam_mixer_bin_release_pad;
}

static GstElement *g_pipeline = NULL;
static GstElement *g_sink = NULL;
static KillcamMixerBin *g_mixer_bin = NULL;
static uint8_t *g_pending = NULL;
static size_t g_pending_len = 0;
static uint32_t g_frame_w = 0, g_frame_h = 0;
static int g_playing = 0;
static int g_eos = 0;
static int g_preroll_consumed = 0;
static int g_loop_enabled = 0;
static uint64_t g_loop_start_ms = 0;
static uint64_t g_loop_end_ms = 0;
static int g_mix_idx = -1;
static int g_mic_idx = -1;
static int g_game_idx = -1;
static int g_discord_idx = -1;
static int g_mute_mic = 0;
static int g_mute_game = 0;
static int g_mute_discord = 0;

void killcam_video_close(void);

static void apply_audio_mix(void) {
    if (!g_pipeline || !g_mixer_bin) return;
    int n_audio = 0;
    g_object_get(g_pipeline, "n-audio", &n_audio, NULL);
    if (n_audio <= 0) return;
    if (n_audio > KILLCAM_MAX_AUDIO_STREAMS) n_audio = KILLCAM_MAX_AUDIO_STREAMS;
    int has_sources = g_mix_idx >= 0 && n_audio > 1
        && (g_mic_idx >= 0 || g_game_idx >= 0 || g_discord_idx >= 0);
    int active_sources = 0;
    if (has_sources) {
        for (int i = 0; i < n_audio; i++) {
            if (i == g_mix_idx) continue;
            if (i == g_mic_idx && g_mute_mic) continue;
            if (i == g_game_idx && g_mute_game) continue;
            if (i == g_discord_idx && g_mute_discord) continue;
            active_sources++;
        }
    }
    double scale = (has_sources && active_sources > 0) ? 1.0 / (double)active_sources : 1.0;
    int mix_stream = g_mix_idx >= 0 ? g_mix_idx : 0;
    for (int i = 0; i < n_audio; i++) {
        GstPad *pad = g_mixer_bin->mixer_pads[i];
        if (!pad) continue;
        gboolean mute = FALSE;
        double volume = 1.0;
        if (has_sources) {
            if (i == g_mix_idx) {
                mute = TRUE;
            } else {
                volume = scale;
                if (i == g_mic_idx && g_mute_mic) mute = TRUE;
                if (i == g_game_idx && g_mute_game) mute = TRUE;
                if (i == g_discord_idx && g_mute_discord) mute = TRUE;
            }
        } else {
            if (i != mix_stream) mute = TRUE;
        }
        if (g_object_class_find_property(G_OBJECT_GET_CLASS(pad), "mute")) {
            g_object_set(pad, "mute", mute, NULL);
        }
        if (g_object_class_find_property(G_OBJECT_GET_CLASS(pad), "volume")) {
            g_object_set(pad, "volume", volume, NULL);
        }
    }
}

static void clear_pending(void) {
    free(g_pending);
    g_pending = NULL;
    g_pending_len = 0;
}

static int store_sample(GstSample *sample) {
    if (!sample) return 0;
    GstCaps *caps = gst_sample_get_caps(sample);
    if (!caps) return 0;
    GstStructure *st = gst_caps_get_structure(caps, 0);
    int w = 0, h = 0;
    if (!st || !gst_structure_get_int(st, "width", &w) || !gst_structure_get_int(st, "height", &h)) return 0;
    if (w <= 0 || h <= 0) return 0;
    size_t need = (size_t)w * (size_t)h * 4u;
    GstBuffer *buf = gst_sample_get_buffer(sample);
    if (!buf) return 0;
    GstMapInfo map;
    if (!gst_buffer_map(buf, &map, GST_MAP_READ)) return 0;
    if (map.size < need) {
        gst_buffer_unmap(buf, &map);
        return 0;
    }
    uint8_t *copy = malloc(need);
    if (!copy) {
        gst_buffer_unmap(buf, &map);
        return 0;
    }
    memcpy(copy, map.data, need);
    gst_buffer_unmap(buf, &map);
    free(g_pending);
    g_pending = copy;
    g_pending_len = need;
    g_frame_w = (uint32_t)w;
    g_frame_h = (uint32_t)h;
    return 1;
}

int32_t killcam_video_open(const uint8_t *path, size_t len) {
    killcam_video_close();
    if (!path || len == 0) return 0;
    char *cpath = malloc(len + 1);
    if (!cpath) return 0;
    memcpy(cpath, path, len);
    cpath[len] = '\0';
    gst_init(NULL, NULL);
    GError *err = NULL;
    char *uri = gst_filename_to_uri(cpath, &err);
    free(cpath);
    if (!uri) {
        if (err) g_error_free(err);
        return 0;
    }
    g_pipeline = gst_element_factory_make("playbin", "killcam_playbin");
    if (!g_pipeline) {
        g_free(uri);
        return 0;
    }
    GstElement *sink = gst_element_factory_make("appsink", "killcam_sink");
    if (!sink) {
        gst_object_unref(g_pipeline);
        g_pipeline = NULL;
        g_free(uri);
        return 0;
    }
    g_type_ensure(killcam_mixer_bin_get_type());
    g_mixer_bin = (KillcamMixerBin *)gst_object_ref_sink(g_object_new(killcam_mixer_bin_get_type(), NULL));
    if (!g_mixer_bin || !g_mixer_bin->mixer) {
        if (g_mixer_bin) { gst_object_unref(g_mixer_bin); g_mixer_bin = NULL; }
    }
    gst_object_ref_sink(sink);
    GstCaps *caps = gst_caps_from_string("video/x-raw,format=RGBA");
    g_object_set(sink, "caps", caps, "emit-signals", FALSE, "sync", TRUE,
                 "max-buffers", 1, "drop", TRUE, NULL);
    gst_caps_unref(caps);
    gint play_flags = 0x1 | 0x2 | 0x10;
    g_object_set(g_pipeline, "uri", uri, "video-sink", sink, "flags", play_flags, NULL);
    if (g_mixer_bin) g_object_set(g_pipeline, "audio-stream-combiner", g_mixer_bin, NULL);
    g_free(uri);
    g_sink = sink;
    g_mix_idx = -1;
    g_mic_idx = -1;
    g_game_idx = -1;
    g_discord_idx = -1;
    g_mute_mic = 0;
    g_mute_game = 0;
    g_mute_discord = 0;
    g_playing = 0;
    g_eos = 0;
    g_preroll_consumed = 0;
    g_loop_enabled = 0;
    g_loop_start_ms = 0;
    g_loop_end_ms = 0;
    clear_pending();
    gst_element_set_state(g_pipeline, GST_STATE_PAUSED);
    gst_element_get_state(g_pipeline, NULL, NULL, 2 * GST_SECOND);
    return 1;
}

void killcam_video_set_audio_state(int32_t mix_idx, int32_t mic_idx, int32_t game_idx, int32_t discord_idx,
                                   int32_t mute_mic, int32_t mute_game, int32_t mute_discord) {
    g_mix_idx = (int)mix_idx;
    g_mic_idx = (int)mic_idx;
    g_game_idx = (int)game_idx;
    g_discord_idx = (int)discord_idx;
    g_mute_mic = mute_mic ? 1 : 0;
    g_mute_game = mute_game ? 1 : 0;
    g_mute_discord = mute_discord ? 1 : 0;
    apply_audio_mix();
}

void killcam_video_set_loop(int32_t enabled, uint64_t start_ms, uint64_t end_ms) {
    g_loop_enabled = enabled != 0 && end_ms > start_ms;
    g_loop_start_ms = start_ms;
    g_loop_end_ms = end_ms;
}

void killcam_video_close(void) {
    clear_pending();
    if (g_pipeline) {
        gst_element_set_state(g_pipeline, GST_STATE_NULL);
        gst_element_get_state(g_pipeline, NULL, NULL, GST_SECOND);
        gst_object_unref(g_pipeline);
        g_pipeline = NULL;
    }
    if (g_mixer_bin) {
        gst_object_unref(g_mixer_bin);
        g_mixer_bin = NULL;
    }
    if (g_sink) {
        gst_object_unref(g_sink);
        g_sink = NULL;
    }
    g_playing = 0;
    g_eos = 0;
    g_preroll_consumed = 0;
    g_loop_enabled = 0;
    g_loop_start_ms = 0;
    g_loop_end_ms = 0;
    g_frame_w = 0;
    g_frame_h = 0;
}

void killcam_video_play(void) {
    if (!g_pipeline) return;
    gboolean at_end = g_eos != 0;
    uint64_t restart_ms = 0;
    if (!at_end) {
        gint64 pos = 0, dur = 0;
        if (g_loop_enabled && g_loop_end_ms > 0u) {
            restart_ms = g_loop_start_ms;
            if (gst_element_query_position(g_pipeline, GST_FORMAT_TIME, &pos)
                && pos >= (gint64)g_loop_end_ms * GST_MSECOND - 20 * GST_MSECOND) {
                at_end = TRUE;
            }
        } else if (gst_element_query_position(g_pipeline, GST_FORMAT_TIME, &pos)
            && gst_element_query_duration(g_pipeline, GST_FORMAT_TIME, &dur)
            && dur > 0 && pos >= dur - 50 * GST_MSECOND) {
            at_end = TRUE;
        }
    } else if (g_loop_enabled) {
        restart_ms = g_loop_start_ms;
    }
    if (at_end) {
        (void)gst_element_seek_simple(g_pipeline, GST_FORMAT_TIME,
                                      (GstSeekFlags)(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                                      (gint64)(restart_ms * GST_MSECOND));
        clear_pending();
        g_preroll_consumed = 0;
    }
    gst_element_set_state(g_pipeline, GST_STATE_PLAYING);
    apply_audio_mix();
    g_playing = 1;
    g_eos = 0;
}

void killcam_video_pause(void) {
    if (!g_pipeline) return;
    gst_element_set_state(g_pipeline, GST_STATE_PAUSED);
    g_playing = 0;
    g_preroll_consumed = 0;
}

int32_t killcam_video_is_playing(void) {
    return g_playing;
}

void killcam_video_seek_ms(uint64_t ms) {
    if (!g_pipeline) return;
    gst_element_seek_simple(g_pipeline, GST_FORMAT_TIME,
                            (GstSeekFlags)(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                            (gint64)(ms * GST_MSECOND));
    g_eos = 0;
    g_preroll_consumed = 0;
}

int64_t killcam_video_position_ms(void) {
    if (!g_pipeline) return -1;
    gint64 pos = 0;
    if (!gst_element_query_position(g_pipeline, GST_FORMAT_TIME, &pos)) return -1;
    return (int64_t)(pos / GST_MSECOND);
}

int64_t killcam_video_duration_ms(void) {
    if (!g_pipeline) return -1;
    gint64 dur = 0;
    if (!gst_element_query_duration(g_pipeline, GST_FORMAT_TIME, &dur)) return -1;
    return (int64_t)(dur / GST_MSECOND);
}

uint64_t killcam_video_frame_size(void) {
    return (uint64_t)g_frame_w * (uint64_t)g_frame_h * 4u;
}

uint64_t killcam_video_frame_width(void) {
    return (uint64_t)g_frame_w;
}

uint64_t killcam_video_frame_height(void) {
    return (uint64_t)g_frame_h;
}

int64_t killcam_video_poll_frame(uint8_t *out, size_t cap) {
    if (!g_pipeline || !g_sink) return 0;
    if (g_pending_len == 0) {
        if (g_playing && g_loop_enabled && g_loop_end_ms > 0u) {
            gint64 pos = 0;
            if (gst_element_query_position(g_pipeline, GST_FORMAT_TIME, &pos)
                && pos >= (gint64)g_loop_end_ms * GST_MSECOND - 5 * GST_MSECOND) {
                (void)gst_element_seek_simple(g_pipeline, GST_FORMAT_TIME,
                                              (GstSeekFlags)(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                                              (gint64)(g_loop_start_ms * GST_MSECOND));
                clear_pending();
                g_preroll_consumed = 0;
                return 0;
            }
        }
        GstSample *sample = NULL;
        if (g_playing) {
            sample = gst_app_sink_try_pull_sample(GST_APP_SINK(g_sink), 0);
            if (!sample && gst_app_sink_is_eos(GST_APP_SINK(g_sink))) {
                if (g_loop_enabled) {
                    (void)gst_element_seek_simple(g_pipeline, GST_FORMAT_TIME,
                                                  (GstSeekFlags)(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE),
                                                  (gint64)(g_loop_start_ms * GST_MSECOND));
                    clear_pending();
                    g_preroll_consumed = 0;
                    return 0;
                }
                g_playing = 0;
                g_eos = 1;
            }
        } else if (!g_preroll_consumed) {
            sample = gst_app_sink_try_pull_preroll(GST_APP_SINK(g_sink), 0);
            if (sample) g_preroll_consumed = 1;
        }
        if (sample) {
            store_sample(sample);
            gst_sample_unref(sample);
        }
    }
    if (g_pending_len == 0) return 0;
    if (cap < g_pending_len) return -1;
    memcpy(out, g_pending, g_pending_len);
    int64_t n = (int64_t)g_pending_len;
    clear_pending();
    return n;
}
