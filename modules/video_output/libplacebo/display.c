/**
 * @file display.c
 * @brief libplacebo video output module
 */
/*****************************************************************************
 * Copyright © 2021 Niklas Haas
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2.1 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with this program; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston MA 02110-1301, USA.
 *****************************************************************************/

#include <stdlib.h>
#include <assert.h>

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include <vlc_common.h>
#include <vlc_threads.h>
#include <vlc_atomic.h>
#include <vlc_dialog.h>
#include <vlc_interrupt.h>
#include <vlc_plugin.h>
#include <vlc_vout_display.h>
#include <vlc_fs.h>
#include <vlc_subpicture.h>

#include "utils.h"
#include "instance.h"
#include "backdrop.h"

#include <libplacebo/renderer.h>
#include <libplacebo/utils/upload.h>
#include <libplacebo/swapchain.h>
#include <libplacebo/shaders/lut.h>
#include "liveaction.h"
#ifdef __linux__
# include "amd_videosr.h"
#endif

#if defined(__linux__) && defined(VLC_PL_LIBVA) && PL_API_VER >= 360
# include <va/va.h>
# if VA_CHECK_VERSION(1, 1, 0)
#  define VLC_PL_VA_IMPORT
#  include "va_import.h"
# endif
#endif

typedef struct vout_display_sys_t
{
    vlc_placebo_t *pl;
    pl_renderer renderer;
    pl_tex plane_tex[4];
#ifdef VLC_PL_VA_IMPORT
    struct va_import va;
#endif
    pl_tex fbo;
    struct vlc_placebo_backdrop *backdrop;
    bool backdrop_failed;

    // Pool of textures for the subpictures
    struct pl_overlay *overlays;
    struct pl_overlay_part *overlay_parts;
    pl_tex *overlay_tex;
    int num_overlays;

    // Storage for rendering parameters
    struct pl_filter_config upscaler;
    struct pl_filter_config downscaler;
    struct pl_deband_params deband;
    struct pl_sigmoid_params sigmoid;
    struct pl_color_map_params color_map;
    struct pl_dither_params dither;
    struct pl_render_params params;
    struct pl_color_space target;
    uint64_t target_icc_signature;
    struct pl_peak_detect_params peak_detect;
    enum pl_chroma_location yuv_chroma_loc;
    int dither_depth;

    struct pl_custom_lut *lut;
    char *lut_path;
    int lut_mode;

    const struct pl_hook *hook;
    char *hook_path;

    struct pl_dovi_metadata dovi_metadata;
    bool dovi_active;
    bool hdrplus_active;
    const struct pl_hook *liveaction[2];
#ifdef __linux__
    struct vendor_scaler vendor;
    bool vendor_failed; // Automatic: AMD refused this video, use LiveActionSR
#endif
    int scale_mode;
    unsigned skipped;
    vlc_tick_t previous_pts;
    // An engine that is unavailable or failed to render. Being too slow is
    // not a failure: the user is asked instead (scale_answer).
    bool scale_failed;
    /* Never switch upscaling off unasked. When it keeps missing deadlines,
     * automatic mode first drops from LiveActionSR Quality to Balanced by
     * itself (scale_level 1); after that the user is asked once per
     * playback. "vlccraft-scale-ask" on the video output is 1 while the
     * question is open, 5 when it also offers the lighter step; a remote
     * control answers with 2 (keep), 3 (turn off) or 4 (lighter). */
    int scale_level;
    atomic_int scale_answer;
    int scale_ask_mode;
    bool scale_ask_lighter, scale_ask_shown;
    vlc_interrupt_t *scale_ask_intr;
    vlc_thread_t scale_ask_thread;
    unsigned late_frames, scale_frames;
    bool overloaded;
    char last_status[128];
} vout_display_sys_t;

enum { SCALE_NOT_ASKED, SCALE_ASKING, SCALE_KEEP, SCALE_OFF, SCALE_LIGHTER };

// Display callbacks
static void PictureRender(vout_display_t *, picture_t *, const vlc_render_subpicture *, vlc_tick_t);
static void PictureDisplay(vout_display_t *, picture_t *);
static int SetDisplaySize(vout_display_t *, unsigned width, unsigned height);
static void Close(vout_display_t *);
static void UpdateParams(vout_display_t *);
static void UpdateColorspaceHint(vout_display_t *, const video_format_t *);
static void UpdateIccProfile(vout_display_t *, const vlc_icc_profile_t *);

static const struct vlc_display_operations ops = {
    .close = Close,
    .prepare = PictureRender,
    .display = PictureDisplay,
    .set_display_size = SetDisplaySize,
    .set_icc_profile = UpdateIccProfile,
};

static int Open(vout_display_t *vd,
                video_format_t *fmt, vlc_video_context *context)
{
    vout_display_sys_t *sys =
        vlc_obj_calloc(VLC_OBJECT(vd), 1, sizeof (*sys));
    if (unlikely(sys == NULL))
        return VLC_ENOMEM;

    char *name = var_InheritString(vd, "pl-gpu");
    sys->pl = vlc_placebo_Create(vd->cfg, name);
    free(name);
    if (sys->pl == NULL)
        return VLC_EGENERIC;

    /* From now on, the error label will reset this to NULL. */
    vd->sys = sys;

    if (vlc_placebo_MakeCurrent(sys->pl) != VLC_SUCCESS)
        goto error;

    // Set colorspace hint *before* first swapchain resize
    UpdateColorspaceHint(vd, fmt);

    // Set initial framebuffer size
    int width = (int) vd->cfg->display.width;
    int height = (int) vd->cfg->display.height;
    if (!pl_swapchain_resize(sys->pl->swapchain, &width, &height))
        goto error;

    pl_gpu gpu = sys->pl->gpu;
    sys->renderer = pl_renderer_create(sys->pl->log, gpu);
    if (!sys->renderer)
        goto error;

    vlc_placebo_ReleaseCurrent(sys->pl);

    // Attempt using the input format as the display format
#ifdef VLC_PL_VA_IMPORT
    sys->va.format = va_import_format(gpu, context, vd->source);
    if (sys->va.format)
        fmt->i_chroma = vd->source->i_chroma;
    else
#endif
    if (vlc_placebo_FormatSupported(gpu, vd->source->i_chroma)) {
        fmt->i_chroma = vd->source->i_chroma;
    } else {
        fmt->i_chroma = 0;
        vlc_fourcc_t *list = vlc_fourcc_GetFallback(vd->source->i_chroma);
        if (list != NULL)
        {
            for (const vlc_fourcc_t *fcc = list; *fcc; fcc++) {
                if (vlc_placebo_FormatSupported(gpu, *fcc)) {
                    fmt->i_chroma = *fcc;
                    break;
                }
            }
            free(list);
        }

        if (fmt->i_chroma == 0) {
            fmt->i_chroma = VLC_CODEC_RGBA;
            msg_Warn(vd, "Failed picking any suitable input format, falling "
                     "back to RGBA for sanity!");
        }
    }
    sys->yuv_chroma_loc = vlc_fourcc_IsYUV(fmt->i_chroma) ?
                          vlc_placebo_ChromaLoc(fmt) : PL_CHROMA_UNKNOWN;

    // Hard-coded list of supported subtitle chromas (non-planar only!)
    static const vlc_fourcc_t subfmts[] = {
        VLC_CODEC_RGBA,
        VLC_CODEC_BGRA,
        VLC_CODEC_RGB555LE,
        VLC_CODEC_RGB565LE,
        VLC_CODEC_RGB24,
        VLC_CODEC_XRGB,
        VLC_CODEC_RGB233,
        VLC_CODEC_GREY,
        0
    };

    vd->info.subpicture_chromas = subfmts;
    vd->ops = &ops;
    var_Create(vlc_object_parent(vd), "vlccraft-hdr-status", VLC_VAR_STRING);
    var_Create(vlc_object_parent(vd), "vlccraft-scale-ask", VLC_VAR_INTEGER);
    atomic_init(&sys->scale_answer, SCALE_NOT_ASKED);

    UpdateParams(vd);
    (void) context;
    return VLC_SUCCESS;

error:
    pl_renderer_destroy(&sys->renderer);
    vlc_placebo_Release(sys->pl);
    vd->sys = NULL;
    return VLC_EGENERIC;
}

