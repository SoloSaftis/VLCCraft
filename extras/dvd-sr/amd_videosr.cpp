// SPDX-License-Identifier: LGPL-2.1-or-later
// Optional Linux AMF VideoSR 1.0 luma bridge for 8-bit (NV12) and 10-bit
// (P010) luma of any even size. One serial caller per handle.
// Build with -fPIC -shared -fvisibility=hidden -Wl,-rpath,'$ORIGIN' -ldl.
#include <AMF/core/Factory.h>
#include <AMF/components/HQScaler.h>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <memory>
#include <thread>
#include <vector>

using namespace amf;
using namespace std::chrono;
#define VSR_EXPORT extern "C" __attribute__((visibility("default")))

namespace {
struct Scaler {
    void *runtime = nullptr;
    AMFContextPtr context;
    AMFComponentPtr component;
    int width, height;
    // 8-bit: bytes. 10-bit: 16-bit samples shifted left by `shift` to reach
    // the P010 layout (6 for low-aligned 10-bit planes, 0 for P010).
    bool deep = false;
    int shift = 0;
    bool failed = false;

    ~Scaler()
    {
        if (component) {
            component->Terminate();
            component = nullptr;
        }
        if (context) {
            context->Terminate();
            context = nullptr;
        }
        if (runtime)
            dlclose(runtime);
    }

    AMF_SURFACE_FORMAT format() const { return deep ? AMF_SURFACE_P010 : AMF_SURFACE_NV12; }

    bool start(int w, int h)
    {
        width = w;
        height = h;
        // Search the shared object's RUNPATH and system loader paths. Never
        // interpret media metadata, a URL or a command line as a library path.
        runtime = dlopen("libamfrt64.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!runtime)
            return false;
        auto init = reinterpret_cast<AMFInit_Fn>(dlsym(runtime, AMF_INIT_FUNCTION_NAME));
        AMFFactory *factory = nullptr;
        if (!init || init(AMF_FULL_VERSION, &factory) != AMF_OK || !factory ||
            factory->CreateContext(&context) != AMF_OK || !context)
            return false;

        AMFContext1Ptr vk(context);
        constexpr auto algorithm = AMF_HQ_SCALER_ALGORITHM_VIDEOSR1_0;
        amf_int64 actual = -1, engine = -1;
        return vk && vk->InitVulkan(nullptr) == AMF_OK &&
            factory->CreateComponent(context, AMFHQScaler, &component) == AMF_OK &&
            component &&
            component->SetProperty(AMF_HQ_SCALER_ENGINE_TYPE, AMF_MEMORY_VULKAN) == AMF_OK &&
            component->SetProperty(AMF_HQ_SCALER_ALGORITHM, algorithm) == AMF_OK &&
            // VideoSR 1.0 uses RCAS attenuation. Larger values soften
            // overshoot on fine horizontal strokes and high contrast edges.
            component->SetProperty(AMF_HQ_SCALER_SHARPNESS, 2.0) == AMF_OK &&
            component->SetProperty(AMF_HQ_SCALER_OUTPUT_SIZE, AMFConstructSize(w*2, h*2)) == AMF_OK &&
            component->Init(format(), w, h) == AMF_OK &&
            component->GetProperty(AMF_HQ_SCALER_ALGORITHM, &actual) == AMF_OK &&
            component->GetProperty(AMF_HQ_SCALER_ENGINE_TYPE, &engine) == AMF_OK &&
            actual == algorithm && engine == AMF_MEMORY_VULKAN;
    }

    bool scale(const unsigned char *src, int pitch, unsigned char *dst, int stride)
    {
        const int bpp = deep ? 2 : 1;
        AMFSurfacePtr input;
        if (context->AllocSurface(AMF_MEMORY_HOST, format(), width, height, &input) != AMF_OK || !input)
            return false;
        for (int p = 0; p < 2; ++p) {
            auto plane = input->GetPlaneAt(p);
            if (!plane || !plane->GetNative() || plane->GetHPitch() < width * bpp ||
                plane->GetHeight() < (height >> p))
                return false;
            auto base = static_cast<unsigned char *>(plane->GetNative());
            for (int y = 0; y < (height >> p); ++y) {
                auto row = base + size_t(y) * plane->GetHPitch();
                if (!deep) {
                    if (p)
                        std::memset(row, 128, width);
                    else
                        std::memcpy(row, src + size_t(y) * pitch, width);
                    continue;
                }
                auto out = reinterpret_cast<uint16_t *>(row);
                auto in = reinterpret_cast<const uint16_t *>(src + size_t(y) * pitch);
                for (int x = 0; x < width; ++x)
                    out[x] = p ? uint16_t(0x8000) : uint16_t(in[x] << shift);
            }
        }
        if (input->Convert(AMF_MEMORY_VULKAN) != AMF_OK ||
            component->SubmitInput(input) != AMF_OK)
            return false;

        AMFDataPtr data;
        const auto deadline = steady_clock::now() + milliseconds(500);
        unsigned retries = 0;
        do {
            auto status = component->QueryOutput(&data);
            if (status == AMF_OK && data)
                break;
            if (status != AMF_REPEAT && status != AMF_OK)
                return false;
            // Avoid a full 200 us delay on the common short wait, then
            // back off if the GPU is busy. Never busy-spin.
            std::this_thread::sleep_for(microseconds(++retries <= 8 ? 40 : 200));
        } while (steady_clock::now() < deadline);
        if (!data)
            return false;

        AMFSurfacePtr output(data);
        if (!output || output->GetFormat() != format() ||
            output->Convert(AMF_MEMORY_HOST) != AMF_OK)
            return false;
        auto plane = output->GetPlaneAt(0);
        if (!plane || !plane->GetNative() || plane->GetWidth() != 2*width ||
            plane->GetHeight() != 2*height || plane->GetHPitch() < 2*width*bpp)
            return false;
        auto base = static_cast<const unsigned char *>(plane->GetNative());
        for (int y = 0; y < 2*height; ++y) {
            auto row = base + size_t(y) * plane->GetHPitch();
            if (!deep) {
                std::memcpy(dst + size_t(y) * stride, row, 2*width);
                continue;
            }
            auto in = reinterpret_cast<const uint16_t *>(row);
            auto out = reinterpret_cast<uint16_t *>(dst + size_t(y) * stride);
            for (int x = 0; x < 2*width; ++x)
                out[x] = uint16_t(in[x] >> shift);
        }
        return true;
    }
};
} // namespace

static void *create(int width, int height, bool deep, int shift) noexcept
{
    // The output is twice the source size; Vulkan images stop at 16384.
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192 ||
        ((width | height) & 1) || shift < 0 || shift > 6)
        return nullptr;
    try {
        auto scaler = std::make_unique<Scaler>();
        scaler->deep = deep;
        scaler->shift = shift;
        return scaler->start(width, height) ? scaler.release() : nullptr;
    } catch (...) { return nullptr; }
}

