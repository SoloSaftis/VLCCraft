/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <vlc_modules.h>
#include <vlc_codec.h>
#include <vlc_configuration.h>

// StreamIdAdd does not open the actual hardware encoder. Probe the
// requested output size before committing the receiver to a video stream.
static bool CanEncodeUhdVaapi(sout_stream_t *stream, unsigned bitrate, vlc_fourcc_t chroma)
{
#ifdef __linux__
    if (!module_exists("avcodec"))
        return false;
    encoder_t *enc = sout_EncoderCreate(stream, sizeof(encoder_t));
    if (!enc)
        return false;
    es_format_Init(&enc->fmt_in, VIDEO_ES, chroma);
    video_format_Setup(&enc->fmt_in.video, chroma, 3840, 2160,
                       3840, 2160, 1, 1);
    enc->fmt_in.video.i_frame_rate = 25;
    enc->fmt_in.video.i_frame_rate_base = 1;
    es_format_Init(&enc->fmt_out, VIDEO_ES, VLC_CODEC_HEVC);
    enc->fmt_out.video = enc->fmt_in.video;
    enc->fmt_out.i_bitrate = bitrate;
    char *name = NULL;
    config_chain_t *cfg = NULL;
    free(config_ChainCreate(&name, &cfg, "avcodec{codec=hevc_vaapi,keyint=50,bframes=0}"));
    enc->p_cfg = cfg;
    bool available = false;
    if (name && cfg)
    {
        enc->p_module = module_need(enc, "video encoder", name, true);
        available = enc->p_module && enc->fmt_in.i_codec == chroma;
    }
    vlc_encoder_Destroy(enc);
    config_ChainDestroy(cfg);
    free(name);
    return available;
#else
    (void) stream;
    (void) bitrate;
    (void) chroma;
    return false;
#endif
}
