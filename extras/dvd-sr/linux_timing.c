// SPDX-License-Identifier: LGPL-2.1-or-later
// Linux benchmark only. Measure wall time spent inside selected API calls
// (including waits), without forcing GPU completion or changing the player.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <libavcodec/avcodec.h>
#include <libplacebo/renderer.h>
#include <libplacebo/utils/upload.h>
#include <libplacebo/swapchain.h>
#include <va/va.h>

static long long now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

#define BEGIN(fn) \
    const int saved_errno = errno; \
    static _Thread_local __typeof__(&fn) next; \
    if (!next) { \
        next = dlsym(RTLD_NEXT, #fn); \
        if (!next) { fprintf(stderr, "%s\n", dlerror()); abort(); } \
    } \
    const long long start = now_us(); \
    errno = saved_errno
#define END(stage) \
    do { \
        const int call_errno = errno; \
        fprintf(stderr, "vlctime " #stage " %lld %lld\n", start, now_us() - start); \
        errno = call_errno; \
    } while (0)
#define TRACE(stage, type, fn, args, call) \
    type fn args { BEGIN(fn); type result = next call; END(stage); return result; }

int avcodec_send_packet(AVCodecContext *ctx, const AVPacket *pkt)
{
    BEGIN(avcodec_send_packet);
    int ret = next(ctx, pkt);
    if (ctx->codec_type == AVMEDIA_TYPE_VIDEO)
        END(send);
    return ret;
}

int avcodec_receive_frame(AVCodecContext *ctx, AVFrame *frame)
{
    BEGIN(avcodec_receive_frame);
    int ret = next(ctx, frame);
    if (ctx->codec_type == AVMEDIA_TYPE_VIDEO)
        END(receive);
    return ret;
}

TRACE(sync, VAStatus, vaSyncSurface, (VADisplay dpy, VASurfaceID id), (dpy, id))
TRACE(upload, bool, pl_upload_plane,
      (pl_gpu gpu, struct pl_plane *plane, pl_tex *tex, const struct pl_plane_data *data),
      (gpu, plane, tex, data))
TRACE(render, bool, pl_render_image,
      (pl_renderer rr, const struct pl_frame *img, const struct pl_frame *target,
       const struct pl_render_params *params), (rr, img, target, params))
TRACE(startframe, bool, pl_swapchain_start_frame,
      (pl_swapchain sw, struct pl_swapchain_frame *out), (sw, out))
TRACE(submit, bool, pl_swapchain_submit_frame, (pl_swapchain sw), (sw))

void pl_swapchain_swap_buffers(pl_swapchain sw)
{
    BEGIN(pl_swapchain_swap_buffers);
    next(sw);
    END(swap);
}
