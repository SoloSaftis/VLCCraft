// SPDX-License-Identifier: LGPL-2.1-or-later
// Standalone Linux AMF capability check. No runtime dependency in the player.
#include <AMF/core/Factory.h>
#include <AMF/components/HQScaler.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <thread>

using namespace amf;

#define CHECK(call) do { const AMF_RESULT result = (call); \
    if (result != AMF_OK) { std::fprintf(stderr, "%s failed (%d)\n", #call, int(result)); return 1; } \
} while (0)

static int test(AMFFactory *factory, AMFContext *context, int algorithm)
{
    constexpr int w = 720, h = 576;
    AMFComponentPtr scaler;
    CHECK(factory->CreateComponent(context, AMFHQScaler, &scaler));
    struct Cleanup {
        AMFComponent *component;
        ~Cleanup() { component->Terminate(); }
    } cleanup{scaler};
    CHECK(scaler->SetProperty(AMF_HQ_SCALER_ENGINE_TYPE, AMF_MEMORY_VULKAN));
    CHECK(scaler->SetProperty(AMF_HQ_SCALER_ALGORITHM, algorithm));
    CHECK(scaler->SetProperty(AMF_HQ_SCALER_OUTPUT_SIZE, AMFConstructSize(w*2, h*2)));
    CHECK(scaler->Init(AMF_SURFACE_NV12, w, h));
    amf_int64 actual = -1, engine = -1;
    CHECK(scaler->GetProperty(AMF_HQ_SCALER_ALGORITHM, &actual));
    CHECK(scaler->GetProperty(AMF_HQ_SCALER_ENGINE_TYPE, &engine));
    if (actual != algorithm || engine != AMF_MEMORY_VULKAN) {
        std::fprintf(stderr, "Unexpected algorithm or engine\n");
        return 1;
    }

    AMFSurfacePtr input;
    CHECK(context->AllocSurface(AMF_MEMORY_HOST, AMF_SURFACE_NV12, w, h, &input));
    // Asymmetric luma catches empty frames and horizontal flips.
    for (int p = 0; p < 2; ++p) {
        auto plane = input->GetPlaneAt(p);
        for (int y = 0; y < plane->GetHeight(); ++y) {
            auto row = static_cast<unsigned char *>(plane->GetNative()) + y*plane->GetHPitch();
            std::memset(row, p ? 128 : 32, w);
            if (!p) std::memset(row+w/2, 208, w/2);
        }
    }
    CHECK(input->Convert(AMF_MEMORY_VULKAN));
    CHECK(scaler->SubmitInput(input));
    AMFDataPtr data;
    for (int i = 0; i < 2000 && !data; ++i) {
        AMF_RESULT status = scaler->QueryOutput(&data);
        if (status != AMF_REPEAT) CHECK(status);
        if (!data) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (!data) { std::fprintf(stderr, "No output frame\n"); return 1; }
    AMFSurfacePtr output(data);
    if (!output || output->GetFormat() != AMF_SURFACE_NV12) {
        std::fprintf(stderr, "Expected NV12 output\n");
        return 1;
    }
    CHECK(output->Convert(AMF_MEMORY_HOST));
    auto plane = output->GetPlaneAt(0);
    if (plane->GetWidth() != 2*w || plane->GetHeight() != 2*h) {
        std::fprintf(stderr, "Unexpected output dimensions\n");
        return 1;
    }
    auto row = static_cast<unsigned char *>(plane->GetNative()) + h*plane->GetHPitch();
    if (row[w/2] > 64 || row[3*w/2] < 176) {
        std::fprintf(stderr, "Unexpected luma or orientation\n");
        return 1;
    }
    std::puts("AMF Vulkan VideoSR produced a verified 1440x1152 NV12 frame");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2 || (std::strcmp(argv[1],"1.0") && std::strcmp(argv[1],"1.1"))) {
        std::fprintf(stderr, "Usage: %s 1.0|1.1\n", argv[0]);
        return 2;
    }
    void *lib = dlopen(AMF_DLL_NAMEA, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { std::fprintf(stderr, "%s\n", dlerror()); return 3; }
    auto init = reinterpret_cast<AMFInit_Fn>(dlsym(lib, AMF_INIT_FUNCTION_NAME));
    if (!init) { std::fprintf(stderr, "%s\n", dlerror()); return 3; }
    AMFFactory *factory = nullptr;
    CHECK(init(AMF_FULL_VERSION, &factory));
    AMFContextPtr context;
    CHECK(factory->CreateContext(&context));
    AMFContext1Ptr vk(context);
    if (!vk) { std::fprintf(stderr, "No Vulkan context interface\n"); return 1; }
    CHECK(vk->InitVulkan(nullptr));
    int result = test(factory, context, argv[1][2] == '0'
        ? AMF_HQ_SCALER_ALGORITHM_VIDEOSR1_0 : AMF_HQ_SCALER_ALGORITHM_VIDEOSR1_1);
    CHECK(context->Terminate());
    return result;
}
