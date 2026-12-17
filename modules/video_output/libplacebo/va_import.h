/* Experimental read-only VA-API import for libplacebo. SPDX-License-Identifier: LGPL-2.1-or-later */
#ifndef VLC_PL_VA_IMPORT_H
#define VLC_PL_VA_IMPORT_H

#include "../../hw/vaapi/vlc_vaapi.h"
#include "va_layout.h"
#include <unistd.h>

struct va_import {
    vlc_fourcc_t format;
    bool fallback, reported;
    picture_t *held;
    pl_tex planes[2];
};

static vlc_fourcc_t va_import_format(pl_gpu gpu, vlc_video_context *ctx,
                                     const video_format_t *fmt)
{
    const char *opt = getenv("VLCCRAFT_VA_DMABUF");
    if (!opt || strcmp(opt, "1") || !ctx ||
        vlc_video_context_GetType(ctx) != VLC_VIDEO_CONTEXT_VAAPI ||
        !(gpu->import_caps.tex & PL_HANDLE_DMA_BUF) ||
        fmt->i_x_offset || fmt->i_y_offset)
        return 0;
    switch (fmt->i_chroma) {
        case VLC_CODEC_VAAPI_420: return VLC_CODEC_NV12;
        case VLC_CODEC_VAAPI_420_10BPP: return VLC_CODEC_P010;
        default: return 0;
    }
}

// A PRIME fd keeps memory alive, but only a picture reference prevents
// decoder reuse. Wait on these textures alone before returning the surface.
static void va_import_release(pl_gpu gpu, struct va_import *va)
{
    for (unsigned i = 0; i < 2; i++) {
        if (va->planes[i]) {
            while (pl_tex_poll(gpu, va->planes[i], UINT64_MAX))
                ;
            pl_tex_destroy(gpu, &va->planes[i]);
        }
    }
    if (va->held) {
        picture_Release(va->held);
        va->held = NULL;
    }
}

static bool va_import_planes(pl_gpu gpu, struct va_import *va,
                             const VADRMPRIMESurfaceDescriptor *d,
                             unsigned width, unsigned height)
{
    const bool ten = va->format == VLC_CODEC_P010;
    if (!va_import_layout(d, ten, width, height))
        return false;
    for (unsigned i = 0; i < 2; i++) {
        const unsigned obj = d->layers[i].object_index[0];
        const uint64_t mod = d->objects[obj].drm_format_modifier;
        pl_fmt fmt = pl_find_fourcc(gpu, d->layers[i].drm_format);
        if (!fmt || fmt->type != PL_FMT_UNORM || !(fmt->caps & PL_FMT_CAP_SAMPLEABLE) ||
            fmt->num_components != (int)i + 1 || fmt->component_depth[0] != (ten ? 16 : 8) ||
            !pl_fmt_has_modifier(fmt, mod))
            return false;

        va->planes[i] = pl_tex_create(gpu, pl_tex_params(
            .w = (width + i) >> i, .h = (height + i) >> i,
            .format = fmt, .sampleable = true,
            .import_handle = PL_HANDLE_DMA_BUF,
            .shared_mem = {
                .handle.fd = d->objects[obj].fd,
                .size = d->objects[obj].size,
                .offset = d->layers[i].offset[0],
                .stride_w = d->layers[i].pitch[0],
                .drm_format_mod = mod,
            },
        ));
        if (!va->planes[i])
            return false;
    }
    return true;
}

// Once the display negotiated opaque pictures, the ordinary CPU converter
// is no longer in the pipeline. Use vaGetImage if import proves unavailable.
static bool va_import_copy(pl_gpu gpu, pl_tex tex[4], struct pl_frame *frame,
                           const struct vaapi_pic_context *ctx, bool ten,
                           unsigned w, unsigned h)
{
    VADisplay dpy = ctx->va_dpy;
    VAImageFormat format = { .fourcc = ten ? VA_FOURCC_P010 : VA_FOURCC_NV12 };
    VAImage image;
    if (vaCreateImage(dpy, &format, w, h, &image))
        return false;
    bool ok = false;
    void *base;
    if (image.num_planes != 2 || image.format.fourcc != format.fourcc ||
        vaGetImage(dpy, ctx->surface, 0, 0, w, h, image.image_id) ||
        vaMapBuffer(dpy, image.buf, &base))
        goto done;

    for (unsigned i = 0; i < 2; i++) {
        const unsigned cols = (w + i) >> i, rows = (h + i) >> i;
        const unsigned bytes = 1u << (i + ten);
        const uint64_t pitch = image.pitches[i];
        if (pitch < cols * bytes ||
            image.offsets[i] + (rows - 1) * pitch + cols * bytes > image.data_size)
            goto unmap;
        const struct pl_plane_data data = {
            .type = PL_FMT_UNORM, .width = cols, .height = rows,
            .component_size = { ten ? 16 : 8, i ? (ten ? 16 : 8) : 0 },
            .component_map = { i, 2 }, .pixel_stride = bytes,
            .row_stride = pitch, .pixels = (uint8_t *)base + image.offsets[i],
        };
        if (!pl_upload_plane(gpu, &frame->planes[i], &tex[i], &data))
            goto unmap;
    }
    ok = true;
unmap:
    vaUnmapBuffer(dpy, image.buf);
done:
    vaDestroyImage(dpy, image.image_id);
    return ok;
}

static bool va_import_frame(vout_display_t *vd, pl_gpu gpu, struct va_import *va,
                            picture_t *pic, struct pl_frame *frame, pl_tex tex[4])
{
    const struct vaapi_pic_context *ctx = (const void *)pic->context;
    const unsigned w = pic->format.i_visible_width, h = pic->format.i_visible_height;
    const bool ten = va->format == VLC_CODEC_P010;
    if (!ctx || !w || !h || vaSyncSurface(ctx->va_dpy, ctx->surface))
        return false;

    frame->num_planes = 2;
    if (!va->fallback) {
        VADRMPRIMESurfaceDescriptor d = {0};
        if (vaExportSurfaceHandle(ctx->va_dpy, ctx->surface,
                VA_SURFACE_ATTRIB_MEM_TYPE_DRM_PRIME_2,
                VA_EXPORT_SURFACE_READ_ONLY | VA_EXPORT_SURFACE_SEPARATE_LAYERS,
                &d) == VA_STATUS_SUCCESS) {
            bool ok = va_import_planes(gpu, va, &d, w, h);
            for (unsigned i = 0; i < d.num_objects && i < 4; i++)
                close(d.objects[i].fd);
            if (ok) {
                va->held = picture_Hold(pic);
                for (unsigned i = 0; i < 2; i++)
                    frame->planes[i] = (struct pl_plane) {
                        .texture = va->planes[i], .components = i + 1,
                        .component_mapping = { i, 2, -1, -1 },
                    };
                if (!va->reported)
                    msg_Dbg(vd, "VA-API DMA-BUF import active %ux%u %s modifier %#"PRIx64,
                            w, h, ten ? "P010" : "NV12", d.objects[0].drm_format_modifier);
                va->reported = true;
                return true;
            }
            va_import_release(gpu, va);
        }
        va->fallback = true;
        msg_Warn(vd, "VA-API DMA-BUF import unavailable, using VAImage upload");
    }
    return va_import_copy(gpu, tex, frame, ctx, ten, w, h);
}

#endif
