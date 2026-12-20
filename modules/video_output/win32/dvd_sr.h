// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
#include <d3dcompiler.h>
#include <atomic>
#include <memory>
#if defined(_WIN64) && __has_include(<CL/cl_d3d11.h>)
# include "quality_matrix.h"
# define VLCCRAFT_MATRIX_SR 1
#endif

inline constexpr float qualityWeights[7][2312*4] = {
#include "../liveaction_quality.h"
};

/* A sub-pixel network on the decoded luma plane. One thread predicts
 * four samples. Chroma, subtitles and the final color transform stay on
 * the original rendering path. Only the local desktop renderer uses it. */
template<bool Quality = false>
class LiveActionSR
{
    static constexpr unsigned groups = Quality ? 8 : 4;
    static constexpr unsigned coefficients = groups * (1 + 9 * groups * 4);
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D11ComputeShader> shader[3];
    Ptr<ID3D11ShaderResourceView> luma, features[2];
    Ptr<ID3D11UnorderedAccessView> output, writes[2];
    Ptr<ID3D11Buffer> weights[7];
    unsigned width = 0, height = 0, visibleWidth = 0, visibleHeight = 0;
    unsigned slow = 0, frames = 0, skipped = 0;
    vlc_tick_t previousPts = VLC_TICK_INVALID;
    bool failed = false, arrayView = false, overloaded = false;

#ifdef VLCCRAFT_MATRIX_SR
    // The compiler owns its device reference and never accesses the immediate
    // context. Publish the initialized kernels only after the worker finishes.
    struct MatrixJob {
        QualityMatrix matrix;
        Ptr<ID3D11Device> device;
        D3D11_TEXTURE2D_DESC desc;
        unsigned w, h;
        vlc_thread_t thread;
        std::atomic<bool> done{false};
        bool running = false, success = false;
        bool queueRequested = false, queueReady = false;
        static void *start(void *opaque) {
            auto &j = *static_cast<MatrixJob *>(opaque);
            j.success = j.matrix.init(j.device.Get(), j.desc.Format, j.w, j.h,
                                       j.desc.Width, j.desc.Height, qualityWeights, j.queueRequested);
#ifdef VLC_CODEC_D3D11_OPAQUE
            if (j.success && j.queueRequested)
                j.queueReady = j.matrix.enableQueue(j.device.Get(), j.desc);
#endif
            j.done.store(true, std::memory_order_release);
            return nullptr;
        }
#ifdef VLC_CODEC_D3D11_OPAQUE
        // One producer and one worker. A slot is reused only after the
        // render thread has consumed its completion and submitted the draw.
        std::atomic<bool> stopping{false};
        vlc_sem_t work;
        vlc_thread_t worker;
        bool launched = false, attempted = false;
        struct Entry {
            vlc_sem_t ready;
            picture_t *pic = nullptr;
            ID3D11ShaderResourceView *result = nullptr;
        } entries[QualityMatrix::depth];
        unsigned head = 0, count = 0, warm = 0;

        static void *compute(void *opaque) {
            auto &j = *static_cast<MatrixJob *>(opaque);
            for (unsigned i = 0; ; i = (i + 1) % QualityMatrix::depth) {
                vlc_sem_wait(&j.work);
                auto &entry = j.entries[i];
                if (!entry.pic) break;
                entry.result = j.stopping.load() ? nullptr : j.matrix.process(i);
                vlc_sem_post(&entry.ready);
            }
            return nullptr;
        }

        bool begin() {
            attempted = true;
            vlc_sem_init(&work, 0);
            for (auto &e : entries) vlc_sem_init(&e.ready, 0);
            launched = vlc_clone(&worker, compute, this) == 0;
            if (launched) warm = QualityMatrix::depth;
            return launched;
        }

