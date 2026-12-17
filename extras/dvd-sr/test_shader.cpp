// SPDX-License-Identifier: LGPL-2.1-or-later
// Run through test_shader.ps1 with a Windows C++ compiler and D3D11 WARP.
#include <cmath>
#include <cstring>
#include <cstdio>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <random>
#include <vector>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#define CHECK(x)                                                                                                       \
    if (FAILED(x))                                                                                                     \
    {                                                                                                                  \
        printf("failed line %d\n", __LINE__);                                                                          \
        return 2;                                                                                                      \
    }
#include <chrono>
#include <thread>
#include <cstdint>

// Use the production class, with only the VLC thread and device wrappers
// adapted for a standalone D3D11 test.
using vlc_thread_t = std::thread;
using vlc_tick_t = int64_t;
constexpr int VLC_TICK_INVALID = -1;
#define VLC_TICK_FROM_MS(x) ((x)*1000)
#define msg_Dbg(vd, ...) printf(__VA_ARGS__)
#define msg_Warn(vd, ...) printf(__VA_ARGS__)
static int64_t vlc_tick_now() { return 10000; }
static int vlc_clone(std::thread *t, void *(*fn)(void *), void *arg)
{
    *t = std::thread(fn, arg);
    return 0;
}
static void vlc_join(std::thread &t, void *) { t.join(); }
struct vout_display_t {};
enum { VLC_CODEC_I420, VLC_CODEC_YV12 };
struct video_format_t { unsigned i_visible_width, i_visible_height, i_chroma; };
struct d3d11_device_t {
    D3D_FEATURE_LEVEL feature_level;
    ID3D11Device *d3ddevice;
    ID3D11DeviceContext *d3dcontext;
};
struct picture_t;
#include "dvd_sr.h"
template<bool Quality>
int verify(int argc, char **argv)
{
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    bool probe = argc >= 3;
    bool hd = argc == 5 && !strcmp(argv[4], "720p");
    // Two rows in the last band, fewer than the six pending filter rows.
    bool tail = argc == 5 && !strcmp(argv[4], "tail");
    bool padded = argc == 5 && !strcmp(argv[4], "nv12");
    CHECK(D3D11CreateDevice(nullptr, probe ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP,
                            nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx));
    d3d11_device_t device{dev->GetFeatureLevel(),dev.Get(),ctx.Get()};
    LiveActionSR<Quality> model;
    for (int mode = 0; mode < 2; ++mode) {
        const unsigned w = hd ? 1280 : probe ? 720 : 40;
        const unsigned h = hd ? 720 : tail ? 82 : probe ? 576 : 24;
        video_format_t fmt{probe ? w : 35,probe ? h : 21,VLC_CODEC_I420};
        const unsigned pitch = padded ? 736 : w;
        std::vector<unsigned char> input(padded ? pitch*h*3/2 : w*h, 128);
        if (probe) {
            FILE *f = fopen(argv[1], "rb");
            if (!f) return 3;
            for (unsigned y=0; y<h; ++y)
                if (fread(input.data()+pitch*y, 1, w, f) != w) {
                    fclose(f);
                    return 3;
                }
            fclose(f);
        } else {
            for (unsigned y=0;y<h;++y)
                for (unsigned x=0;x<w;++x)
                    input[y*w+x] = x<17 ? 64 : x<35 ? 192 : 0;
        }
        D3D11_TEXTURE2D_DESC d = {};
        d.Width = pitch;
        d.Height = h;
        d.ArraySize = 1;
        d.MipLevels = 1;
        d.SampleDesc.Count = 1;
        d.Format = padded ? DXGI_FORMAT_NV12 : DXGI_FORMAT_R8_UNORM;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA src = {input.data(), pitch, 0};
        ComPtr<ID3D11Texture2D> tex, out, read;
        CHECK(dev->CreateTexture2D(&d, &src, &tex));
        D3D11_SHADER_RESOURCE_VIEW_DESC v = {};
        v.Format = DXGI_FORMAT_R8_UNORM;
        v.ViewDimension = mode ? D3D11_SRV_DIMENSION_TEXTURE2DARRAY : D3D11_SRV_DIMENSION_TEXTURE2D;
        v.Texture2DArray.ArraySize = 1;
        v.Texture2DArray.MipLevels = 1;
        ComPtr<ID3D11ShaderResourceView> srv;
        CHECK(dev->CreateShaderResourceView(tex.Get(), &v, &srv));

        ID3D11ShaderResourceView *result = nullptr;
        for (unsigned retry=0; !result && retry<2000 && !model.fallback(); ++retry) {
            result = model.run(nullptr,&device,srv.Get(),fmt);
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (!result) return 4;
        d.Width *= 2;
        d.Height *= 2;
        d.Format = DXGI_FORMAT_R32_FLOAT;
        d.BindFlags = 0;
        d.Usage = D3D11_USAGE_STAGING;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        CHECK(dev->CreateTexture2D(&d,nullptr,&read));
        ComPtr<ID3D11Resource> resource;
        result->GetResource(&resource);
        auto start = std::chrono::steady_clock::now();
        for (int i=0;i<10;i++)
            if (model.run(nullptr,&device,srv.Get(),fmt)!=result) return 5;
        ctx->CopyResource(read.Get(),resource.Get());
        D3D11_MAPPED_SUBRESOURCE m{};
        CHECK(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
        printf(" mode %d %.3f ms/frame\n",mode,
               std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/10);
        FILE *file = probe ? fopen(argv[2],"wb") : nullptr;
        if (probe && !file) return 6;
        for (unsigned y=0;y<2*h;y++) {
            auto row = (float*)((char*)m.pData+y*m.RowPitch);
            if (file) fwrite(row,sizeof(float),2*w,file);
            for (unsigned x=0;x<2*w;x++) {
                if (!std::isfinite(row[x]) || row[x]<0 || row[x]>1) return 7;
                if (!probe && ((x<12 && fabs(row[x]-64/255.f)>.025) ||
                               (x>54 && fabs(row[x]-192/255.f)>.025))) return 8;
            }
        }
        if (file) fclose(file);
#ifdef VLCCRAFT_MATRIX_SR
        if (Quality && hd && !mode) {
            std::vector<float> expected(4*w*h);
            for (unsigned y=0; y<2*h; ++y)
                memcpy(expected.data()+2*w*y, (char*)m.pData+y*m.RowPitch, 2*w*sizeof(float));
            ctx->Unmap(read.Get(),0);

            QualityMatrix queue;
            D3D11_TEXTURE2D_DESC desc{};
            tex->GetDesc(&desc);
            desc.Format = DXGI_FORMAT_NV12;
            if (!queue.init(dev.Get(),desc.Format,w,h,w,h,qualityWeights,true) ||
                !queue.enableQueue(dev.Get(),desc)) return 14;
            ComPtr<ID3D11Texture2D> nv;
            CHECK(dev->CreateTexture2D(&desc,nullptr,&nv));
            std::vector<unsigned char> pixels(w*h*3/2,128);
            for (unsigned pass=0; pass<2; ++pass) {
                // Reverse the pattern on reuse so stale slots cannot pass.
                for (unsigned i=0; i<QualityMatrix::depth; ++i) {
                    if ((i+pass)%2) memset(pixels.data(),128,w*h);
                    else memcpy(pixels.data(),input.data(),w*h);
                    ctx->UpdateSubresource(nv.Get(),0,nullptr,pixels.data(),w,0);
                    queue.copyInput(ctx.Get(),nv.Get(),0,i);
                }
                for (unsigned i=0; i<QualityMatrix::depth; ++i) {
                    auto *view = queue.process(i);
                    if (!view) return 15;
                    ComPtr<ID3D11Resource> output;
                    view->GetResource(&output);
                    ctx->CopyResource(read.Get(),output.Get());
                    CHECK(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&m));
                    bool valid = true;
                    for (unsigned y=0; y<2*h && valid; ++y) {
                        auto row = (float*)((char*)m.pData+y*m.RowPitch);
                        if ((i+pass)%2) {
                            for (unsigned x=0; x<2*w; ++x)
                                if (!(fabs(row[x]-128/255.f)<.025)) valid = false;
                        } else valid = !memcmp(row,expected.data()+2*w*y,2*w*sizeof(float));
                    }
                    ctx->Unmap(read.Get(),0);
                    if (!valid) return 16;
                }
            }
            printf("Quality queue slot reuse verified\n");
        } else
#endif
            ctx->Unmap(read.Get(),0);
        for (int i=0;i<49;i++) model.budget(nullptr,1);
        if (model.fallback()) return 9;
        model.budget(nullptr,1);
        if (!model.fallback() || model.run(nullptr,&device,srv.Get(),fmt)) return 10;
        model.disable(nullptr);
        model.budget(nullptr, VLC_TICK_INVALID, 1, 16000, 40000);
        model.budget(nullptr, VLC_TICK_INVALID, 500001, 16000, 40000);
        model.budget(nullptr, VLC_TICK_INVALID, 532001, 16000, 40000);
        model.budget(nullptr, VLC_TICK_INVALID, 564001, 16000, 40000);
        if (model.fallback()) return 11;
        model.budget(nullptr, VLC_TICK_INVALID, 596001, 16000, 40000);
        if (!model.fallback()) return 12;
        model.disable(nullptr);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 1) {
        int rc = verify<false>(argc, argv);
        return rc ? rc : verify<true>(argc, argv);
    }
    if (argc < 3 || argc > 5 || (argc == 5 && strcmp(argv[4], "720p") &&
        strcmp(argv[4], "nv12") && strcmp(argv[4], "tail")))
        return 1;
    if (argc >= 4 && !strcmp(argv[3], "quality"))
        return verify<true>(argc, argv);
    if (argc >= 4 && strcmp(argv[3], "balanced"))
        return 1;
    return verify<false>(argc, argv);
}
