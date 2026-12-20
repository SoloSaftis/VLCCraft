// SPDX-License-Identifier: LGPL-2.1-or-later
// Doubles raw 8-bit luma frames with libplacebo, as the Linux player does:
// standard scaling or LiveActionSR Balanced or Quality. For picture-quality
// comparisons (compare-upscaler-quality.py); not part of playback.
//
//   upscale-luma-frames standard|balanced|quality <width> <height> <in.y> <out.y>
//
// <in.y> holds whole frames of width*height bytes (limited-range BT.709
// luma); <out.y> receives frames of twice the size.
#include <libplacebo/vulkan.h>
#include <libplacebo/renderer.h>
#include <libplacebo/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "liveaction.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed line %d\n", __LINE__); return 1; } } while(0)

int main(int argc, char **argv)
{
    if (argc != 6) {
        fprintf(stderr, "usage: %s standard|balanced|quality <width> <height> <in.y> <out.y>\n", argv[0]);
        return 2;
    }
    const bool standard = !strcmp(argv[1], "standard"), quality = !strcmp(argv[1], "quality");
    CHECK(standard || quality || !strcmp(argv[1], "balanced"));
    const int W = atoi(argv[2]), H = atoi(argv[3]);
    CHECK(W > 0 && H > 0 && W < 4096 && H < 4096);
    FILE *in = fopen(argv[4], "rb"), *out = fopen(argv[5], "wb");
    CHECK(in && out);

    pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb = pl_log_simple, .log_level = PL_LOG_WARN));
    pl_vulkan vk = pl_vulkan_create(log, pl_vulkan_params());
    CHECK(vk);
    pl_gpu gpu = vk->gpu;
    pl_renderer rr = pl_renderer_create(log, gpu);
    const struct pl_hook *hook = standard ? NULL : LoadLiveAction(gpu, quality);
    CHECK(rr && (standard || hook));
    pl_fmt r8 = pl_find_named_fmt(gpu, "r8");
    CHECK(r8);

    unsigned char *luma = malloc((size_t)W * H), *chroma = malloc((size_t)W * H);
    unsigned char *result = malloc((size_t)4 * W * H);
    CHECK(luma && chroma && result);
    memset(chroma, 128, (size_t)W * H);

    // Full-resolution neutral chroma: only luma differs between engines.
    struct pl_frame img = {.num_planes = 3, .repr = pl_color_repr_hdtv, .color = pl_color_space_bt709};
    struct pl_frame dst = {.num_planes = 3, .repr = pl_color_repr_hdtv, .color = pl_color_space_bt709};
    for (int c = 0; c < 3; c++) {
        img.planes[c] = (struct pl_plane){.components = 1, .component_mapping = {c},
            .texture = pl_tex_create(gpu, pl_tex_params(.w = W, .h = H, .format = r8,
                .sampleable = true, .host_writable = true, .initial_data = c ? chroma : NULL))};
        dst.planes[c] = (struct pl_plane){.components = 1, .component_mapping = {c},
            .texture = pl_tex_create(gpu, pl_tex_params(.w = 2*W, .h = 2*H, .format = r8,
                .renderable = true, .host_readable = true, .storable = true))};
        CHECK(img.planes[c].texture && dst.planes[c].texture);
    }
    struct pl_render_params params = pl_render_default_params;
    params.hooks = &hook;
    params.num_hooks = standard ? 0 : 1;

    int frames = 0;
    while (fread(luma, 1, (size_t)W * H, in) == (size_t)W * H) {
        CHECK(pl_tex_upload(gpu, pl_tex_transfer_params(.tex = img.planes[0].texture, .ptr = luma)));
        CHECK(pl_render_image(rr, &img, &dst, &params));
#if PL_API_VER >= 360
        CHECK(!(pl_renderer_get_errors(rr).errors & PL_RENDER_ERR_HOOKS));
#endif
        CHECK(pl_tex_download(gpu, pl_tex_transfer_params(.tex = dst.planes[0].texture, .ptr = result)));
        CHECK(fwrite(result, 1, (size_t)4 * W * H, out) == (size_t)4 * W * H);
        frames++;
    }
    CHECK(frames > 0);
    fprintf(stderr, "%s: %d frames %dx%d -> %dx%d\n", argv[1], frames, W, H, 2*W, 2*H);

    for (int c = 0; c < 3; c++) {
        pl_tex_destroy(gpu, &img.planes[c].texture);
        pl_tex_destroy(gpu, &dst.planes[c].texture);
    }
    if (hook)
        pl_mpv_user_shader_destroy(&hook);
    pl_renderer_destroy(&rr);
    pl_vulkan_destroy(&vk);
    pl_log_destroy(&log);
    free(luma); free(chroma); free(result);
    return fclose(out) || fclose(in);
}
