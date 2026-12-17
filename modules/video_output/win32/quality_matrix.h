// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl_d3d11.h>
#include <CL/cl_ext.h>
#include <wrl/client.h>
#include <d3d11_4.h>
#include <cstring>
#include <initializer_list>
#include <cstdio>

// Intel XMX implementation of the 32-channel network. All transfers between
// the D3D11 video renderer and OpenCL use private, shared GPU textures.
class QualityMatrix
{
  public:
    static constexpr unsigned depth = 8;

  private:
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    HMODULE library = nullptr;
#define SR_CL_FUNCTIONS(F)                                                                              \
    F(clGetPlatformIDs)                                                                                 \
    F(clGetDeviceInfo) F(clGetExtensionFunctionAddressForPlatform) F(clCreateContext)                   \
        F(clCreateCommandQueue) F(clCreateBuffer) F(clEnqueueFillBuffer) F(clCreateProgramWithSource)   \
            F(clBuildProgram) F(clGetProgramBuildInfo) F(clCreateKernel) F(clSetKernelArg)              \
                F(clEnqueueNDRangeKernel) F(clFinish) F(clReleaseMemObject) F(clReleaseKernel)          \
                    F(clReleaseProgram) F(clReleaseCommandQueue) F(clReleaseContext)
#define SR_CL_DECLARE(f) decltype(&::f) f = nullptr;
    SR_CL_FUNCTIONS(SR_CL_DECLARE)
#undef SR_CL_DECLARE
    clCreateFromD3D11Texture2DKHR_fn importTexture = nullptr;
    clEnqueueAcquireD3D11ObjectsKHR_fn acquire = nullptr;
    clEnqueueReleaseD3D11ObjectsKHR_fn release = nullptr;
    cl_context context = nullptr;
    cl_command_queue queue = nullptr;
    cl_program program = nullptr;
    cl_kernel pack = nullptr, first = nullptr, conv[5]{}, last = nullptr;
    cl_mem maps[2]{}, weights[7]{}, bias[7]{};
    Ptr<ID3D11Device> dedicated;
    Ptr<ID3D11Fence> fence;
    Ptr<ID3D11DeviceContext4> sender;
    UINT64 signaled = 0;
    struct Surface {
        UINT64 serial = 0;
        Ptr<ID3D11Texture2D> src, dst;
        cl_mem io[2]{};
        Ptr<ID3D11Texture2D> input, output;
        Ptr<ID3D11ShaderResourceView> view;
    } surfaces[depth];
    static constexpr unsigned band = 40;
    unsigned width = 0, height = 0;
    bool load()
    {
        library = LoadLibraryExW(L"OpenCL.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library)
            return false;
#define SR_CL_LOAD(f)                                                                                   \
    if (!(f = reinterpret_cast<decltype(f)>(GetProcAddress(library, #f))))                              \
        return false;
        SR_CL_FUNCTIONS(SR_CL_LOAD)
#undef SR_CL_LOAD
#undef SR_CL_FUNCTIONS
        return true;
    }

    int bind(cl_kernel kernel, std::initializer_list<cl_mem> args, cl_int layer = 0)
    {
        unsigned i = 0;
        for (cl_mem arg : args) {
            cl_int error = clSetKernelArg(kernel, i++, sizeof(arg), &arg);
            if (error != CL_SUCCESS)
                return error;
        }
        if (layer) {
            cl_int error = clSetKernelArg(kernel, i, sizeof(layer), &layer);
            if (error != CL_SUCCESS)
                return error;
        }
        return CL_SUCCESS;
    }

    int dispatch(cl_kernel kernel, size_t w, size_t h, size_t start = 0)
    {
        size_t offset[2] = {0, start};
        size_t global[2] = {w, h}, local[2] = {w % 64 == 0 ? 64u : 16u, 1};
        return clEnqueueNDRangeKernel(queue, kernel, 2, offset, global, local, 0, nullptr, nullptr);
    }

  public:
    QualityMatrix() = default;
    QualityMatrix(const QualityMatrix &) = delete;
    QualityMatrix &operator=(const QualityMatrix &) = delete;
    ~QualityMatrix()
    {
        if (queue)
            clFinish(queue);
        for (auto m : maps)
            if (m)
                clReleaseMemObject(m);
        for (auto &surface : surfaces)
            for (auto m : surface.io)
                if (m)
                    clReleaseMemObject(m);
        for (auto m : weights)
            if (m)
                clReleaseMemObject(m);
        for (auto m : bias)
            if (m)
                clReleaseMemObject(m);
        for (auto k : conv)
            if (k)
                clReleaseKernel(k);
        for (auto k : {pack, first, last})
            if (k)
                clReleaseKernel(k);
        if (program)
            clReleaseProgram(program);
        if (queue)
            clReleaseCommandQueue(queue);
        if (context)
            clReleaseContext(context);
        if (library)
            FreeLibrary(library);
    }
    char error[512]{};
    bool fail(int line, int code)
    {
        snprintf(error, sizeof(error), "line %d, status %d", line, code);
        return false;
    }
#define SR_CL_CHECK(expr)                                                                               \
    do {                                                                                                \
        int status_ = (expr);                                                                           \
        if (status_)                                                                                    \
            return fail(__LINE__, status_);                                                             \
    } while (0)
    bool initSurface(ID3D11Device *device, Surface &surface, DXGI_FORMAT format, unsigned w,
                     unsigned h, unsigned allocationWidth, unsigned allocationHeight)
    {
        cl_int status;
        D3D11_TEXTURE2D_DESC d{};
        d.Width = w;
        d.Height = h;
        d.Format = format;
        d.MipLevels = d.ArraySize = d.SampleDesc.Count = 1;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        d.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        SR_CL_CHECK(device->CreateTexture2D(&d, nullptr, &surface.input));
        d.Width = allocationWidth * 2;
        d.Height = allocationHeight * 2;
        d.Format = DXGI_FORMAT_R32_FLOAT;
        d.BindFlags |= D3D11_BIND_RENDER_TARGET;
        SR_CL_CHECK(device->CreateTexture2D(&d, nullptr, &surface.output));
        SR_CL_CHECK(device->CreateShaderResourceView(surface.output.Get(), nullptr, &surface.view));
        if (dedicated) {
            auto share = [&](ID3D11Texture2D *tex, Ptr<ID3D11Texture2D> &peer) {
                Ptr<IDXGIResource> resource;
                HANDLE handle = nullptr;
                return SUCCEEDED(tex->QueryInterface(IID_PPV_ARGS(&resource))) &&
                       SUCCEEDED(resource->GetSharedHandle(&handle)) &&
                       SUCCEEDED(dedicated->OpenSharedResource(handle, IID_PPV_ARGS(&peer)));
            };
            if (!share(surface.input.Get(), surface.src) || !share(surface.output.Get(), surface.dst))
                return fail(__LINE__, -1);
        }
        surface.io[0] = importTexture(context, CL_MEM_READ_ONLY, dedicated ? surface.src.Get() : surface.input.Get(), 0, &status);
        SR_CL_CHECK(status);
        surface.io[1] = importTexture(context, CL_MEM_WRITE_ONLY, dedicated ? surface.dst.Get() : surface.output.Get(), 0, &status);
        SR_CL_CHECK(status);
        return true;
    }

    bool enableQueue(ID3D11Device *device, const D3D11_TEXTURE2D_DESC &desc)
    {
        if (!dedicated) return false;
        for (unsigned i = 1; i < depth; ++i)
            if (!initSurface(device, surfaces[i], desc.Format, width, height, desc.Width, desc.Height))
                return false;
        return true;
    }

    bool init(ID3D11Device *device, DXGI_FORMAT format, unsigned w, unsigned h, unsigned allocationWidth,
              unsigned allocationHeight, const float model[7][2312 * 4], bool isolate = false)
    {
        width = w;
        height = h;
        if (!w || !h || w % 16 || h % 2 || w > 1280 || h > 1280 || w > allocationWidth ||
            h > allocationHeight || !load())
            return fail(__LINE__, -1);
        ID3D11Device *renderer = device;
        // The default OpenCL acquire waits for all commands on its D3D
        // device. Isolate it from unrelated presentation and decoder work.
        // Both devices use the same adapter. Signal the rendering device
        // after copying input and finish CL release before publishing output.
        if (isolate) {
            Ptr<IDXGIDevice> dxgi;
            Ptr<IDXGIAdapter> adapter;
            Ptr<ID3D11Device5> d5;
            Ptr<ID3D11DeviceContext> ctx;
            device->GetImmediateContext(&ctx);
            if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dxgi))) &&
                SUCCEEDED(dxgi->GetAdapter(&adapter)) &&
                SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&d5))) &&
                SUCCEEDED(ctx.As(&sender)) &&
                SUCCEEDED(d5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) &&
                SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr,
                    D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &dedicated, nullptr, nullptr)))
                device = dedicated.Get();
        }
        cl_platform_id platforms[16];
        cl_uint count;
        SR_CL_CHECK(clGetPlatformIDs(16, platforms, &count));
        cl_device_id gpu = nullptr;
        cl_platform_id platform = nullptr;
        for (cl_uint i = 0; i < count && i < 16; ++i) {
            auto query = reinterpret_cast<clGetDeviceIDsFromD3D11KHR_fn>(
                clGetExtensionFunctionAddressForPlatform(platforms[i], "clGetDeviceIDsFromD3D11KHR"));
            if (query &&
                query(platforms[i], CL_D3D11_DEVICE_KHR, device, CL_PREFERRED_DEVICES_FOR_D3D11_KHR, 1,
                      &gpu, nullptr) == CL_SUCCESS &&
                gpu) {
                platform = platforms[i];
                break;
            }
        }
        if (!platform)
            return fail(__LINE__, -1);
        char extensions[16384]{};
        SR_CL_CHECK(clGetDeviceInfo(gpu, CL_DEVICE_EXTENSIONS, sizeof(extensions), extensions, nullptr));
        if (!strstr(extensions, "cl_intel_subgroup_matrix_multiply_accumulate") ||
            !strstr(extensions, "cl_intel_subgroups") || !strstr(extensions, "cl_khr_fp16"))
            return fail(__LINE__, -1);
        importTexture = reinterpret_cast<decltype(importTexture)>(
            clGetExtensionFunctionAddressForPlatform(platform, "clCreateFromD3D11Texture2DKHR"));
        acquire = reinterpret_cast<decltype(acquire)>(
            clGetExtensionFunctionAddressForPlatform(platform, "clEnqueueAcquireD3D11ObjectsKHR"));
        release = reinterpret_cast<decltype(release)>(
            clGetExtensionFunctionAddressForPlatform(platform, "clEnqueueReleaseD3D11ObjectsKHR"));
        if (!importTexture || !acquire || !release)
            return fail(__LINE__, -1);
        cl_context_properties props[] = {CL_CONTEXT_PLATFORM, reinterpret_cast<intptr_t>(platform),
                                         CL_CONTEXT_D3D11_DEVICE_KHR, reinterpret_cast<intptr_t>(device),
                                         0};
        cl_int status;
        context = clCreateContext(props, 1, &gpu, nullptr, nullptr, &status);
        SR_CL_CHECK(status);
        // Hint only this latency-sensitive queue. Drivers can ignore the
        // hint or reject the optional properties without losing playback.
        if (strstr(extensions, "cl_khr_create_command_queue") &&
            strstr(extensions, "cl_khr_priority_hints")) {
            auto create = reinterpret_cast<clCreateCommandQueueWithPropertiesKHR_fn>(
                clGetExtensionFunctionAddressForPlatform(platform, "clCreateCommandQueueWithPropertiesKHR"));
            const cl_queue_properties_khr props[] = {CL_QUEUE_PRIORITY_KHR, CL_QUEUE_PRIORITY_HIGH_KHR, 0};
            if (create)
                queue = create(context, gpu, props, &status);
        }
        if (!queue)
            queue = clCreateCommandQueue(context, gpu, 0, &status);
        SR_CL_CHECK(status);
        if (!initSurface(renderer, surfaces[0], format, w, h, allocationWidth, allocationHeight))
            return false;
        const char *source =