static void Close(vout_display_t *vd)
{
    var_SetString(vlc_object_parent(vd), "vlccraft-hdr-status", "");
    var_Destroy(vlc_object_parent(vd), "vlccraft-hdr-status");
    vout_display_sys_t *sys = vd->sys;
    if (sys->scale_ask_intr) {
        vlc_interrupt_kill(sys->scale_ask_intr);
        vlc_join(sys->scale_ask_thread, NULL);
        vlc_interrupt_destroy(sys->scale_ask_intr);
        sys->scale_ask_intr = NULL;
    }
    var_SetInteger(vlc_object_parent(vd), "vlccraft-scale-ask", 0);
    var_Destroy(vlc_object_parent(vd), "vlccraft-scale-ask");
    pl_gpu gpu = sys->pl->gpu;

#ifdef __linux__
    vendor_close(&sys->vendor);
#endif
    if (vlc_placebo_MakeCurrent(sys->pl) == VLC_SUCCESS) {
        pl_gpu_finish(gpu);
#ifdef __linux__
        pl_tex_destroy(gpu, &sys->vendor.texture);
#endif
#ifdef VLC_PL_VA_IMPORT
        va_import_release(gpu, &sys->va);
#endif
        for (int i = 0; i < 4; i++)
            pl_tex_destroy(gpu, &sys->plane_tex[i]);
        for (int i = 0; i < sys->num_overlays; i++)
            pl_tex_destroy(gpu, &sys->overlay_tex[i]);
        vlc_placebo_backdrop_Delete(sys->backdrop);
        pl_renderer_destroy(&sys->renderer);
        vlc_placebo_ReleaseCurrent(sys->pl);
    }

    if (sys->overlays) {
        free(sys->overlays);
        free(sys->overlay_parts);
        free(sys->overlay_tex);
    }

    pl_lut_free(&sys->lut);
    free(sys->lut_path);

    pl_mpv_user_shader_destroy(&sys->hook);
    pl_mpv_user_shader_destroy(&sys->liveaction[0]);
    pl_mpv_user_shader_destroy(&sys->liveaction[1]);
    free(sys->hook_path);

    vlc_placebo_Release(sys->pl);
}

// Same texts and buttons as AskSlowScale in win32/direct3d11.cpp, so the
// translations are shared. Runs on its own thread: rendering never waits.
static void *AskSlowScale(void *data)
{
    vout_display_t *vd = data;
    vout_display_sys_t *sys = vd->sys;
    vlc_thread_set_name("vlc-pl-ask");
    vlc_interrupt_set(sys->scale_ask_intr);
    const bool lighter = sys->scale_ask_lighter;
    const int answer = vlc_dialog_wait_question(vd, VLC_DIALOG_QUESTION_WARNING,
        _("Keep upscaling"), _("Turn upscaling off"),
        lighter ? _("Use lighter upscaling") : NULL,
        _("AI upscaling is too slow"), "%s", lighter ?
        _("The graphics processor cannot upscale this video in time, so "
          "pictures are late or lost and playback may stutter. You can keep "
          "upscaling, use a lighter upscaling step or turn it off for this "
          "video.") :
        _("The graphics processor cannot upscale this video in time, so "
          "pictures are late or lost and playback may stutter. You can keep "
          "upscaling or turn it off for this video."));
    vlc_interrupt_set(NULL);
    // A remote control may have answered first.
    int asking = SCALE_ASKING;
    atomic_compare_exchange_strong(&sys->scale_answer, &asking,
        answer == 1 ? SCALE_OFF : answer == 2 && lighter ? SCALE_LIGHTER : SCALE_KEEP);
    return NULL;
}

// Report the rendered surface, not the requested mode or a claim about
// the display's physical signal. Notify Qt only when the format changes.
static void ReportHdr(vout_display_t *vd, const struct pl_color_space *input,
                      const struct pl_color_space *output, int scale)
{
    vout_display_sys_t *sys = vd->sys;
    const char *source = sys->dovi_active ? "Dolby Vision"
                       : sys->hdrplus_active ? "HDR10+"
                       : input->transfer == PL_COLOR_TRC_HLG ? "HLG"
                       : input->transfer == PL_COLOR_TRC_PQ ?
                         (input->primaries == PL_COLOR_PRIM_BT_2020 ? "HDR10" : "HDR PQ")
                       : NULL;
    const char *surface = !source ? NULL
                        : output->transfer == PL_COLOR_TRC_PQ ?
                          (output->primaries == PL_COLOR_PRIM_BT_2020 ? "HDR10" : "HDR PQ")
                        : output->transfer == PL_COLOR_TRC_HLG ? "HLG"
                        : output->transfer == PL_COLOR_TRC_UNKNOWN ? "?"
                        : pl_color_space_is_hdr(output) ? "HDR" : "SDR";
    char status[128];
    const unsigned w = vd->fmt->i_visible_width, h = vd->fmt->i_visible_height;
    char hdr[48];
    if (surface && strcmp(source, surface))
        snprintf(hdr, sizeof(hdr), "%s → %s", source, surface);
    else
        snprintf(hdr, sizeof(hdr), "%s", source ? source : "");
    if (scale > 0)
        snprintf(status, sizeof(status), "%s|%u×%u → %u×%u|%u×%u|%s|active",
                 hdr, w, h, vd->place->width, vd->place->height, w*2, h*2,
                 scale == 5 ? "NVIDIA VideoSR" : scale == 4 ? "AMD VideoSR" : scale == 3 ? "LiveActionSR Quality" : "LiveActionSR Balanced");
    else
        snprintf(status, sizeof(status), "%s|%u×%u → %u×%u|||%s",
                 hdr, w, h, vd->place->width, vd->place->height,
                 scale < 0 ? "fallback" : "standard");
    if (!strcmp(sys->last_status, status))
        return;
    strcpy(sys->last_status, status);
    var_SetString(vlc_object_parent(vd), "vlccraft-hdr-status", status);
    msg_Dbg(vd, "Renderer status: %s", *status ? status : "SDR");
}

