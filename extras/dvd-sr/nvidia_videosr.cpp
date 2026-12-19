// SPDX-License-Identifier: LGPL-2.1-or-later
// Optional NVIDIA Linux VFX SDK bridge. The renderer retains the source chroma.
#include <nvCVImage.h>
#include <nvVideoEffects.h>
#include <nvVFXVideoSuperRes.h>
#include <cstdint>
#include <memory>
#include <vector>
#include <cstring>

#define EXPORT extern "C" __attribute__((visibility("default")))
namespace {
struct Effect {
    NvCVImage input{}, output{};
    NvVFX_Handle handle = nullptr;
    int width, height;
    ~Effect() {
        if (handle) NvVFX_DestroyEffect(handle);
    }
    bool init(int w, int h) {
        width = w;
        height = h;
        // Use pinned RGBA for synchronous CPU transfers. No planar host input.
        return !NvVFX_CreateEffect(NVVFX_FX_SUPER_RES, &handle) && handle &&
            !NvVFX_SetU32(handle, NVVFX_QUALITY_LEVEL, 3) &&
            !NvVFX_SetF32(handle, NVVFX_STRENGTH, 1.0f) &&
            !NvVFX_SetU32(handle, NVVFX_IMAGE_ENCODING_MODE, NVVFX_IMAGE_ENCODING_RGB8) &&
            !NvCVImage_Alloc(&input, w, h, NVCV_RGBA, NVCV_U8, NVCV_CHUNKY, NVCV_CPU_PINNED, 0) &&
            !NvCVImage_Alloc(&output, 2*w, 2*h, NVCV_RGBA, NVCV_U8, NVCV_CHUNKY, NVCV_CPU_PINNED, 0) &&
            !NvVFX_SetImage(handle, NVVFX_INPUT_IMAGE, &input) &&
            !NvVFX_SetImage(handle, NVVFX_OUTPUT_IMAGE, &output) &&
            !NvVFX_Load(handle);
    }
};
}

EXPORT void *vsr_create(int w, int h) noexcept {
    if (w <= 0 || h <= 0 || w > 1280 || h > 1280 || (w > 720 && h > 720) || ((w|h)&1))
        return nullptr;
    try {
        auto e = std::make_unique<Effect>();
        return e->init(w, h) ? e.release() : nullptr;
    } catch (...) { return nullptr; }
}
EXPORT void vsr_destroy(void *p) noexcept { delete static_cast<Effect *>(p); }

EXPORT int vsr_scale(void *p, const uint8_t *src, int pitch, uint8_t *dst, int stride) noexcept {
    auto e = static_cast<Effect *>(p);
    if (!e || !src || !dst || pitch < e->width || stride < 2*e->width) return 1;
    for (int y = 0; y < e->height; ++y) {
        auto row = static_cast<uint8_t *>(e->input.pixels) + y*e->input.pitch;
        for (int x = 0; x < e->width; ++x) {
            row[4*x] = row[4*x+1] = row[4*x+2] = src[size_t(y)*pitch+x];
            row[4*x+3] = 255;
        }
    }
    if (NvVFX_Run(e->handle, 0)) return 1;
    for (int y = 0; y < 2*e->height; ++y) {
        auto row = static_cast<const uint8_t *>(e->output.pixels) + y*e->output.pitch;
        for (int x = 0; x < 2*e->width; ++x)
            dst[size_t(y)*stride+x] = (54*row[4*x]+183*row[4*x+1]+19*row[4*x+2]+128)>>8;
    }
    return 0;
}
EXPORT int vsr_probe() noexcept {
    try {
        constexpr int w=720, h=576;
        std::vector<uint8_t> input(w*h, 48), output(4*w*h);
        for (int y=0; y<h; ++y) std::memset(input.data()+y*w+w/2, 192, w/2);
        void *p = vsr_create(w, h);
        if (!p) return 1;
        int result = vsr_scale(p, input.data(), w, output.data(), 2*w);
        vsr_destroy(p);
        return result || output[2*w*h+w/2] > 64 || output[2*w*h+3*w/2] < 176;
    } catch (...) { return 1; }
}