VSR_EXPORT void *vsr_create(int width, int height) noexcept
{
    return create(width, height, false, 0);
}

// 10-bit luma in 16-bit samples; pitches are in bytes.
VSR_EXPORT void *vsr_create16(int width, int height, int shift) noexcept
{
    return create(width, height, true, shift);
}

VSR_EXPORT int vsr_scale(void *handle, const unsigned char *y, int pitch,
                         unsigned char *out, int outpitch) noexcept
{
    auto scaler = static_cast<Scaler *>(handle);
    const int bpp = scaler && scaler->deep ? 2 : 1;
    if (!scaler || scaler->failed || !y || !out || pitch < scaler->width * bpp ||
        outpitch < 2*scaler->width * bpp)
        return 1;
    // Never reuse a component after timeout: a delayed frame might surface
    // during the next call and would belong to a different picture.
    scaler->failed = true;
    try {
        if (scaler->scale(y, pitch, out, outpitch)) {
            scaler->failed = false;
            return 0;
        }
    } catch (...) {}
    return 1;
}

VSR_EXPORT void vsr_destroy(void *handle) noexcept
{
    delete static_cast<Scaler *>(handle);
}

// Upscale a frame with a dark left and a bright right half and check that
// the halves stay apart, for 8-bit and, when `deep`, 10-bit luma.
static int probe(int w, int h, bool deep) noexcept
{
    try {
        const int bpp = deep ? 2 : 1;
        std::vector<unsigned char> src(size_t(w)*h*bpp), dst(size_t(4)*w*h*bpp);
        for (int i = 0; i < h; ++i)
            for (int x = 0; x < w; ++x) {
                const int v = x < w/2 ? 32 : 208;
                if (deep)
                    reinterpret_cast<uint16_t *>(src.data())[size_t(i)*w + x] = uint16_t(v << 2);
                else
                    src[size_t(i)*w + x] = (unsigned char)v;
            }
        auto handle = deep ? vsr_create16(w, h, 6) : vsr_create(w, h);
        if (!handle)
            return 1;
        int result = vsr_scale(handle, src.data(), w*bpp, dst.data(), 2*w*bpp);
        vsr_destroy(handle);
        auto at = [&](size_t i) { return deep ? reinterpret_cast<uint16_t *>(dst.data())[i] >> 2 : dst[i]; };
        const size_t row = size_t(h) * 2*w;
        return result || at(row + w/2) > 64 || at(row + 3*w/2) < 176;
    } catch (...) { return 1; }
}

VSR_EXPORT int vsr_probe() noexcept
{
    return probe(720, 576, false);
}

// Bit 0: 8-bit DVD size, bit 1: 8-bit 1080p, bit 2: 10-bit 1080p. 0 = all work.
VSR_EXPORT int vsr_probe_all() noexcept
{
    return probe(720, 576, false) | probe(1920, 1080, false) << 1 | probe(1920, 1080, true) << 2;
}