static void PictureRender(vout_display_t *vd, picture_t *pic,
                          const vlc_render_subpicture *subpicture,
                          vlc_tick_t date)
{
    vout_display_sys_t *sys = vd->sys;
    pl_gpu gpu = sys->pl->gpu;
    bool failed = false;
    const vlc_tick_t start = vlc_tick_now();

    if (vlc_placebo_MakeCurrent(sys->pl) != VLC_SUCCESS)
        return;

    // Dolby Vision reshaping produces BT.2020/PQ even when the base layer
    // advertises SDR or HLG. Set the hint before acquiring the first frame.
    const bool dovi = picture_GetAncillary(pic, VLC_ANCILLARY_ID_DOVI) != NULL;
    if (dovi != sys->dovi_active) {
        sys->dovi_active = dovi;
        msg_Dbg(vd, "Dolby Vision reshaping %s", dovi ? "active" : "inactive");
        UpdateColorspaceHint(vd, vd->fmt);
    }

    struct pl_swapchain_frame frame;
    if (!pl_swapchain_start_frame(sys->pl->swapchain, &frame)) {
        vlc_placebo_ReleaseCurrent(sys->pl);
        return; // Probably benign error, ignore it
    }
    sys->fbo = frame.fbo;
    vlc_window_backdrops_t *backdrops = NULL;
    const struct vlc_window_backdrop_region *backdrop_regions = NULL;
    size_t num_backdrops = 0;
    pl_tex render_target = frame.fbo;

#if PL_API_VER >= 199
    bool need_vflip = false;
#else
    bool need_vflip = frame.flipped;
#endif

    video_format_t storage = *vd->fmt;
#ifdef VLC_PL_VA_IMPORT
    va_import_release(gpu, &sys->va);
    if (sys->va.format)
        storage.i_chroma = sys->va.format;
#endif
    struct pl_frame img = {
        .num_planes = pic->i_planes,
        .color      = vlc_placebo_ColorSpace(vd->fmt),
        .repr       = vlc_placebo_ColorRepr(&storage),
        .crop = vlc_placebo_PictureCrop(pic, vd->source),
    };

#ifdef VLC_PL_VA_IMPORT
    if (sys->va.format == VLC_CODEC_P010)
        img.repr.bits = (struct pl_bit_encoding){ .sample_depth = 16,
            .color_depth = 10, .bit_shift = 6 };
#endif

    vlc_placebo_frame_DoviMetadata(&img, pic, &sys->dovi_metadata);

    struct vlc_ancillary *iccp = picture_GetAncillary(pic, VLC_ANCILLARY_ID_ICC);
    if (iccp) {
        vlc_icc_profile_t *icc = vlc_ancillary_GetData(iccp);
        img.profile.data = icc->data;
        img.profile.len = icc->size;
        pl_icc_profile_compute_signature(&img.profile);
    }

    struct vlc_ancillary *hdrplus = picture_GetAncillary(pic, VLC_ANCILLARY_ID_HDR10PLUS);
    // On hybrid files, HDR10+ describes the base layer, not reshaped pixels.
    const vlc_video_hdr_dynamic_metadata_t *hdm = hdrplus && !dovi
        ? vlc_ancillary_GetData(hdrplus) : NULL;
    if (hdm && hdm->application_version <= 1) {
        vlc_placebo_HdrMetadata(hdm, &img.color.hdr);
#if PL_API_VER >= 242
        if (!sys->hdrplus_active)
            msg_Dbg(vd, "HDR10+ scene metadata active (average %.1f nits)", img.color.hdr.scene_avg);
        sys->hdrplus_active = true;
#endif
    } else
        sys->hdrplus_active = false;

    if (sys->scale_ask_shown) {
        // The question is open: take an answer from a remote control, and
        // clear the flag once it is answered from either side.
        const int64_t remote = var_GetInteger(vlc_object_parent(vd), "vlccraft-scale-ask");
        int asking = SCALE_ASKING;
        if ((remote == 2 || remote == 3 || (remote == 4 && sys->scale_ask_lighter)) &&
            atomic_compare_exchange_strong(&sys->scale_answer, &asking,
                remote == 3 ? SCALE_OFF : remote == 4 ? SCALE_LIGHTER : SCALE_KEEP))
            vlc_interrupt_kill(sys->scale_ask_intr); // closes the dialog
        else if (remote == 4 && !sys->scale_ask_lighter)
            var_SetInteger(vlc_object_parent(vd), "vlccraft-scale-ask", 1); // not offered
        if (atomic_load(&sys->scale_answer) != SCALE_ASKING) {
            var_SetInteger(vlc_object_parent(vd), "vlccraft-scale-ask", 0);
            sys->scale_ask_shown = false;
        }
    }
    const int mode = var_GetInteger(vlc_object_instance(vd), "vlccraft-video-scale");
    // 6 is Automatic with a verified AMD bridge: AMD VideoSR takes the frames
    // it can, LiveActionSR the rest, like the driver upscalers on Windows.
    const bool automatic = mode == 2 || mode == 6;
    const vlc_fourcc_t chroma = vd->fmt->i_chroma;
    // The AMD bridge reads host luma: 8-bit bytes, or 10-bit samples shifted
    // to the P010 layout. NVIDIA's bridge takes 8-bit only.
    const int vendor_shift = chroma == VLC_CODEC_I420_10L ? 6 :
        chroma == VLC_CODEC_P010 && storage.i_chroma == VLC_CODEC_P010 ? 0 : -1;
    const bool vendor_input = storage.i_chroma == chroma &&
        (chroma == VLC_CODEC_I420 || chroma == VLC_CODEC_YV12 || chroma == VLC_CODEC_NV12 ||
         (mode != 5 && vendor_shift >= 0));
    const bool vendor = mode == 4 || mode == 5 ||
        (mode == 6 && !sys->vendor_failed && vendor_input);
    const char *engine = mode == 5 ? "NVIDIA VideoSR" : vendor ? "AMD VideoSR" : "LiveActionSR";
    // The vendor bridge reads the visible luma bytes directly. Keep their offset and pitch
    // for a possible fallback instead of uploading the same plane twice.
    struct pl_plane_data luma = {0};
#ifdef VLC_PL_VA_IMPORT
    if (sys->va.format) {
        if (!va_import_frame(vd, gpu, &sys->va, pic, &img, sys->plane_tex)) {
            msg_Err(vd, "Failed reading VA-API surface");
            failed = true;
            goto done;
        }
    } else
#endif
    {
        struct pl_plane_data data[4];
        if (!vlc_placebo_PlaneData(pic, data)) {
            failed = true;
            goto done;
        }
        if (vendor && pic->i_planes >= 2)
            luma = data[0];
        for (int i = luma.pixels ? 1 : 0; i < pic->i_planes; i++) {
            if (!pl_upload_plane(gpu, &img.planes[i], &sys->plane_tex[i], &data[i])) {
                msg_Err(vd, "Failed uploading image data!");
                failed = true;
                goto done;
            }
        }
    }

    for (int i = 0; i < img.num_planes; i++) {
        struct pl_plane *plane = &img.planes[i];
        // Matches only the chroma planes, never luma or alpha
        if (sys->yuv_chroma_loc != PL_CHROMA_UNKNOWN && i != 0 && i != 3)
            pl_chroma_location_offset(sys->yuv_chroma_loc, &plane->shift_x,
                                      &plane->shift_y);
    }

    struct pl_frame target;
    pl_frame_from_swapchain(&target, &frame);
    backdrops = vlc_window_HoldBackdrops(vd->cfg->window);
    backdrop_regions = vlc_window_GetBackdropRegions(backdrops, &num_backdrops);
    if (num_backdrops > 0)
    {
        if (!sys->backdrop)
            sys->backdrop = vlc_placebo_backdrop_New(sys->pl->log, gpu);
        pl_tex texture = sys->backdrop
            ? vlc_placebo_backdrop_Target(sys->backdrop, frame.fbo) : NULL;
        if (texture)
            render_target = target.planes[0].texture = texture;
        else if (!sys->backdrop_failed)
            msg_Warn(vd, "Cannot prepare the video blur");
        if (!texture)
            sys->backdrop_failed = true;
    }
    else
    {
        vlc_placebo_backdrop_Delete(sys->backdrop);
        sys->backdrop = NULL;
        sys->backdrop_failed = false;
    }
    if (vd->cfg->icc_profile) {
        target.profile.data = vd->cfg->icc_profile->data;
        target.profile.len = vd->cfg->icc_profile->size;
        target.profile.signature = sys->target_icc_signature;
        if (!target.profile.signature) {
            pl_icc_profile_compute_signature(&target.profile);
            sys->target_icc_signature = target.profile.signature;
        }
    }

    // Set the target crop dynamically based on the swapchain flip state
    vout_display_place_t place = *vd->place;
    if (need_vflip)
    {
        place.y = place.height + place.y;
        place.height = -place.height;
    }

#define SWAP(a, b) { float _tmp = (a); (a) = (b); (b) = _tmp; }
    switch (vd->fmt->orientation) {
    case ORIENT_HFLIPPED:
        SWAP(img.crop.x0, img.crop.x1);
        break;
    case ORIENT_VFLIPPED:
        SWAP(img.crop.y0, img.crop.y1);
        break;
    case ORIENT_ROTATED_90:
        img.rotation = PL_ROTATION_90;
        break;
    case ORIENT_ROTATED_180:
        img.rotation = PL_ROTATION_180;
        break;
    case ORIENT_ROTATED_270:
        img.rotation = PL_ROTATION_270;
        break;
    case ORIENT_TRANSPOSED:
        img.rotation = PL_ROTATION_90;
        SWAP(img.crop.y0, img.crop.y1);
        break;
    case ORIENT_ANTI_TRANSPOSED:
        img.rotation = PL_ROTATION_90;
        SWAP(img.crop.x0, img.crop.x1);
    default:
        break;
    }

    target.crop = (struct pl_rect2df) {
        place.x, place.y, place.x + place.width, place.y + place.height,
    };

    // Override the target colorimetry only if the user requests it
    if (sys->target.primaries)
        target.color.primaries = sys->target.primaries;
    if (sys->target.transfer)
        target.color.transfer = sys->target.transfer;
    if (sys->dither_depth > 0) {
        // override the sample depth without affecting the color encoding
        struct pl_bit_encoding *bits = &target.repr.bits;
        float scale = bits->color_depth / bits->sample_depth;
        bits->sample_depth = sys->dither_depth;
        bits->color_depth = scale * sys->dither_depth;
    }

    if (subpicture) {
        int num_regions = subpicture->regions.size;
        const struct subpicture_region_rendered *r;

        // Grow the overlays array if needed
        if (num_regions > sys->num_overlays) {
            sys->overlays = realloc(sys->overlays, num_regions * sizeof(struct pl_overlay));
            sys->overlay_parts = realloc(sys->overlay_parts, num_regions * sizeof(struct pl_overlay_part));
            sys->overlay_tex = realloc(sys->overlay_tex, num_regions * sizeof(pl_tex));
            if (!sys->overlays || !sys->overlay_parts || !sys->overlay_tex) {
                // Unlikely OOM, just do whatever
                sys->num_overlays = 0;
                failed = true;
                goto done;
            }
            // Clear the newly added texture pointers for pl_upload_plane
            for (int i = sys->num_overlays; i < num_regions; i++)
                sys->overlay_tex[i] = NULL;
            sys->num_overlays = num_regions;
        }

        // Upload all of the regions
        int i = 0;
        vlc_vector_foreach(r, &subpicture->regions) {
            assert(r->p_picture->i_planes == 1);
            struct pl_plane_data subdata[4];
            if (!vlc_placebo_PlaneData(r->p_picture, subdata))
                assert(!"Failed processing the subpicture_t into pl_plane_data!?");

            if (!pl_upload_plane(gpu, NULL, &sys->overlay_tex[i], subdata)) {
                msg_Err(vd, "Failed uploading subpicture region!");
                num_regions = i; // stop here
                break;
            }

            int ysign = need_vflip ? (-1) : 1;
            // Local patch: subpicture regions carry straight (non-premultiplied)
            // alpha, like the OpenGL output assumes (GL_SRC_ALPHA blending).
            // vlc_placebo_ColorRepr() always says premultiplied, which draws
            // bright fringes and hard edges around bitmap subtitles.
            struct pl_color_repr sub_repr = vlc_placebo_ColorRepr(&r->p_picture->format);
            sub_repr.alpha = PL_ALPHA_INDEPENDENT;
            sys->overlays[i] = (struct pl_overlay) {
                .tex   = sys->overlay_tex[i],
                .mode  = PL_OVERLAY_NORMAL,
                .color = vlc_placebo_ColorSpace(&r->p_picture->format),
                .repr  = sub_repr,
                .parts = &sys->overlay_parts[i],
                .num_parts = 1,
            };

            sys->overlay_parts[i] = (struct pl_overlay_part) {
                .src = {
                    .x1 = r->p_picture->format.i_visible_width,
                    .y1 = r->p_picture->format.i_visible_height,
                },
                .dst = {
                    .x0 = r->place.x,
                    .y0 = r->place.y * ysign,
                    .x1 = (r->place.x + r->place.width ),
                    .y1 = (r->place.y + r->place.height) * ysign,
                },
            };
            i++;
        }

        // Update the target information to reference the subpictures
        target.overlays = sys->overlays;
        target.num_overlays = num_regions;
    }

    // If we don't cover the entire output, clear it first
    // struct pl_rect2d full = {0, 0, frame.fbo->params.w, frame.fbo->params.h };
    // struct pl_rect2d norm = {place.x, place.y, place.x + place.width, place.y + place.height };
    // pl_rect2d_normalize(&norm);
    // if (!pl_rect2d_eq(norm, full)) {
        // TODO: make background color configurable?
        pl_tex_clear(gpu, render_target, (float[4]){ 0.0, 0.0, 0.0, 0.0 });
    // }

    switch (sys->lut_mode) {
    case LUT_DECODING:
        img.lut_type = PL_LUT_CONVERSION;
        img.lut = sys->lut;
        break;
    case LUT_ENCODING:
        target.lut_type = PL_LUT_CONVERSION;
        target.lut = sys->lut;
        break;
    }

    // Preserve user shaders and HDR. The network expects a separate,
    // uncropped luma plane, with no decoder padding in its coordinates.
    // The AMD bridge doubles the whole plane and keeps the crop.
    const unsigned w = vd->fmt->i_visible_width, h = vd->fmt->i_visible_height;
    const bool uncropped = img.crop.x0 == 0 && img.crop.y0 == 0 &&
        img.crop.x1 == w && img.crop.y1 == h;
    const bool cropped_ok = uncropped || (vendor && mode != 5 &&
        img.crop.x0 >= 0 && img.crop.y0 >= 0 && img.crop.x1 <= w && img.crop.y1 <= h);
    const float shown_w = img.crop.x1 - img.crop.x0, shown_h = img.crop.y1 - img.crop.y0;
    // LiveActionSR and AMD VideoSR double any source below 8K; the texture
    // test below refuses what the GPU cannot hold. NVIDIA's bridge takes
    // 8-bit sources up to 1280x720 (its own limit, see extras/dvd-sr).
    const bool fits = mode == 5 ? w <= 1280 && h <= 1280 && (w <= 720 || h <= 720)
                                : w < 7680 && h < 4320;
    const bool requested = mode && w && h && fits && shown_w > 0 && shown_h > 0 &&
        vd->place->width > shown_w && vd->place->height > shown_h;
    const vlc_tick_t interval = vd->fmt->i_frame_rate && vd->fmt->i_frame_rate_base
        ? vlc_tick_from_samples(vd->fmt->i_frame_rate_base, vd->fmt->i_frame_rate) : 0;
    if (mode != sys->scale_mode && atomic_load(&sys->scale_answer) != SCALE_ASKING) {
        // A mode picked in the menu starts normally, also after "off".
        atomic_store(&sys->scale_answer, SCALE_NOT_ASKED);
        sys->scale_level = 0;
    }
    const int answer = atomic_load(&sys->scale_answer);
    const bool lighter = answer == SCALE_LIGHTER && mode == sys->scale_ask_mode;
    // Automatic reserves the wider network for film-rate sources, until it
    // proves too slow for them (scale_level).
    // The networks work on intermediate pictures 4 (Balanced) or 8 (Quality)
    // times as wide as the source. Vulkan render targets stop at 16384 on
    // common GPUs, below the texture limit, so test both.
    const int tex_limit = __MIN(gpu->limits.max_tex_2d_dim, 16384);
    const bool quality_fits = gpu->glsl.compute && 8 * (int64_t)w <= tex_limit;
    const bool balanced_fits = gpu->glsl.compute && 4 * (int64_t)w <= tex_limit;
    // A source too wide for Quality uses Balanced, as an unavailable engine would.
    const bool quality = !vendor && !lighter && quality_fits && (mode == 3 ||
        (automatic && !sys->scale_level && interval >= VLC_TICK_FROM_MS(33)));
    // LiveActionSR samples through HOOKED_mul, so 10-bit planes work too.
    const bool eligible = requested && answer != SCALE_OFF && !sys->hook &&
        !sys->dovi_active && !sys->hdrplus_active &&
        !pl_color_space_is_hdr(&img.color) && img.num_planes >= 2 &&
        (vendor ? vendor_input :
         chroma == VLC_CODEC_I420 || chroma == VLC_CODEC_YV12 || storage.i_chroma == VLC_CODEC_NV12 ||
         chroma == VLC_CODEC_I420_10L || storage.i_chroma == VLC_CODEC_P010) &&
        cropped_ok &&
        (luma.pixels ? luma.width == (int)w && luma.height == (int)h :
         img.planes[0].texture->params.w == (int)w && img.planes[0].texture->params.h == (int)h);
    if (!eligible || mode != sys->scale_mode) {
        sys->previous_pts = VLC_TICK_INVALID;
        sys->skipped = 0;
        sys->scale_frames = sys->late_frames = 0;
        sys->overloaded = false;
        if (mode != sys->scale_mode) {
#if PL_API_VER >= 360
            // A rejected hook stays disabled until an explicit retry.
            if (sys->scale_failed && !sys->hook)
                pl_renderer_reset_errors(sys->renderer, &(struct pl_render_errors){
                    .errors = PL_RENDER_ERR_HOOKS,
                });
#endif
            sys->scale_failed = false;
            sys->vendor_failed = false;
        }
        sys->scale_mode = mode;
    }
    const struct pl_hook **hook = &sys->liveaction[quality];
    if (!vendor && eligible && !*hook && !sys->scale_failed) {
        if (quality ? quality_fits : balanced_fits)
            *hook = LoadLiveAction(gpu, quality);
        if (!*hook) {
            sys->scale_failed = true;
            msg_Warn(vd, "LiveActionSR unavailable, keeping standard scaling");
        }
    }
    struct pl_render_params params = sys->params;
    bool active = eligible && !sys->scale_failed;
    const struct pl_frame original = img;
#ifdef __linux__
    if (!vendor && sys->vendor.instance)
        vendor_close(&sys->vendor);
    if (active && vendor && !vendor_render(&sys->vendor, gpu, &luma, w, h, vendor_shift, &img, mode)) {
        vendor_close(&sys->vendor);
        active = false;
        img = original;
        if (mode == 6) {
            // Automatic continues with LiveActionSR from the next frame.
            sys->vendor_failed = true;
            msg_Warn(vd, "%s cannot take this video, using LiveActionSR", engine);
        } else {
            sys->scale_failed = true;
            msg_Warn(vd, "%s unavailable, keeping standard scaling", engine);
        }
    }
#endif
    if (active && !vendor) {
        params.hooks = hook;
        params.num_hooks = 1;
    }
    bool rendered = (img.planes[0].texture ||
        pl_upload_plane(gpu, &img.planes[0], &sys->plane_tex[0], &luma)) &&
        pl_render_image(sys->renderer, &img, &target, &params);
    if (active && (!rendered
#if PL_API_VER >= 360
        || (!vendor && (pl_renderer_get_errors(sys->renderer).errors & PL_RENDER_ERR_HOOKS))
#endif
        )) {
        active = false;
        sys->scale_failed = true;
        img = original;
        msg_Warn(vd, "%s failed, keeping standard scaling", engine);
        params = sys->params;
        rendered = (img.planes[0].texture ||
            pl_upload_plane(gpu, &img.planes[0], &sys->plane_tex[0], &luma)) &&
            pl_render_image(sys->renderer, &img, &target, &params);
    }
    if (!rendered) {
        msg_Err(vd, "Failed rendering frame!");
        failed = true;
        goto done;
    }
    ReportHdr(vd, &img.color, &target.color, active ? (vendor ? (mode == 5 ? 5 : 4) : quality ? 3 : 1) : requested ? -1 : 0);
    bool slow = false;
    if (active) {
        // Ignore seeks and isolated gaps. A decoder can skip frames before
        // the ordinary display deadline check ever sees them.
        const vlc_tick_t pts = pic->date;
        if (interval && sys->previous_pts > 0 && pts > sys->previous_pts &&
            pts - sys->previous_pts > interval + interval/2 &&
            pts - sys->previous_pts < VLC_TICK_FROM_MS(250) &&
            vlc_tick_now() - start > interval) {
            if (++sys->skipped >= 3) {
                msg_Warn(vd, "GPU upscaling keeps skipping frames");
                slow = true;
            }
        } else
            sys->skipped = 0;
        sys->previous_pts = pts;
    }
    if (active && date != VLC_TICK_INVALID) {
        if (vlc_tick_now() > date + VLC_TICK_FROM_MS(3))
            sys->late_frames++;
        if (++sys->scale_frames == 25) {
            if (sys->overloaded && sys->late_frames >= 4) {
                msg_Warn(vd, "GPU upscaling keeps missing deadlines");
                slow = true;
            }
            sys->overloaded = sys->late_frames >= 4;
            sys->scale_frames = sys->late_frames = 0;
        }
    }
    if (slow) {
        const char *slow_name = vendor ? engine : quality ? "LiveActionSR Quality" : "LiveActionSR Balanced";
        if (automatic && quality && !sys->scale_level &&
            atomic_load(&sys->scale_answer) == SCALE_NOT_ASKED) {
            // Linux's first step: automatic mode drops to Balanced unasked.
            sys->scale_level = 1;
            msg_Warn(vd, "%s misses deadlines, switching to LiveActionSR Balanced", slow_name);
        } else if (atomic_load(&sys->scale_answer) == SCALE_NOT_ASKED) {
            // Only LiveActionSR Quality has a lighter step (Balanced). The
            // AMD and NVIDIA engines have no smaller target, so their
            // question has two buttons.
            if (sys->scale_ask_intr) {
                // An earlier question, answered before the mode changed.
                vlc_interrupt_kill(sys->scale_ask_intr);
                vlc_join(sys->scale_ask_thread, NULL);
                vlc_interrupt_destroy(sys->scale_ask_intr);
            }
            sys->scale_ask_lighter = quality;
            sys->scale_ask_mode = mode;
            sys->scale_ask_intr = vlc_interrupt_create();
            // Set before the thread starts: it may answer at once.
            atomic_store(&sys->scale_answer, SCALE_ASKING);
            if (sys->scale_ask_intr &&
                vlc_clone(&sys->scale_ask_thread, AskSlowScale, vd) == 0) {
                var_SetInteger(vlc_object_parent(vd), "vlccraft-scale-ask",
                               sys->scale_ask_lighter ? 5 : 1);
                sys->scale_ask_shown = true;
                msg_Warn(vd, "%s misses deadlines, asking whether to keep it", slow_name);
            } else {
                if (sys->scale_ask_intr)
                    vlc_interrupt_destroy(sys->scale_ask_intr);
                sys->scale_ask_intr = NULL;
                atomic_store(&sys->scale_answer, SCALE_KEEP);
            }
        }
        // keepGoing(): clear the counters after any decision.
        sys->skipped = 0;
        sys->overloaded = false;
        sys->scale_frames = sys->late_frames = 0;
    }

    /* Work on the final display, after scaling, color management and overlays.
     * Decoder pictures and saved snapshots retain their original pixels. */
    if (render_target != frame.fbo)
    {
        const bool success = vlc_placebo_backdrop_Render(sys->backdrop, frame.fbo,
            backdrop_regions, num_backdrops, frame.flipped);
        if (!success)
        {
            if (!sys->backdrop_failed)
                msg_Warn(vd, "Cannot draw the video blur");
            target.planes[0].texture = frame.fbo;
            pl_tex_clear(gpu, frame.fbo, (float[4]) {0, 0, 0, 0});
            if (!pl_render_image(sys->renderer, &img, &target, &params))
                failed = true;
        }
        sys->backdrop_failed = !success;
    }

done:
    vlc_window_ReleaseBackdrops(backdrops);

    if (failed)
        pl_tex_clear(gpu, frame.fbo, (float[4]){ 1.0, 0.0, 0.0, 1.0 });

    pl_gpu_flush(gpu);

    vlc_placebo_ReleaseCurrent(sys->pl);
}