        ID3D11ShaderResourceView *finish(picture_t *pic) {
            while (count) {
                auto &entry = entries[head];
                vlc_sem_wait(&entry.ready);
                bool match = entry.pic == pic;
                picture_Release(entry.pic);
                entry.pic = nullptr;
                head = (head + 1) % QualityMatrix::depth;
                --count;
                if (match && entry.result) return entry.result;
                // On failure drain remaining work before synchronous reuse.
            }
            return nullptr;
        }
#endif
        ~MatrixJob() {
            if (running) vlc_join(thread, nullptr);
#ifdef VLC_CODEC_D3D11_OPAQUE
            if (launched) {
                stopping.store(true);
                finish(nullptr);
                vlc_sem_post(&work);
                vlc_join(worker, nullptr);
            }
#endif
        }
    };
    std::unique_ptr<MatrixJob> job;
    bool matrixUnavailable = false;
    bool preparing = false;
    // The first HD kernels compete with window creation, the compositor
    // and initial control animation. Compile concurrently, then activate
    // once per output, without sleeping or delaying the playback clock.
    const vlc_tick_t hdReady = vlc_tick_now() + VLC_TICK_FROM_MS(6000);
#endif

    // Only one bounded CPU compilation per display. The worker never
    // touches the decoder, immediate context, or a borrowed picture.
    vlc_thread_t worker;
    bool compiling = false;
    std::atomic<bool> ready{false};
    Ptr<ID3DBlob> blob[3], errors;
    unsigned targetWidth = 0, targetHeight = 0;
    bool targetArray = false;

