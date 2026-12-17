// SPDX-License-Identifier: LGPL-2.1-or-later
#include <libplacebo/vulkan.h>
#include <libplacebo/renderer.h>
#include <libplacebo/log.h>
#include <stdio.h>
#include <time.h>
#include "liveaction.h"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed line %d\n", __LINE__); return 1; } } while(0)
int main(int argc, char **argv)
{
    pl_log log = pl_log_create(PL_API_VER, pl_log_params(.log_cb=pl_log_simple,.log_level=PL_LOG_WARN));
    pl_vulkan vk = pl_vulkan_create(log, pl_vulkan_params(.allow_software=true));
    CHECK(vk);
    pl_gpu gpu = vk->gpu;
    pl_renderer rr = pl_renderer_create(log, gpu);
    const struct pl_hook *hook = LoadLiveAction(gpu,argc>1 && !strcmp(argv[1],"quality"));
    CHECK(hook && rr);
    // Pass an optional batch count for sustained tests after GPU clocks ramp.
    int W=35,H=21,batches=3;
    if (argc==5) {
        batches=atoi(argv[4]);
        CHECK(batches>0 && batches<=128);
    }
    if (argc==4 || argc==5) {
        W=atoi(argv[2]);
        H=atoi(argv[3]);
        CHECK(W>0 && H>0 && W<=1280 && H<=1280);
    }
    unsigned char *data=malloc(W*H), (*pixels)[16*W*H]=malloc(32*W*H);
    CHECK(data && pixels);
    struct pl_frame img = {.num_planes=3,.repr=pl_color_repr_hdtv,.color=pl_color_space_bt709};
    for (int c=0;c<3;c++) {
        for (int i=0;i<W*H;i++)
            data[i] = c ? 128 : i%W<17 ? 64 : 192;
        img.planes[c] = (struct pl_plane){
            .components=1,.component_mapping={c},
            .texture=pl_tex_create(gpu,pl_tex_params(.w=W,.h=H,.format=pl_find_named_fmt(gpu,"r8"),
                .sampleable=true,.initial_data=data))};
        CHECK(img.planes[c].texture);
    }
    struct pl_frame out = {.num_planes=1,.repr=pl_color_repr_rgb,.color=pl_color_space_bt709};
    out.planes[0] = (struct pl_plane){
        .components=4,.component_mapping={0,1,2,3},
        .texture=pl_tex_create(gpu,pl_tex_params(.w=W*2,.h=H*2,.format=pl_find_named_fmt(gpu,"rgba8"),
            .renderable=true,.host_readable=true,.storable=true))};
    CHECK(out.planes[0].texture);
    for (int i=0;i<2;i++) {
        struct pl_render_params params=pl_render_default_params;
        params.hooks=&hook;
        params.num_hooks=i;
        CHECK(pl_render_image(rr,&img,&out,&params));
        CHECK(pl_tex_download(gpu,pl_tex_transfer_params(.tex=out.planes[0].texture,.ptr=pixels[i])));
    }
    if (argc==4 || argc==5) {
        struct pl_render_params params=pl_render_default_params;
        params.hooks=&hook;
        params.num_hooks=1;
        for (int batch=0; batch<batches; batch++) {
            struct timespec a,b;
            clock_gettime(CLOCK_MONOTONIC,&a);
            for (int i=0;i<32;i++)
                CHECK(pl_render_image(rr,&img,&out,&params));
            pl_gpu_finish(gpu);
            clock_gettime(CLOCK_MONOTONIC,&b);
            printf("%s %dx%d %.3f ms/frame\n",argv[1],W,H,
                   (1e3*(b.tv_sec-a.tv_sec)+1e-6*(b.tv_nsec-a.tv_nsec))/32);
        }
    }
    int diff=0;
    for (int i=0;i<4*W*H;i++) {
        int y=pixels[1][i*4];
        int x=i%(2*W);
        CHECK((x>=12 || abs(y-56)<8) && (x<=54 || abs(y-205)<8));
        diff+=abs(y-pixels[0][i*4]);
    }
    printf("Luma difference from ordinary scaling %d\n",diff);
    CHECK(diff>50);
    free(data); free(pixels);
    pl_mpv_user_shader_destroy(&hook);
    for (int i=0;i<3;i++) pl_tex_destroy(gpu,&img.planes[i].texture);
    pl_tex_destroy(gpu,&out.planes[0].texture);
    pl_renderer_destroy(&rr);
    pl_vulkan_destroy(&vk);
    pl_log_destroy(&log);
}