static void PictureDisplay(vout_display_t *vd, picture_t *pic)
{
    VLC_UNUSED(pic);
    vout_display_sys_t *sys = vd->sys;
    if (!sys->fbo)
        return;

    sys->fbo = NULL;
    if (vlc_placebo_MakeCurrent(sys->pl) == VLC_SUCCESS) {
        if (!pl_swapchain_submit_frame(sys->pl->swapchain))
            msg_Err(vd, "Failed rendering frame!");
        pl_swapchain_swap_buffers(sys->pl->swapchain);
        vlc_placebo_ReleaseCurrent(sys->pl);
    }
}

static void UpdateColorspaceHint(vout_display_t *vd, const video_format_t *fmt)
{
    vout_display_sys_t *sys = vd->sys;
    struct pl_swapchain_colors hint = {0};

    switch (var_InheritInteger(vd, "pl-output-hint")) {
    case OUTPUT_AUTO: ;
        const struct pl_color_space csp = vlc_placebo_ColorSpace(fmt);
        hint.primaries = sys->dovi_active ? PL_COLOR_PRIM_BT_2020 : csp.primaries;
        hint.transfer = sys->dovi_active ? PL_COLOR_TRC_PQ : csp.transfer;
        hint.hdr = csp.hdr;
        break;
    case OUTPUT_SDR:
        hint.primaries = PL_COLOR_PRIM_BT_709;
        hint.transfer = PL_COLOR_TRC_SRGB;
        break;
    case OUTPUT_HDR10:
        hint.primaries = PL_COLOR_PRIM_BT_2020;
        hint.transfer = PL_COLOR_TRC_PQ;
        break;
    case OUTPUT_HLG:
        hint.primaries = PL_COLOR_PRIM_BT_2020;
        hint.transfer = PL_COLOR_TRC_HLG;
        break;
    }

    pl_swapchain_colorspace_hint(sys->pl->swapchain, &hint);
}