    static void *compile(void *opaque)
    {
        auto &self = *static_cast<LiveActionSR *>(opaque);
        const unsigned vw = self.targetWidth, vh = self.targetHeight;
        const bool array = self.targetArray;
        static const char code[] = R"SR(
#if ARRAY_VIEW
Texture2DArray<float> src : register(t0);
#else
Texture2D<float> src : register(t0);
#endif
Texture2DArray<float4> maps : register(t1);
RWTexture2DArray<float4> nextMaps : register(u0);
RWTexture2D<float> dst : register(u1);
cbuffer Layer : register(b0) { float4 coeff[GROUPS*(1+9*GROUPS*4)]; }
float tap(int2 pos) {
    pos = clamp(pos, int2(0,0), int2(MAX_X, MAX_Y));
#if ARRAY_VIEW
    return src.Load(int4(pos, 0, 0));
#else
    return src.Load(int3(pos, 0));
#endif
}
[numthreads(8,8,1)]
void main(uint3 tid : SV_DispatchThreadID) {
    uint w,h;
#if ARRAY_VIEW
    uint layers;
    src.GetDimensions(w,h,layers);
#else
    src.GetDimensions(w,h);
#endif
    if (tid.x >= w || tid.y >= h) return;
    int2 p = min(int2(tid.xy), int2(MAX_X, MAX_Y));
    uint offset = tid.z * (STAGE == 0 ? 10 : (1+9*GROUPS*4));
    float4 sum = coeff[offset];
    [loop] for (int k=0; k<9; k++) {
        int2 q = clamp(p + int2(k%3,k/3)-1,int2(0,0),int2(MAX_X, MAX_Y));
#if STAGE == 0
        sum += tap(q) * coeff[offset+1+k];
#else
        [unroll] for (int c=0;c<GROUPS;c++) {
            float4 v = maps.Load(int4(q,c,0));
            uint i = offset+1+k*GROUPS*4+c*4;
            sum += v.x*coeff[i] + v.y*coeff[i+1] + v.z*coeff[i+2] + v.w*coeff[i+3];
        }
#endif
    }
#if STAGE == 2
    float4 diag = float4(tap(p-1),tap(p+int2(1,-1)),tap(p+int2(-1,1)),tap(p+1));
    float2 x = float2(tap(p-int2(1,0)),tap(p+int2(1,0)));
    float2 y = float2(tap(p-int2(0,1)),tap(p+int2(0,1)));
    float4 value = saturate(sum+(9*tap(p)+diag+3*(x.xyxy+y.xxyy))/16);
    uint2 d = 2*tid.xy;
    dst[d] = value.x;
    dst[d+uint2(1,0)] = value.y;
    dst[d+uint2(0,1)] = value.z;
    dst[d+1] = value.w;
#else
    nextMaps[tid] = max(sum,0);
#endif
}
)SR";
        char x[12], y[12];
        snprintf(x, sizeof(x), "%u", vw - 1);
        snprintf(y, sizeof(y), "%u", vh - 1);
        for (unsigned i = 0; i < 3; ++i) {
            char stage[] = {char('0' + i), 0};
            const D3D_SHADER_MACRO defs[] = {{"MAX_X",x}, {"MAX_Y",y}, {"STAGE",stage},
                                             {"GROUPS",Quality ? "8" : "4"},
                                             {"ARRAY_VIEW",array ? "1" : "0"}, {nullptr,nullptr}};
            if (FAILED(D3DCompile(code, sizeof(code)-1, nullptr, defs, nullptr,
                                  "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                                  self.blob[i].ReleaseAndGetAddressOf(), self.errors.ReleaseAndGetAddressOf()))) {
                self.blob[0].Reset();
                break;
            }
        }
        self.ready.store(true, std::memory_order_release);
        return nullptr;
    }

    bool init(vout_display_t *vd, ID3D11Device *device, unsigned w, unsigned h,
              unsigned vw, unsigned vh, bool array)
    {
        static const float balanced[7][580*4] = {
#include "../liveaction_weights.h"
        };
        for (unsigned i = 0; i < 3; ++i)
            if (FAILED(device->CreateComputeShader(blob[i]->GetBufferPointer(), blob[i]->GetBufferSize(),
                                                   nullptr, shader[i].ReleaseAndGetAddressOf())))
                return false;
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = coefficients * 4 * sizeof(float);
        cb.Usage = D3D11_USAGE_IMMUTABLE;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        for (unsigned i = 0; i < 7; ++i) {
            D3D11_SUBRESOURCE_DATA data{};
            data.pSysMem = Quality ? qualityWeights[i] : balanced[i];
            if (FAILED(device->CreateBuffer(&cb, &data, weights[i].ReleaseAndGetAddressOf())))
                return false;
        }
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width = w*2;
        desc.Height = h*2;
        desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R32_FLOAT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        Ptr<ID3D11Texture2D> texture;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture)) ||
            FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, luma.ReleaseAndGetAddressOf())) ||
            FAILED(device->CreateUnorderedAccessView(texture.Get(), nullptr, output.ReleaseAndGetAddressOf())))
            return false;
        desc.Width = w;
        desc.Height = h;
        desc.ArraySize = groups;
        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        for (unsigned i = 0; i < 2; ++i)
            if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.ReleaseAndGetAddressOf())) ||
                FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, features[i].ReleaseAndGetAddressOf())) ||
                FAILED(device->CreateUnorderedAccessView(texture.Get(), nullptr, writes[i].ReleaseAndGetAddressOf())))
                return false;
        arrayView = array;
        width = w;
        height = h;
        visibleWidth = vw;
        visibleHeight = vh;
        msg_Dbg(vd, "LiveActionSR %s active %ux%u -> %ux%u", Quality ? "Quality" : "Balanced", vw, vh, vw*2, vh*2);
        return true;
    }

public:
    ~LiveActionSR()
    {
        if (compiling)
            vlc_join(worker, nullptr);
    }

