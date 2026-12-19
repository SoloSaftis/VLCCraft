// SPDX-License-Identifier: LGPL-2.1-or-later
// Verified vendor bridges. The main build does not link any vendor SDK.
#include <dlfcn.h>
#include <limits.h>
#include <unistd.h>
#include <vlc_configuration.h>

struct vendor_scaler {
    void *library, *instance;
    int (*scale)(void *, const uint8_t *, int, uint8_t *, int);
    void (*destroy)(void *);
    uint8_t *pixels;
    unsigned width, height;
    int mode;
    pl_tex texture;
};

static void vendor_close(struct vendor_scaler *a)
{
    if (a->instance)
        a->destroy(a->instance);
    if (a->library)
        dlclose(a->library);
    free(a->pixels);
    *a = (struct vendor_scaler){ .texture = a->texture };
}

static bool vendor_open(struct vendor_scaler *a, unsigned w, unsigned h, int mode)
{
    const char *name = mode == 5 ? "videosr/libvlccraft_nvidia.so"
                                 : "videosr/libvlccraft_videosr.so";
    char *home = config_GetUserDir(VLC_HOME_DIR), *file = NULL;
    if (home) {
        const char *dir = mode == 5 ? "nvidia-videosr" : "videosr";
        if (asprintf(&file, "%s/.local/lib/vlccraft/%s/%s", home, dir,
                     strchr(name, '/') + 1) < 0)
            file = NULL;
        free(home);
    }
    if (!file || access(file, R_OK) != 0) {
        free(file);
        file = config_GetSysPath(VLC_PKG_LIBEXEC_DIR, name);
    }
    if (!file)
        return false;
    a->mode = mode;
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

static bool vendor_render(struct vendor_scaler *a, pl_gpu gpu, const struct pl_plane_data *source,
                       unsigned w, unsigned h, struct pl_frame *img, int mode)
{
    // Direct VA surfaces have no host luma. Never treat opaque storage as bytes.
    if (!source->pixels || source->pixel_stride != 1 || source->row_stride < w ||
        source->row_stride > INT_MAX || ((w | h) & 1))
        return false;
    if (a->instance && (a->mode != mode || a->width != w || a->height != h))
        vendor_close(a);
    if (!a->instance && !vendor_open(a, w, h, mode))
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