static void UpdateIccProfile(vout_display_t *vd, const vlc_icc_profile_t *prof)
{
    vout_display_sys_t *sys = vd->sys;
    sys->target_icc_signature = 0; /* recompute signature on next PictureRender */
    (void) prof; /* we get the current value from vout_display_cfg_t */
}

static int SetDisplaySize(vout_display_t *vd, unsigned width_, unsigned height_)
{
    vout_display_sys_t *sys = vd->sys;

    /* The following resize should be automatic on most platforms but can
     * trigger bugs on some platform with some drivers, that have been seen
     * on Windows in particular. Doing it right now enforces the correct
     * behavior and prevents these bugs.
     * In addition, platforms like Wayland need the call as the size of the
     * window is defined by the size of the content, and not the opposite.
     * The swapchain creation won't be done twice with this call. */
    int width = (int) width_;
    int height = (int) height_;
    if (vlc_placebo_MakeCurrent(sys->pl) != VLC_SUCCESS)
        return VLC_SUCCESS; // ignore errors

    vlc_placebo_Resize(sys->pl, width_, height_);
    pl_swapchain_resize(sys->pl->swapchain, &width, &height);
    vlc_placebo_ReleaseCurrent(sys->pl);

    /* NOTE: We currently ignore resizing failures that are transient
     * on X11. Maybe improving resizing might fix that, but we don't
     * implement reset_pictures anyway.
    if (width != (int) width_ || height != (int) height_)
        return VLC_EGENERIC;
    */
    return VLC_SUCCESS;
}

