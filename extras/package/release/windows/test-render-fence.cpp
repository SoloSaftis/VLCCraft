// SPDX-License-Identifier: LGPL-2.1-or-later
// Link against the Direct3D 11 output objects with d3d12, d3d11 and dxgi.
// This test uses WARP only. Exit 77 means the required APIs are unavailable.
#include <vlc_common.h>
#include "video_output/win32/d3d11_quad.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#include <cstdio>
#include <thread>
#include <chrono>

int main()
{
    using Microsoft::WRL::ComPtr;
    using namespace std::chrono;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
                                 nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)))
        return 77;
    d3d11_device_t dev = {};
    dev.d3ddevice = device.Get();
    dev.d3dcontext = context.Get();
    d3d11_gpu_fence fence = {};
    if (D3D11_WaitFence(fence) != VLC_ENOTSUP)
        return 1;
    ComPtr<ID3D11Device5> d5;
    if (FAILED(device.As(&d5)))
        return 77;
    if (FAILED(D3D11_InitFence(dev, fence)))
        return 2;
    if (D3D11_WaitFence(fence) != VLC_SUCCESS || D3D11_WaitFence(fence) != VLC_SUCCESS)
        return 3;

    // Gate only this software device. Always let it drain, even if the
    // timeout regresses to an infinite wait.
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<ID3D12Device> signalDevice;
    ComPtr<ID3D12Fence> signalFence;
    HANDLE share = nullptr;
    if (FAILED(device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter)) ||
        FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&signalDevice))) ||
        FAILED(signalDevice->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&signalFence))) ||
        FAILED(signalDevice->CreateSharedHandle(signalFence.Get(), nullptr, GENERIC_ALL, nullptr, &share)))
        return 77;
    ComPtr<ID3D11Fence> gate;
    const HRESULT opened = d5->OpenSharedFence(share, IID_PPV_ARGS(&gate));
    CloseHandle(share);
    if (FAILED(opened) || FAILED(fence.d3dcontext4->Wait(gate.Get(), 1)))
        return 4;
    std::thread unblock([&signalFence] {
        std::this_thread::sleep_for(milliseconds(800));
        signalFence->Signal(1);
    });
    const auto start = steady_clock::now();
    const int status = D3D11_WaitFence(fence);
    const auto elapsed = duration_cast<milliseconds>(steady_clock::now() - start);
    unblock.join();
    std::printf("status %d, wait %lld ms\n", status, (long long) elapsed.count());
    if (status != VLC_EGENERIC || elapsed < milliseconds(200) || elapsed >= milliseconds(750) ||
        fence.renderFinished || D3D11_WaitFence(fence) != VLC_ENOTSUP)
        return 5;
    D3D11_ReleaseFence(fence);
    return 0;
}
