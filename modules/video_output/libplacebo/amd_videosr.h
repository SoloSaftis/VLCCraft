// SPDX-License-Identifier: LGPL-2.1-or-later
// Optional local AMF bridge. No AMD SDK dependency for the main build.
#include <dlfcn.h>
#include <limits.h>
#include <vlc_configuration.h>

struct amd_scaler {
    void *library, *instance;
    int (*scale)(void *, const uint8_t *, int, uint8_t *, int);
    void (*destroy)(void *);
    uint8_t *pixels;
    unsigned width, height;
    pl_tex texture;
};

static void amd_close(struct amd_scaler *a)
{
    if (a->instance)
        a->destroy(a->instance);
    if (a->library)
        dlclose(a->library);
    free(a->pixels);
    *a = (struct amd_scaler){ .texture = a->texture };
}

static bool amd_open(struct amd_scaler *a, unsigned w, unsigned h)
{
    char *home = config_GetUserDir(VLC_HOME_DIR), *file;
    if (!home)
        return false;
    int len = asprintf(&file, "%s/.local/lib/vlccraft/videosr/libvlccraft_videosr.so", home);
    free(home);
    if (len < 0)
        return false;
    a->library = dlopen(file, RTLD_NOW | RTLD_LOCAL);
    free(file);
    if (!a->library)
        return false;
    void *(*create)(int, int) = dlsym(a->library, "vsr_create");
    a->destroy = dlsym(a->library, "vsr_destroy");
    a->scale = dlsym(a->library, "vsr_scale");
    if (!create || !a->destroy || !a->scale)
        return false;
    a->width = w;
    a->height = h;
    a->pixels = vlc_alloc(4 * w, h);
    return a->pixels && (a->instance = create(w, h)) != NULL;
}

static bool amd_render(struct amd_scaler *a, pl_gpu gpu, const struct pl_plane_data *source,
                       unsigned w, unsigned h, struct pl_frame *img)
{
    // Direct VA surfaces have no host luma. Never treat opaque storage as bytes.
    if (!source->pixels || source->pixel_stride != 1 || source->row_stride < w ||
        source->row_stride > INT_MAX || ((w | h) & 1))
        return false;
    if (a->instance && (a->width != w || a->height != h))
        amd_close(a);
    if (!a->instance && !amd_open(a, w, h))
        return false;
    if (a->scale(a->instance, source->pixels, (int)source->row_stride, a->pixels, 2*w))
        return false;
    struct pl_plane_data data = {
        .type = PL_FMT_UNORM, .width = 2*w, .height = 2*h,
        .component_size = {8}, .component_map = {0},
        .pixels = a->pixels, .pixel_stride = 1, .row_stride = 2*w,
    };
    struct pl_plane luma = {0};
    if (!pl_upload_plane(gpu, &luma, &a->texture, &data))
        return false;
    img->planes[0] = luma;
    img->crop.x1 = 2*w;
    img->crop.y1 = 2*h;
    // Original chroma remains on the renderer. Its offsets are in luma pixels.
    for (int p = 1; p < img->num_planes; p++) {
        img->planes[p].shift_x *= 2;
        img->planes[p].shift_y *= 2;
    }
    return true;
}