static void LoadCustomLUT(vout_display_sys_t *sys, const char *filepath)
{
    if (!filepath || !*filepath) {
        pl_lut_free(&sys->lut);
        return;
    }

    if (sys->lut_path && strcmp(filepath, sys->lut_path) == 0)
        return; // same LUT

    char *lut_file = NULL;
    FILE *fs = NULL;

    free(sys->lut_path);
    sys->lut_path = strdup(filepath);

    fs = vlc_fopen(filepath, "rb");
    if (!fs)
        goto error;
    int ret = fseek(fs, 0, SEEK_END);
    if (ret == -1)
        goto error;
    long length = ftell(fs);
    if (length < 0)
        goto error;
    rewind(fs);

    lut_file = vlc_alloc(length, sizeof(*lut_file));
    if (!lut_file)
        goto error;
    ret = fread(lut_file, length, 1, fs);
    if (ret != 1)
        goto error;
    sys->lut = pl_lut_parse_cube(sys->pl->log, lut_file, length);
    if (!sys->lut)
        goto error;

    fclose(fs);
    free(lut_file);
    return;

error:
    free(lut_file);
    if (fs)
        fclose(fs);
    return;
}

static void LoadUserShader(vout_display_sys_t *sys, const char *filepath)
{
    if (!filepath || !*filepath) {
        pl_mpv_user_shader_destroy(&sys->hook);
        return;
    }

    if (sys->hook_path && strcmp(filepath, sys->hook_path) == 0)
        return; // same shader

    char *shader_str = NULL;
    FILE *fs = NULL;

    free(sys->hook_path);
    sys->hook_path = strdup(filepath);

    fs = vlc_fopen(filepath, "rb");
    int ret = fseek(fs, 0, SEEK_END);
    if (ret == -1)
        goto error;
    long length = ftell(fs);
    if (length < 0)
        goto error;
    rewind(fs);

    shader_str = vlc_alloc(length, sizeof(*shader_str));
    if (!shader_str)
        goto error;
    ret = fread(shader_str, length, 1, fs);
    if (ret != 1)
        goto error;
    sys->hook = pl_mpv_user_shader_parse(sys->pl->gpu, shader_str, length);
    if (!sys->hook)
        goto error;

    fclose(fs);
    free(shader_str);
    return;

error:
    free(shader_str);
    if (fs)
        fclose(fs);
    return;
}

// Options

#define PROVIDER_TEXT N_("GPU instance provider")
#define PROVIDER_LONGTEXT N_( \
    "Extension which provides the GPU instance to use.")

