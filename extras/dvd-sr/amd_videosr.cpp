// SPDX-License-Identifier: LGPL-2.1-or-later
// Optional Linux AMF VideoSR 1.0 luma bridge. One serial caller per handle.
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
            component->Init(AMF_SURFACE_NV12, w, h) == AMF_OK &&
            component->GetProperty(AMF_HQ_SCALER_ALGORITHM, &actual) == AMF_OK &&
            component->GetProperty(AMF_HQ_SCALER_ENGINE_TYPE, &engine) == AMF_OK &&
            actual == algorithm && engine == AMF_MEMORY_VULKAN;
    }

    bool scale(const unsigned char *src, int pitch, unsigned char *dst, int stride)
    {
        AMFSurfacePtr input;
        if (context->AllocSurface(AMF_MEMORY_HOST, AMF_SURFACE_NV12,
                                  width, height, &input) != AMF_OK || !input)
            return false;
        for (int p = 0; p < 2; ++p) {
            auto plane = input->GetPlaneAt(p);
            if (!plane || !plane->GetNative() || plane->GetHPitch() < width ||
                plane->GetHeight() < (height >> p))
                return false;
            auto base = static_cast<unsigned char *>(plane->GetNative());
            if (plane->GetHPitch() == width && (p || pitch == width)) {
                const size_t bytes = size_t(width) * (height >> p);
                if (p)
                    std::memset(base, 128, bytes);
                else
                    std::memcpy(base, src, bytes);
                continue;
            }
            for (int y = 0; y < (height >> p); ++y) {
                auto row = base + size_t(y) * plane->GetHPitch();
                if (p)
                    std::memset(row, 128, width);
                else
                    std::memcpy(row, src + size_t(y) * pitch, width);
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
        if (!output || output->GetFormat() != AMF_SURFACE_NV12 ||
            output->Convert(AMF_MEMORY_HOST) != AMF_OK)
            return false;
        auto plane = output->GetPlaneAt(0);
        if (!plane || !plane->GetNative() || plane->GetWidth() != 2*width ||
            plane->GetHeight() != 2*height || plane->GetHPitch() < 2*width)
            return false;
        auto base = static_cast<const unsigned char *>(plane->GetNative());
        if (plane->GetHPitch() == stride && stride == 2*width) {
            std::memcpy(dst, base, size_t(stride) * 2*height);
            return true;
        }
        for (int y = 0; y < 2*height; ++y)
            std::memcpy(dst + size_t(y) * stride, base + size_t(y) * plane->GetHPitch(), 2*width);
        return true;
    }
};
} // namespace

VSR_EXPORT void *vsr_create(int width, int height) noexcept
{
    if (width <= 0 || height <= 0 || width > 1280 || height > 1280 || (width > 720 && height > 720) ||
        ((width | height) & 1))
        return nullptr;
    try {
        auto scaler = std::make_unique<Scaler>();
        return scaler->start(width, height) ? scaler.release() : nullptr;
    } catch (...) { return nullptr; }
}

VSR_EXPORT int vsr_scale(void *handle, const unsigned char *y, int pitch,
                         unsigned char *out, int outpitch) noexcept
{
    auto scaler = static_cast<Scaler *>(handle);
    if (!scaler || scaler->failed || !y || !out || pitch < scaler->width ||
        outpitch < 2*scaler->width)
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

VSR_EXPORT int vsr_probe() noexcept
{
    constexpr int w = 720, h = 576;
    try {
        std::vector<unsigned char> src(w*h, 32), dst(4*w*h);
        for (int i = 0; i < h; ++i)
            std::memset(src.data() + i*w + w/2, 208, w/2);
        auto handle = vsr_create(w, h);
        if (!handle)
            return 1;
        int result = vsr_scale(handle, src.data(), w, dst.data(), 2*w);
        vsr_destroy(handle);
        return result || dst[h*2*w + w/2] > 64 || dst[h*2*w + 3*w/2] < 176;
    } catch (...) { return 1; }
}