#include "quality_matrix.cl.h"
            ;
        program = clCreateProgramWithSource(context, 1, &source, nullptr, &status);
        SR_CL_CHECK(status);
        char options[96];
        snprintf(options, sizeof(options), "-cl-std=CL2.0 -DBAND=%u -DHEIGHT=%u", band, height);
        status = clBuildProgram(program, 1, &gpu, options, nullptr, nullptr);
        if (status) {
            clGetProgramBuildInfo(program, gpu, CL_PROGRAM_BUILD_LOG, sizeof(error) - 1, error, nullptr);
            return false;
        }
        first = clCreateKernel(program, "first", &status);
        SR_CL_CHECK(status);
        for (auto &kernel : conv) {
            kernel = clCreateKernel(program, "conv", &status);
            SR_CL_CHECK(status);
        }
        last = clCreateKernel(program, "last", &status);
        SR_CL_CHECK(status);
        pack = clCreateKernel(program, "pack_weights", &status);
        SR_CL_CHECK(status);
        // Two rolling buffers. Each reserves twelve carry rows and
        // six final rows in addition to the shared band - 2 body.
        const size_t mapBytes = w * (band + 16) * 64;
        for (auto &m : maps) {
            m = clCreateBuffer(context, CL_MEM_READ_WRITE, mapBytes, nullptr, &status);
            SR_CL_CHECK(status);
        }
        for (unsigned i = 0; i < 7; ++i) {
            cl_mem raw = clCreateBuffer(context, CL_MEM_COPY_HOST_PTR | CL_MEM_READ_ONLY,
                                        sizeof(model[i]), const_cast<float *>(model[i]), &status);
            SR_CL_CHECK(status);
            weights[i] = raw;
            if (!i)
                continue;
            bias[i] = clCreateBuffer(context, CL_MEM_READ_WRITE, 128, nullptr, &status);
            SR_CL_CHECK(status);
            auto packed = clCreateBuffer(context, CL_MEM_READ_WRITE, 4608 * 4, nullptr, &status);
            SR_CL_CHECK(status);
            status = bind(pack, {raw, packed, bias[i]});
            if (!status)
                status = dispatch(pack, 4608, 1);
            clReleaseMemObject(raw);
            weights[i] = packed;
            SR_CL_CHECK(status);
        }
        // Each layer keeps the same input, output and model for every band.
        for (unsigned i = 1; i <= 5; ++i)
            SR_CL_CHECK(bind(conv[i - 1], {maps[(i - 1) % 2], maps[i % 2], weights[i], bias[i]}, i));
        // Warm up the hidden layers on the compiler thread, before sharing
        // decoder surfaces. This also validates the requested subgroup shape.
        const unsigned zero = 0;
        SR_CL_CHECK(clEnqueueFillBuffer(queue, maps[0], &zero, sizeof(zero), 0, mapBytes, 0, nullptr,
                                        nullptr));
        SR_CL_CHECK(hidden(0, height < band ? height : band));
        SR_CL_CHECK(clFinish(queue));
        return true;
    }

    int hidden(unsigned start, unsigned end)
    {
        for (unsigned i = 1; i <= 5; ++i) {
            const unsigned y = start ? start - i : 0;
            const unsigned stop = end == height ? height : end - i;
            int status = dispatch(conv[i - 1], width, stop - y, y);
            if (status)
                return status;
        }
        return CL_SUCCESS;
    }

    ID3D11ShaderResourceView *render(ID3D11DeviceContext *ctx, ID3D11Texture2D *texture, UINT slice)
    {
        copyInput(ctx, texture, slice);
        return process();
    }

    void copyInput(ID3D11DeviceContext *ctx, ID3D11Texture2D *texture, UINT slice, unsigned index = 0)
    {
        D3D11_BOX box{0, 0, 0, width, height, 1};
        ctx->CopySubresourceRegion(surfaces[index].input.Get(), 0, 0, 0, 0, texture, slice, &box);
        if (dedicated) {
            auto &surface = surfaces[index];
            surface.serial = ++signaled;
            if (FAILED(sender->Signal(fence.Get(), surface.serial)))
                surface.serial = 0;
            ctx->Flush();
        }
    }

    int enqueue(unsigned index)
    {
        auto &io = surfaces[index].io;
        if (bind(first, {io[0], maps[0], weights[0]}) ||
            bind(last, {io[0], io[1], maps[1], weights[6], bias[6]}))
            return CL_INVALID_KERNEL_ARGS;
        int status = CL_SUCCESS;
        // An in-order queue preserves dependencies without host waits.
        // Keep the final six rows pending until the bottom border is known.
        for (unsigned start = 0; start < height && !status; start += band) {
            const unsigned end = start + band < height ? start + band : height;
            status = dispatch(first, width, end - start, start);
            if (!status)
                status = hidden(start, end);
            const unsigned y = start ? start - 6 : 0;
            const unsigned stop = end == height ? height : end - 6;
            if (!status)
                status = dispatch(last, width, stop - y, y);
        }
        return status;
    }

    ID3D11ShaderResourceView *process(unsigned index = 0)
    {
        if (dedicated) {
            UINT64 value = surfaces[index].serial;
            if (!value) return nullptr;
            const UINT64 completed = fence->GetCompletedValue();
            if (completed == UINT64_MAX) return nullptr;
            if (completed < value) {
                HANDLE event = CreateEvent(nullptr, FALSE, FALSE, nullptr);
                if (!event) return nullptr;
                bool ok = SUCCEEDED(fence->SetEventOnCompletion(value, event)) &&
                          WaitForSingleObject(event, 500) == WAIT_OBJECT_0;
                CloseHandle(event);
                if (!ok) return nullptr;
            }
        }
        int status = acquire(queue, 2, surfaces[index].io, 0, nullptr, nullptr);
        if (status) {
            fail(__LINE__, status);
            return nullptr;
        }
        status = enqueue(index);
        int released = release(queue, 2, surfaces[index].io, 0, nullptr, nullptr);
        if (dedicated && !released) released = clFinish(queue);
        if (status || released) {
            fail(__LINE__, status ? status : released);
            return nullptr;
        }
        return surfaces[index].view.Get();
    }
#undef SR_CL_CHECK
};