vlc_module_begin ()
    set_shortname ("libplacebo")
    set_description (N_("libplacebo video output"))
    set_subcategory (SUBCAT_VIDEO_VOUT)
    set_callback_display(Open, 0)
    add_shortcut ("libplacebo", "pl")
    add_module ("pl-gpu", "libplacebo gpu", "any", PROVIDER_TEXT, PROVIDER_LONGTEXT)

    set_section("Custom shaders", NULL)
    add_loadfile("pl-user-shader", NULL, USER_SHADER_FILE_TEXT, USER_SHADER_FILE_LONGTEXT)

    set_section("Scaling", NULL)
    add_integer("pl-upscaler-preset", SCALE_BUILTIN,
            UPSCALER_PRESET_TEXT, SCALER_PRESET_LONGTEXT)
            change_integer_list(scale_values, scale_text)
    add_integer("pl-downscaler-preset", SCALE_BUILTIN,
            DOWNSCALER_PRESET_TEXT, SCALER_PRESET_LONGTEXT)
            change_integer_list(scale_values, scale_text)
    add_integer_with_range("pl-lut-entries", 64, 16, 256,
            LUT_ENTRIES_TEXT, LUT_ENTRIES_LONGTEXT)
    add_float_with_range("pl-antiringing", 0.0,
            0.0, 1.0, ANTIRING_TEXT, ANTIRING_LONGTEXT)
    add_bool("pl-sigmoid", !!pl_render_default_params.sigmoid_params,
            SIGMOID_TEXT, SIGMOID_LONGTEXT)
    add_float_with_range("pl-sigmoid-center", pl_sigmoid_default_params.center,
            0., 1., SIGMOID_CENTER_TEXT, SIGMOID_CENTER_LONGTEXT)
    add_float_with_range("pl-sigmoid-slope", pl_sigmoid_default_params.slope,
            1., 20., SIGMOID_SLOPE_TEXT, SIGMOID_SLOPE_LONGTEXT)

    set_section("Debanding", NULL)
    add_bool("pl-debanding", false, DEBAND_TEXT, DEBAND_LONGTEXT)
    add_integer("pl-iterations", pl_deband_default_params.iterations,
            DEBAND_ITER_TEXT, DEBAND_ITER_LONGTEXT)
    add_float("pl-threshold", pl_deband_default_params.threshold,
            DEBAND_THRESH_TEXT, DEBAND_THRESH_LONGTEXT)
    add_float("pl-radius", pl_deband_default_params.radius,
            DEBAND_RADIUS_TEXT, DEBAND_RADIUS_LONGTEXT)
    add_float("pl-grain", pl_deband_default_params.grain,
            DEBAND_GRAIN_TEXT, DEBAND_GRAIN_LONGTEXT)

    set_section("Colorspace conversion", NULL)
#ifdef __linux__
    add_integer("pl-output-hint", OUTPUT_AUTO, OUTPUT_HINT_TEXT, OUTPUT_HINT_LONGTEXT)
#else
    add_integer("pl-output-hint", OUTPUT_SDR, OUTPUT_HINT_TEXT, OUTPUT_HINT_LONGTEXT)
#endif
            change_integer_list(output_values, output_text)
    add_placebo_color_map_opts("pl")
    add_integer("pl-target-prim", PL_COLOR_PRIM_UNKNOWN, PRIM_TEXT, PRIM_LONGTEXT)
            change_integer_list(prim_values, prim_text)
    add_integer("pl-target-trc", PL_COLOR_TRC_UNKNOWN, TRC_TEXT, TRC_LONGTEXT)
            change_integer_list(trc_values, trc_text)

    add_loadfile("pl-lut-file", NULL, LUT_FILE_TEXT, LUT_FILE_LONGTEXT)
    add_integer("pl-lut-mode", LUT_DISABLED, LUT_MODE_TEXT, LUT_MODE_LONGTEXT)
            change_integer_list(lut_mode_values, lut_mode_text)

    // TODO: support for ICC profiles

    add_float_with_range("pl-peak-period", pl_peak_detect_default_params.smoothing_period,
            0., 1000., PEAK_PERIOD_TEXT, PEAK_PERIOD_LONGTEXT)
    add_float("pl-scene-threshold-low", pl_peak_detect_default_params.scene_threshold_low,
            SCENE_THRESHOLD_LOW_TEXT, SCENE_THRESHOLD_LOW_LONGTEXT)
    add_float("pl-scene-threshold-high", pl_peak_detect_default_params.scene_threshold_high,
            SCENE_THRESHOLD_HIGH_TEXT, SCENE_THRESHOLD_HIGH_LONGTEXT)

#if PL_API_VER >= 285
    add_float_with_range("pl-contrast-recovery", pl_color_map_default_params.contrast_recovery,
            0., 3., CONTRAST_RECOVERY_TEXT, CONTRAST_RECOVERY_LONGTEXT)
    add_float_with_range("pl-contrast-smoothness", pl_color_map_default_params.contrast_smoothness,
            0., 10., CONTRAST_SMOOTHNESS_TEXT, CONTRAST_SMOOTHNESS_LONGTEXT)
#endif

    set_section("Dithering", NULL)
    add_integer("pl-dither", -1,
            DITHER_TEXT, DITHER_LONGTEXT)
            change_integer_list(dither_values, dither_text)
    add_integer_with_range("pl-dither-size", pl_dither_default_params.lut_size,
            1, 8, DITHER_SIZE_TEXT, DITHER_SIZE_LONGTEXT)
    add_bool("pl-temporal-dither", pl_dither_default_params.temporal,
            TEMPORAL_DITHER_TEXT, TEMPORAL_DITHER_LONGTEXT)
    add_integer_with_range("pl-dither-depth", 0,
            0, 16, DITHER_DEPTH_TEXT, DITHER_DEPTH_LONGTEXT)

    set_section("Custom upscaler (when preset = custom)", NULL)
    add_integer("pl-upscaler-kernel", FILTER_BOX,
            KERNEL_TEXT, KERNEL_LONGTEXT)
            change_integer_list(filter_values, filter_text)
    add_integer("pl-upscaler-window", FILTER_NONE,
            WINDOW_TEXT, WINDOW_LONGTEXT)
            change_integer_list(filter_values, filter_text)
    add_bool("pl-upscaler-polar", false, POLAR_TEXT, POLAR_LONGTEXT)
    add_float_with_range("pl-upscaler-clamp", 0.0,
            0.0, 1.0, CLAMP_TEXT, CLAMP_LONGTEXT)
    add_float_with_range("pl-upscaler-blur", 1.0,
            0.0, 100.0, BLUR_TEXT, BLUR_LONGTEXT)
    add_float_with_range("pl-upscaler-taper", 0.0,
            0.0, 10.0, TAPER_TEXT, TAPER_LONGTEXT)

    set_section("Custom downscaler (when preset = custom)", NULL)
    add_integer("pl-downscaler-kernel", FILTER_BOX,
            KERNEL_TEXT, KERNEL_LONGTEXT)
            change_integer_list(filter_values, filter_text)
    add_integer("pl-downscaler-window", FILTER_NONE,
            WINDOW_TEXT, WINDOW_LONGTEXT)
            change_integer_list(filter_values, filter_text)
    add_bool("pl-downscaler-polar", false, POLAR_TEXT, POLAR_LONGTEXT)
    add_float_with_range("pl-downscaler-clamp", 0.0,
            0.0, 1.0, CLAMP_TEXT, CLAMP_LONGTEXT)
    add_float_with_range("pl-downscaler-blur", 1.0,
            0.0, 100.0, BLUR_TEXT, BLUR_LONGTEXT)
    add_float_with_range("pl-downscaler-taper", 0.0,
            0.0, 10.0, TAPER_TEXT, TAPER_LONGTEXT)

    set_section("Performance tweaks / debugging", NULL)
    add_bool("pl-skip-aa", false, SKIP_AA_TEXT, SKIP_AA_LONGTEXT)
    add_float_with_range("pl-polar-cutoff", 0.001,
            0., 1., POLAR_CUTOFF_TEXT, POLAR_CUTOFF_LONGTEXT)
    add_bool("pl-overlay-direct", false, OVERLAY_DIRECT_TEXT, OVERLAY_DIRECT_LONGTEXT)
    add_bool("pl-disable-linear", false, DISABLE_LINEAR_TEXT, DISABLE_LINEAR_LONGTEXT)
    add_bool("pl-force-general", false, FORCE_GENERAL_TEXT, FORCE_GENERAL_LONGTEXT)
    add_bool("pl-delayed-peak", false, DELAYED_PEAK_TEXT, DELAYED_PEAK_LONGTEXT)