#if defined(VLCCRAFT_MATRIX_SR) && defined(VLC_CODEC_D3D11_OPAQUE)
    // Called after drawing the current frame. Only the render thread touches
    // the immediate context. The worker uses synchronized OpenCL interop on
    // private input/output textures, with a fixed limit on outstanding frames.
    void prefetch(vout_display_t *vd, d3d11_device_t *dev, picture_t *pic) {
        if (!job || !job->launched || job->count == QualityMatrix::depth || failed)
            return;
        auto *next = static_cast<picture_t *>(var_GetAddress(vd, "vlccraft-d3d11-next"));
        if (!next || !next->context || next->p_sys || next->b_force ||
            next->date <= pic->date || next->date - pic->date > VLC_TICK_FROM_MS(180) ||
            next->format.i_chroma != VLC_CODEC_D3D11_OPAQUE ||
            next->format.i_visible_width != job->w || next->format.i_visible_height != job->h ||
            next->format.i_x_offset || next->format.i_y_offset ||
            picture_GetVideoContext(next) != picture_GetVideoContext(pic))
            return;
        auto *source = ActiveD3D11PictureSys(next);
        auto *texture = source->texture[KNOWN_DXGI_INDEX];
        if (!texture) return;
        D3D11_TEXTURE2D_DESC desc;
        texture->GetDesc(&desc);
        if (desc.Format != DXGI_FORMAT_NV12 || desc.MipLevels != 1 ||
            desc.SampleDesc.Count != 1 || source->slice_index >= desc.ArraySize ||
            desc.Width != job->desc.Width || desc.Height != job->desc.Height)
            return;
        unsigned slot = (job->head + job->count) % QualityMatrix::depth;
        job->matrix.copyInput(dev->d3dcontext, texture, source->slice_index, slot);

        job->entries[slot].pic = picture_Hold(next);
        ++job->count;
        vlc_sem_post(&job->work);
    }
