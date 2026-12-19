/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <vlc_modules.h>
#include <vlc_codec.h>
#include <vlc_configuration.h>

/* The GPU HEVC encoder of each platform: VAAPI on Linux, the vendor
 * neutral Media Foundation encoder on Windows. */
#ifdef _WIN32
# define CAST_HEVC_VENC "avcodec{codec=hevc_mf,keyint=50,bframes=0}"
#else
# define CAST_HEVC_VENC "avcodec{codec=hevc_vaapi,keyint=50,bframes=0}"
#endif

#ifdef _WIN32
#include <windows.h>
#include <unknwn.h>
/* Ask Media Foundation whether a GPU HEVC encoder takes the chroma. Opening
 * and closing a spare encoder session only to find out is not safe with
 * every driver, so enumerate instead. */
static bool CanEncodeUhdMf(vlc_fourcc_t chroma)
{
    struct type { GUID major, sub; };
    static const GUID video = { 0x73646976, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };
    static const GUID category = { 0xf79eac7d, 0xe545, 0x4387, { 0xbd, 0xee, 0xd6, 0x47, 0xd7, 0xbd, 0xe4, 0x2a } };
    struct type in = { video, video }, out = { video, video };
    in.sub.Data1 = chroma == VLC_CODEC_P010 ? 0x30313050 /* P010 */ : 0x3231564e /* NV12 */;
    out.sub.Data1 = 0x43564548; /* HEVC */
    typedef HRESULT (WINAPI *enumerate)(GUID, UINT32, const struct type *, const struct type *,
                                        IUnknown ***, UINT32 *);
    /* Resolved at run time, so that no plugin with this header needs
     * the Media Foundation and COM import libraries. */
    HMODULE lib = LoadLibraryExW(L"mfplat.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE com = LoadLibraryExW(L"ole32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    typedef void (WINAPI *release)(void *);
    release done = com ? (release)(void *)GetProcAddress(com, "CoTaskMemFree") : NULL;
    enumerate find = lib && done ? (enumerate)(void *)GetProcAddress(lib, "MFTEnumEx") : NULL;
    IUnknown **list = NULL;
    UINT32 count = 0;
    /* MFT_ENUM_FLAG_HARDWARE | MFT_ENUM_FLAG_SORTANDFILTER */
    if (!find || FAILED(find(category, 0x04 | 0x40, &in, &out, &list, &count)))
        count = 0;
    for (UINT32 i = 0; i < count; i++)
#ifdef __cplusplus
        list[i]->Release();
#else
        list[i]->lpVtbl->Release(list[i]);
#endif
    if (done)
        done(list);
    if (com)
        FreeLibrary(com);
    if (lib)
        FreeLibrary(lib);
    return count > 0;
}
#endif

// StreamIdAdd does not open the actual hardware encoder. Probe the
// requested output size before committing the receiver to a video stream.
static bool CanEncodeUhdVaapi(sout_stream_t *stream, unsigned bitrate, vlc_fourcc_t chroma)
{
#ifdef _WIN32
    (void) stream;
    (void) bitrate;
    return module_exists("avcodec") && CanEncodeUhdMf(chroma);
#elif defined(__linux__)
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
    free(config_ChainCreate(&name, &cfg, CAST_HEVC_VENC));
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
