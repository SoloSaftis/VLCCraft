// SPDX-License-Identifier: LGPL-2.1-or-later
// Compare libplacebo's rendered luma with a scalar implementation of the
// original seven convolutions, ReLU, 2x pixel shuffle and bilinear residual.
// Odd dimensions exercise workgroup tails and all four replicated edges.
#include <libplacebo/vulkan.h>
#include <libplacebo/renderer.h>
#include <libplacebo/log.h>
#include <math.h>
#include <stdint.h>
#include "liveaction.h"

// Widths below eight exercise a single tile spanning several channel groups.
// Non-aligned widths and odd heights test group boundaries and row tails.
#ifndef TEST_WIDTH
#define TEST_WIDTH 35
#endif
#ifndef TEST_HEIGHT
#define TEST_HEIGHT 21
#endif
enum { W = TEST_WIDTH, H = TEST_HEIGHT, N = W * H };
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

static int index_at(int x, int y)
{
    x = x < 0 ? 0 : x >= W ? W - 1 : x;
    y = y < 0 ? 0 : y >= H ? H - 1 : y;
    return y*W + x;
}

static void reference(bool quality, const uint8_t *input, double *expected)
{
    static const float balanced[7][580*4] = {
#include "../liveaction_weights.h"
    };
    static const float full[7][2312*4] = {
#include "../liveaction_quality.h"
    };
    const int width = quality ? 32 : 16;
    static double planes[2][32][N];
    for (int i=0; i<N; i++)
        planes[0][0][i] = input[i]/255.0;

    for (int layer=0; layer<7; layer++) {
        const float *weights = quality ? full[layer] : balanced[layer];
        const int channels = layer ? width : 1;
        const int outputs = layer == 6 ? 4 : width;
        for (int out=0; out<outputs; out++) {
            // convert.py interleaves four output channels at each tap.
            const float *coeff = weights + (out/4)*(9*channels+1)*4 + out%4;
            for (int y=0; y<H; y++) for (int x=0; x<W; x++) {
                double sum = coeff[0];
                for (int c=0; c<channels; c++) {
                    const double *src = planes[layer%2][c];
                    for (int dy=-1; dy<=1; dy++) for (int dx=-1; dx<=1; dx++) {
                        int tap = 3*(dy+1) + dx+1;
                        sum += src[index_at(x+dx,y+dy)] * coeff[4*(1+c+channels*tap)];
                    }
                }
                if (layer<6) {
                    planes[1-layer%2][out][y*W+x] = fmax(0.0,sum);
                    continue;
                }
                int dx = out%2 ? 1 : -1, dy = out/2 ? 1 : -1;
                double bilinear = (9*input[index_at(x,y)] + 3*input[index_at(x+dx,y)]
                    + 3*input[index_at(x,y+dy)] + input[index_at(x+dx,y+dy)])/(16.0*255);
                expected[(2*y+out/2)*(2*W)+2*x+out%2] = fmin(1.0,fmax(0.0,sum+bilinear));
            }
        }
    }
}

static void compare(pl_gpu gpu, pl_renderer renderer, bool quality)
{
    const struct pl_hook *hook = LoadLiveAction(gpu,quality);
    CHECK(hook);
    struct pl_frame img = {.num_planes=3,.repr=pl_color_repr_hdtv,.color=pl_color_space_bt709};
    img.repr.levels = PL_COLOR_LEVELS_FULL;
    struct pl_frame out = img;
    uint8_t luma[N], chroma[N];
    memset(chroma,128,N);
    uint32_t seed = 42;
    for (int i=0; i<N; i++) {
        seed = 1664525u*seed + 1013904223u;
        luma[i] = (seed>>26) + (i%W < 17 ? 32 : 160);
    }
    for (int c=0; c<3; c++) {
        img.planes[c] = (struct pl_plane){
            .components=1,.component_mapping={c},
            .texture=pl_tex_create(gpu,pl_tex_params(.w=W,.h=H,.format=pl_find_named_fmt(gpu,"r8"),
                .sampleable=true,.initial_data=c ? chroma : luma))};
        out.planes[c] = (struct pl_plane){
            .components=1,.component_mapping={c},
            .texture=pl_tex_create(gpu,pl_tex_params(.w=W*2,.h=H*2,.format=pl_find_named_fmt(gpu,"r32f"),
                .renderable=true,.host_readable=true,.storable=true))};
        CHECK(img.planes[c].texture && out.planes[c].texture);
    }
    struct pl_render_params params=pl_render_default_params;
    params.hooks=&hook;
    params.num_hooks=1;
    params.dither_params=NULL;
    CHECK(pl_render_image(renderer,&img,&out,&params));
    float actual[4*N];
    CHECK(pl_tex_download(gpu,pl_tex_transfer_params(.tex=out.planes[0].texture,.ptr=actual)));
    double expected[4*N];
    reference(quality,luma,expected);
    double peak=0, squared=0;
    for (int i=0; i<4*N; i++) {
        CHECK(isfinite(actual[i]));
        double delta = 255*(actual[i] - expected[i]);
        peak = fmax(peak,fabs(delta));
        squared += delta*delta;
    }
    double rms = sqrt(squared/(4*N));
    printf("%s: %d luma samples, peak %.5f, RMS %.5f (8-bit units)\n",
           quality ? "Quality" : "Balanced",4*N,peak,rms);
    CHECK(peak<1.5 && rms<0.6);
    pl_mpv_user_shader_destroy(&hook);
    for (int c=0; c<3; c++) {
        pl_tex_destroy(gpu,&img.planes[c].texture);
        pl_tex_destroy(gpu,&out.planes[c].texture);
    }
}

int main(void)
{
    pl_log log = pl_log_create(PL_API_VER,pl_log_params(.log_cb=pl_log_simple,.log_level=PL_LOG_WARN));
    pl_vulkan vk = pl_vulkan_create(log,pl_vulkan_params(.allow_software=true));
    CHECK(vk);
    pl_renderer renderer = pl_renderer_create(log,vk->gpu);
    CHECK(renderer);
    compare(vk->gpu,renderer,false);
    compare(vk->gpu,renderer,true);
    pl_renderer_destroy(&renderer);
    pl_vulkan_destroy(&vk);
    pl_log_destroy(&log);
}
