#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
#include <utility>
#include <wrl/client.h>
#include "device.h"
#include "log.h"
#include "motion.h"
#include "motion_vs.h"
#include "motion_ps.h"

using Microsoft::WRL::ComPtr;
namespace g2r {
namespace {
struct FillConstants { float reproject[16], viewport[4], jitter[2], infinity, unused; };   // motion.hlsl
ComPtr<ID3D12RootSignature> g_root;
ComPtr<ID3D12PipelineState> g_pso;
ComPtr<ID3D12DescriptorHeap> g_heap;

bool Invert(const double in[16], double out[16]) {   // Gauss-Jordan with partial pivoting
    double a[4][8] = {};
    for (int r = 0; r < 4; ++r) { for (int c = 0; c < 4; ++c) a[r][c] = in[r * 4 + c]; a[r][4 + r] = 1; }
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int r = c + 1; r < 4; ++r) if (fabs(a[r][c]) > fabs(a[p][c])) p = r;
        if (!(fabs(a[p][c]) > 1e-12)) return false;
        if (p != c) for (int k = 0; k < 8; ++k) std::swap(a[p][k], a[c][k]);
        const double d = a[c][c];
        for (double& v : a[c]) v /= d;
        for (int r = 0; r < 4; ++r) {
            const double f = a[r][c];
            if (r != c && f != 0) for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
        }
    }
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) out[r * 4 + c] = a[r][4 + c];
    return true;
}
}  // namespace

bool HistoryCut(const FramePacket& a, const FramePacket& b) {
    if (a.worldSeq != b.worldSeq || b.frameSeq - a.frameSeq > 8) return true;
    float move = 0, dot = 0;
    for (int k = 0; k < 3; ++k) {
        float at[2];
        const FramePacket* p[2] = {&a, &b};
        for (int i = 0; i < 2; ++i) at[i] = -(p[i]->view[12] * p[i]->view[k * 4] + p[i]->view[13] * p[i]->view[k * 4 + 1] + p[i]->view[14] * p[i]->view[k * 4 + 2]);
        move += (at[1] - at[0]) * (at[1] - at[0]);
        dot += a.view[k * 4 + 2] * b.view[k * 4 + 2];
    }
    const float zoom = a.proj[0] > 0 ? b.proj[0] / a.proj[0] : 0;
    return !(move <= 500.0f * 500.0f && dot >= 0.70711f && zoom > 0.8f && zoom < 1.25f);
}
void Halton(uint32_t index, float out[2]) {
    for (int k = 0; k < 2; ++k) {
        const uint32_t base = 2 + k;
        float f = 1, v = 0;
        for (uint32_t i = index + 1; i; i /= base) { f /= base; v += f * (i % base); }
        out[k] = v - 0.5f;
    }
}
void ViewProj(const FramePacket& p, float out[16]) {
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            float s = 0;
            for (int k = 0; k < 4; ++k) s += p.view[r * 4 + k] * p.proj[k * 4 + c];
            out[r * 4 + c] = s;
        }
}
bool Reprojection(const float viewProj[16], const float prevViewProj[16], float out[16]) {
    double m[16], inv[16];
    for (int i = 0; i < 16; ++i) m[i] = viewProj[i];
    if (!Invert(m, inv)) return false;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            double s = 0;
            for (int k = 0; k < 4; ++k) s += inv[r * 4 + k] * prevViewProj[k * 4 + c];
            out[r * 4 + c] = (float)s;
        }
    return true;
}

bool MotionSetup() {
    ID3D12Device* dev = Device();
    const D3D12_DESCRIPTOR_RANGE t = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0};
    D3D12_ROOT_PARAMETER rp[2] = {};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.Num32BitValues = sizeof(FillConstants) / 4;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[1].DescriptorTable = {1, &t};
    rp[0].ShaderVisibility = rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    const D3D12_ROOT_SIGNATURE_DESC rs = {2, rp, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob, err;
    if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
        FAILED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(g_root.ReleaseAndGetAddressOf())))) return false;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC q = {};
    q.pRootSignature = g_root.Get();
    q.VS = {g_motionVS, sizeof(g_motionVS)};
    q.PS = {g_motionPS, sizeof(g_motionPS)};
    q.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    q.SampleMask = UINT_MAX;
    q.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    q.NumRenderTargets = 1;
    q.RTVFormats[0] = kMotionFormat;
    q.SampleDesc.Count = 1;
    const D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 3, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    return SUCCEEDED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(g_pso.ReleaseAndGetAddressOf()))) &&
           SUCCEEDED(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(g_heap.ReleaseAndGetAddressOf())));
}

bool MotionTargets(ID3D12Resource* solid, ID3D12Resource* sceneZ, ID3D12Resource* depth) {
    if (!g_heap) return false;
    auto h = g_heap->GetCPUDescriptorHandleForHeapStart();
    const UINT inc = Device()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    ID3D12Resource* r[3] = {solid, sceneZ, depth};
    for (int i = 0; i < 3; ++i, h.ptr += inc) {
        D3D12_SHADER_RESOURCE_VIEW_DESC v = {i ? DXGI_FORMAT_R32_FLOAT : kMotionFormat, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
        v.Texture2D.MipLevels = 1;
        Device()->CreateShaderResourceView(r[i], &v, h);
    }
    return true;
}

void MotionFill(ID3D12GraphicsCommandList* cl, D3D12_CPU_DESCRIPTOR_HANDLE out, uint32_t w, uint32_t h, const float reprojection[16],
                const float viewport[4], const float jitter[2], float infinity) {
    FillConstants k = {};
    memcpy(k.reproject, reprojection, sizeof(k.reproject));
    memcpy(k.viewport, viewport, sizeof(k.viewport));
    memcpy(k.jitter, jitter, sizeof(k.jitter));
    k.infinity = infinity;
    cl->OMSetRenderTargets(1, &out, FALSE, nullptr);
    const D3D12_VIEWPORT vp = {0, 0, (float)w, (float)h, 0, 1};
    const D3D12_RECT sc = {0, 0, (LONG)w, (LONG)h};
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &sc);
    ID3D12DescriptorHeap* heaps[] = {g_heap.Get()};
    cl->SetDescriptorHeaps(1, heaps);
    cl->SetGraphicsRootSignature(g_root.Get());
    cl->SetPipelineState(g_pso.Get());
    cl->SetGraphicsRoot32BitConstants(0, sizeof(k) / 4, &k, 0);
    cl->SetGraphicsRootDescriptorTable(1, g_heap->GetGPUDescriptorHandleForHeapStart());
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(3, 1, 0, 0);
}
void MotionReset() { g_root.Reset(); g_pso.Reset(); g_heap.Reset(); }
}  // namespace g2r