#endif

    bool fallback() const { return failed; }
    /// The user chose to go on after missed deadlines: count from zero again.
    void keepGoing() { failed = overloaded = false; slow = frames = skipped = 0; }
    bool starting() const
    {
#ifdef VLCCRAFT_MATRIX_SR
        if (preparing || (job && job->running)) return true;
#ifdef VLC_CODEC_D3D11_OPAQUE
        if (job && job->count && !failed) return true;
#endif
#endif
        return compiling;
    }

    void disable(vout_display_t *vd)
    {
#ifdef VLCCRAFT_MATRIX_SR
#ifdef VLC_CODEC_D3D11_OPAQUE
        if (job && job->queueRequested)
            var_SetInteger(vd, "vlccraft-d3d11-depth", 0);
#endif
        job.reset();
        matrixUnavailable = preparing = false;
#endif
        previousPts = VLC_TICK_INVALID;
        skipped = 0;
        if (failed || width || frames || overloaded) {
            for (auto &item : shader) item.Reset();
            luma.Reset();
            output.Reset();
            for (auto &item : features) item.Reset();
            for (auto &item : writes) item.Reset();
            for (auto &item : weights) item.Reset();
            width = height = slow = frames = 0;
            failed = overloaded = false;
            msg_Dbg(vd, "GPU upscaling reset");
        }
    }

    ID3D11ShaderResourceView *run(vout_display_t *vd, d3d11_device_t *dev,
                                 ID3D11ShaderResourceView *input, const video_format_t &fmt,
                                 picture_t *current = nullptr)
    {
#ifdef VLCCRAFT_MATRIX_SR
        preparing = false;
#endif
#if defined(VLCCRAFT_MATRIX_SR) && defined(VLC_CODEC_D3D11_OPAQUE)
        if (failed && job) {
            var_SetInteger(vd, "vlccraft-d3d11-depth", 0);
            job.reset();
        }
#endif
        if (failed || !input || dev->feature_level < D3D_FEATURE_LEVEL_11_0)
            return nullptr;
        D3D11_SHADER_RESOURCE_VIEW_DESC view;
        input->GetDesc(&view);
        const bool array = view.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
        if ((view.Format != DXGI_FORMAT_R8_UNORM && view.Format != DXGI_FORMAT_R16_UNORM) ||
            (array ? (view.Texture2DArray.ArraySize != 1 || view.Texture2DArray.MostDetailedMip)
                   : (view.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D || view.Texture2D.MostDetailedMip)))
            return nullptr;
        Ptr<ID3D11Resource> resource;
        input->GetResource(&resource);
        D3D11_TEXTURE2D_DESC desc;
        static_cast<ID3D11Texture2D *>(resource.Get())->GetDesc(&desc);
        const bool planar = desc.Format == DXGI_FORMAT_R8_UNORM &&
            (fmt.i_chroma == VLC_CODEC_I420 || fmt.i_chroma == VLC_CODEC_YV12);
        // Any source below 8K. The result is twice the source size, which
        // keeps it inside the largest Direct3D 11 texture.
        if (fmt.i_visible_width >= 7680 || fmt.i_visible_height >= 4320 ||
            desc.Width > 8192 || desc.Height > 8192 || desc.Width < fmt.i_visible_width ||
            desc.Height < fmt.i_visible_height ||
            (!planar && desc.Format != DXGI_FORMAT_NV12 && desc.Format != DXGI_FORMAT_P010))
            return nullptr;
#ifdef VLCCRAFT_MATRIX_SR
        if constexpr (Quality) {
            const unsigned w = fmt.i_visible_width, h = fmt.i_visible_height;
            if (!matrixUnavailable && w && h && !(w % 16) && !(h % 2) &&
                desc.MipLevels == 1 && desc.SampleDesc.Count == 1 &&
                (desc.Format == DXGI_FORMAT_NV12 || planar) &&
                !(dev->d3ddevice->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED)) {
                if (job && (job->w != w || job->h != h || job->desc.Width != desc.Width ||
                            job->desc.Height != desc.Height || job->desc.Format != desc.Format))
                    job.reset();
                // Avoid allocating the shared surface pool during the first
                // swap-chain resize. This is part of the existing HD warmup.
                if (vd && !job && w * h >= 1280u * 720u &&
                    vlc_tick_now() < hdReady - VLC_TICK_FROM_MS(4000)) {
                    preparing = true;
                    return nullptr;
                }
                if (!job) {
                    job.reset(new (std::nothrow) MatrixJob);
                    if (job) {
                        job->device = dev->d3ddevice;
                        job->desc = desc;
                        job->w = w;
                        job->h = h;
#ifdef VLC_CODEC_D3D11_OPAQUE
                        if (current && desc.Format == DXGI_FORMAT_NV12 && fmt.i_frame_rate_base &&
                            fmt.i_frame_rate > 50ULL * fmt.i_frame_rate_base)
                            job->queueRequested = !var_SetInteger(vd, "vlccraft-d3d11-depth", QualityMatrix::depth);
#endif
                        job->running = vlc_clone(&job->thread, MatrixJob::start, job.get()) == 0;
                        if (job->running) return nullptr;
                    }
                } else if (job->running) {
                    if (!job->done.load(std::memory_order_acquire)) return nullptr;
                    if (vd && job->success && w * h >= 1280u * 720u && vlc_tick_now() < hdReady)
                        return nullptr;
                    vlc_join(job->thread, nullptr);
                    job->running = false;
                    if (job->success)
                        msg_Dbg(vd, "LiveActionSR Quality Intel XMX active %ux%u", w, h);
                }
                if (job && job->success) {
#ifdef VLC_CODEC_D3D11_OPAQUE
                    if (current && job->queueReady && !job->attempted &&
                        var_GetAddress(vd, "vlccraft-d3d11-next") && job->begin())
                        msg_Dbg(vd, "Quality lookahead enabled");
                    if (job->warm) {
                        --job->warm;
                        prefetch(vd, dev, current);
                        if (job->count) return nullptr;
                        job->warm = 0;
                    }
                    if (auto *result = job->finish(current))
                        return result;
#endif
                    auto *result = job->matrix.render(dev->d3dcontext,
                        static_cast<ID3D11Texture2D *>(resource.Get()),
                        array ? view.Texture2DArray.FirstArraySlice : 0);
                    if (result) return result;
                }
                msg_Dbg(vd, "Intel matrix path unavailable (%s), using Direct3D Quality",
                        job ? job->matrix.error : "allocation");
                matrixUnavailable = true;
                job.reset();
            }
        }
#endif
        if (arrayView != array || width != desc.Width || height != desc.Height ||
            visibleWidth != fmt.i_visible_width || visibleHeight != fmt.i_visible_height) {
            if (compiling) {
                if (!ready.load(std::memory_order_acquire))
                    return nullptr;
                vlc_join(worker, nullptr);
                compiling = false;
                if (!blob[0]) {
                    msg_Warn(vd, "SD shader compilation failed: %s",
                             errors ? (const char *)errors->GetBufferPointer() : "unknown");
                    failed = true;
                    return nullptr;
                }
            }
            if (!blob[0] || targetArray != array || targetWidth != fmt.i_visible_width ||
                targetHeight != fmt.i_visible_height) {
                for (auto &item : blob) item.Reset();
                errors.Reset();
                targetWidth = fmt.i_visible_width;
                targetHeight = fmt.i_visible_height;
                targetArray = array;
                ready.store(false, std::memory_order_relaxed);
                compiling = vlc_clone(&worker, compile, this) == 0;
                if (!compiling) {
                    failed = true;
                    msg_Warn(vd, "Cannot start SD shader compiler");
                }
                return nullptr;
            }
            if (!init(vd, dev->d3ddevice, desc.Width, desc.Height, fmt.i_visible_width, fmt.i_visible_height, array)) {
                msg_Warn(vd, "GPU upscaling unavailable, retaining normal scaler");
                failed = true;
                return nullptr;
            }
        }
        auto *ctx = dev->d3dcontext;
        ID3D11ShaderResourceView *empty = nullptr;
        ID3D11UnorderedAccessView *unused[2] = {};
        ctx->PSSetShaderResources(0, 1, &empty);
        ctx->CSSetShaderResources(0, 1, &input);
        for (unsigned i = 0; i < 7; ++i) {
            auto *prev = i ? features[(i-1)%2].Get() : nullptr;
            ID3D11UnorderedAccessView *targets[] = {i == 6 ? nullptr : writes[i%2].Get(),
                                                   i == 6 ? output.Get() : nullptr};
            ctx->CSSetShader(shader[i == 0 ? 0 : i == 6 ? 2 : 1].Get(), nullptr, 0);
            ctx->CSSetConstantBuffers(0, 1, weights[i].GetAddressOf());
            ctx->CSSetShaderResources(1, 1, &prev);
            ctx->CSSetUnorderedAccessViews(0, 2, targets, nullptr);
            ctx->Dispatch((width+7)/8, (height+7)/8, i == 6 ? 1 : groups);
            ctx->CSSetUnorderedAccessViews(0, 2, unused, nullptr);
            ctx->CSSetShaderResources(1, 1, &empty);
        }
        ID3D11Buffer *none = nullptr;
        ctx->CSSetConstantBuffers(0, 1, &none);
        ctx->CSSetShaderResources(0, 1, &empty);
        ctx->CSSetShader(nullptr, nullptr, 0);
        return luma.Get();
    }

    void budget(vout_display_t *vd, vlc_tick_t deadline, vlc_tick_t pts = VLC_TICK_INVALID,
                vlc_tick_t interval = 0, vlc_tick_t elapsed = 0)
    {
        // Frames discarded upstream never reach the deadline check below.
        // Require repeated gaps AND processing slower than the source rate.
        // Ignore seeks, pauses, duplicate timestamps and isolated stalls.
        if (pts > 0 && previousPts > 0 && pts > previousPts && interval > 0 &&
            pts - previousPts > interval + interval/2 &&
            pts - previousPts < VLC_TICK_FROM_MS(250) && elapsed > interval) {
            if (++skipped >= 3) {
                failed = true;
                msg_Warn(vd, "GPU upscaling disabled after repeated skipped frames");
            }
        } else
            skipped = 0;
        previousPts = pts;
        if (deadline == VLC_TICK_INVALID) return;
        // A seek or DVD title change can stall a single batch. Require
        // sustained pressure before switching off for this playback.
        if (vlc_tick_now() > deadline + VLC_TICK_FROM_MS(3))
            ++slow;
        if (++frames == 25) {
            if (slow >= 4 && overloaded) {
                failed = true;
                msg_Warn(vd, "GPU upscaling disabled after repeated missed deadlines");
            }
            overloaded = slow >= 4;
            frames = slow = 0;
        }
    }
};