vlc_module_end ()

// Update the renderer settings based on the current configuration.
//
// XXX: This could be called every time the parameters change, but currently
// VLC does not allow that - so we're stuck with doing it once on Open().
// Should be changed as soon as it's possible!
static void UpdateParams(vout_display_t *vd)
{
    vout_display_sys_t *sys = vd->sys;
    vlc_placebo_ColorMapParams(VLC_OBJECT(vd), "pl", &sys->color_map);

    sys->deband = pl_deband_default_params;
    sys->deband.iterations = var_InheritInteger(vd, "pl-iterations");
    sys->deband.threshold = var_InheritFloat(vd, "pl-threshold");
    sys->deband.radius = var_InheritFloat(vd, "pl-radius");
    sys->deband.grain = var_InheritFloat(vd, "pl-grain");
    bool use_deband = sys->deband.iterations > 0 || sys->deband.grain > 0;
    use_deband &= var_InheritBool(vd, "pl-debanding");

    sys->sigmoid = pl_sigmoid_default_params;
    sys->sigmoid.center = var_InheritFloat(vd, "pl-sigmoid-center");
    sys->sigmoid.slope = var_InheritFloat(vd, "pl-sigmoid-slope");
    bool use_sigmoid = var_InheritBool(vd, "pl-sigmoid");

    sys->dither = pl_dither_default_params;
    int method = var_InheritInteger(vd, "pl-dither");
    bool use_dither = method >= 0;
    sys->dither.method = use_dither ? method : 0;
    sys->dither.lut_size = var_InheritInteger(vd, "pl-dither-size");
    sys->dither.temporal = var_InheritBool(vd, "pl-temporal-dither");

    sys->params = pl_render_default_params;
    sys->params.deband_params = use_deband ? &sys->deband : NULL;
    sys->params.sigmoid_params = use_sigmoid ? &sys->sigmoid : NULL;
    sys->params.color_map_params = &sys->color_map;
    sys->params.dither_params = use_dither ? &sys->dither : NULL;
    sys->params.lut_entries = var_InheritInteger(vd, "pl-lut-entries");
    sys->params.antiringing_strength = var_InheritFloat(vd, "pl-antiringing");
    sys->params.skip_anti_aliasing = var_InheritBool(vd, "pl-skip-aa");
    sys->params.polar_cutoff = var_InheritFloat(vd, "pl-polar-cutoff");
    sys->params.disable_linear_scaling = var_InheritBool(vd, "pl-disable-linear");
    sys->params.disable_builtin_scalers = var_InheritBool(vd, "pl-force-general");

    sys->peak_detect.smoothing_period = var_InheritFloat(vd, "pl-peak-period");
    sys->peak_detect.scene_threshold_low = var_InheritFloat(vd, "pl-scene-threshold-low");
    sys->peak_detect.scene_threshold_high = var_InheritFloat(vd, "pl-scene-threshold-high");
#if PL_API_VER >= 254
    sys->peak_detect.allow_delayed = var_InheritBool(vd, "pl-delayed-peak");
#else
    sys->params.allow_delayed_peak_detect = var_InheritBool(vd, "pl-delayed-peak");
#endif
    if (sys->peak_detect.smoothing_period > 0.0)
        sys->params.peak_detect_params = &sys->peak_detect;

#if PL_API_VER >= 285
    sys->color_map.contrast_recovery = var_InheritFloat(vd, "pl-contrast-recovery");
    sys->color_map.contrast_smoothness = var_InheritFloat(vd, "pl-contrast-smoothness");
#endif

    int preset = var_InheritInteger(vd, "pl-upscaler-preset");
    sys->params.upscaler = scale_config[preset];
    if (preset == SCALE_CUSTOM) {
        sys->params.upscaler = &sys->upscaler;
        sys->upscaler = (struct pl_filter_config) {
            .kernel = filter_fun[var_InheritInteger(vd, "pl-upscaler-kernel")],
            .window = filter_fun[var_InheritInteger(vd, "pl-upscaler-window")],
            .clamp  = var_InheritFloat(vd, "pl-upscaler-clamp"),
            .blur   = var_InheritFloat(vd, "pl-upscaler-blur"),
            .taper  = var_InheritFloat(vd, "pl-upscaler-taper"),
            .polar  = var_InheritBool(vd, "pl-upscaler-polar"),
        };

        if (!sys->upscaler.kernel) {
            msg_Err(vd, "Tried specifying a custom upscaler with no kernel!");
            sys->params.upscaler = NULL;
        }
    };

    preset = var_InheritInteger(vd, "pl-downscaler-preset");
    sys->params.downscaler = scale_config[preset];
    if (preset == SCALE_CUSTOM) {
        sys->params.downscaler = &sys->downscaler;
        sys->downscaler = (struct pl_filter_config) {
            .kernel = filter_fun[var_InheritInteger(vd, "pl-downscaler-kernel")],
            .window = filter_fun[var_InheritInteger(vd, "pl-downscaler-window")],
            .clamp  = var_InheritFloat(vd, "pl-downscaler-clamp"),
            .blur   = var_InheritFloat(vd, "pl-downscaler-blur"),
            .taper  = var_InheritFloat(vd, "pl-downscaler-taper"),
            .polar  = var_InheritBool(vd, "pl-downscaler-polar"),
        };

        if (!sys->downscaler.kernel) {
            msg_Err(vd, "Tried specifying a custom downscaler with no kernel!");
            sys->params.downscaler = NULL;
        }
    };

    sys->dither_depth = var_InheritInteger(vd, "pl-dither-depth");
    sys->target = (struct pl_color_space) {
        .primaries = var_InheritInteger(vd, "pl-target-prim"),
        .transfer = var_InheritInteger(vd, "pl-target-trc"),
    };

    sys->lut_mode = var_InheritInteger(vd, "pl-lut-mode");
    char *lut_file = var_InheritString(vd, "pl-lut-file");
    LoadCustomLUT(sys, lut_file);
    free(lut_file);
    if (sys->lut) {
        sys->params.lut = sys->lut;
        switch (sys->lut_mode) {
        case LUT_NATIVE:     sys->params.lut_type = PL_LUT_NATIVE; break;
        case LUT_LINEAR:     sys->params.lut_type = PL_LUT_NORMALIZED; break;
        case LUT_CONVERSION: sys->params.lut_type = PL_LUT_CONVERSION; break;
        default:
            sys->params.lut = NULL; // the others need to be applied elsewhere
            break;
        }
    }

    char *shader_file = var_InheritString(vd, "pl-user-shader");
    LoadUserShader(sys, shader_file);
    free(shader_file);
    if (sys->hook) {
        sys->params.hooks = &sys->hook;
        sys->params.num_hooks = 1;
    } else {
        sys->params.num_hooks = 0;
    }
}
