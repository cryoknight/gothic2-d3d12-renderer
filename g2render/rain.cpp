#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
#include <wrl/client.h>
#include "device.h"
#include "log.h"
#include "motion.h"
#include "rain.h"
#include "rain_map_vs.h"
#include "rain_drop_vs.h"
#include "rain_splash_vs.h"
#include "rain_ps.h"

using Microsoft::WRL::ComPtr;
namespace g2r {
namespace {
constexpr UINT kMapSize = 1024, kDrops = 14000, kSplashes = 2600;
constexpr float kHalf = 1500, kMoved = 350, kAbove = 8000, kRange = 16000;   // cm; the drops' box reaches 1100
struct RainConstants {   // see rain.hlsl
    float viewProj[16], cam[3], time, colour[3], snow, mapAt[2], mapHalf, mapTop, mapRange, mapSize, pixel, pad;
};
ComPtr<ID3D12RootSignature> g_root;
ComPtr<ID3D12PipelineState> g_mapPso, g_dropPso, g_splashPso;
ComPtr<ID3D12Resource> g_map;
ComPtr<ID3D12DescriptorHeap> g_dsv, g_srv;
float g_at[3];
uint32_t g_mapWorld = 0;   // the world the map shows; 0: none

void Barrier(ID3D12GraphicsCommandList* cl, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER br = {};
    br.Transition = {g_map.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b};
    cl->ResourceBarrier(1, &br);
}
bool Raining(const FramePacket& p) { return p.sky.on && p.sky.rain > 0.02f && g_splashPso; }
}  // namespace

bool RainSetup(DXGI_FORMAT scene) {
    ID3D12Device* dev = Device();
    D3D12_DESCRIPTOR_RANGE range = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0};
    D3D12_ROOT_PARAMETER rp[2] = {};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.Num32BitValues = sizeof(RainConstants) / 4;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rp[1].DescriptorTable = {1, &range};
    rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    D3D12_ROOT_SIGNATURE_DESC rs = {2, rp, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> blob, err;
    if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
        FAILED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_root)))) return false;
    D3D12_HEAP_PROPERTIES hp = {D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d = {D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, kMapSize, kMapSize, 1, 1, DXGI_FORMAT_R32_TYPELESS, {1, 0},
                             D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL};
    D3D12_CLEAR_VALUE cv = {DXGI_FORMAT_D32_FLOAT};
    cv.DepthStencil.Depth = 1;
    D3D12_DESCRIPTOR_HEAP_DESC dh = {D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1};
    D3D12_DESCRIPTOR_HEAP_DESC sh = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, &cv, IID_PPV_ARGS(&g_map))) ||
        FAILED(dev->CreateDescriptorHeap(&dh, IID_PPV_ARGS(&g_dsv))) || FAILED(dev->CreateDescriptorHeap(&sh, IID_PPV_ARGS(&g_srv)))) return false;
    D3D12_DEPTH_STENCIL_VIEW_DESC dv = {DXGI_FORMAT_D32_FLOAT, D3D12_DSV_DIMENSION_TEXTURE2D};
    dev->CreateDepthStencilView(g_map.Get(), &dv, g_dsv->GetCPUDescriptorHandleForHeapStart());
    D3D12_SHADER_RESOURCE_VIEW_DESC sv = {DXGI_FORMAT_R32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING};
    sv.Texture2D.MipLevels = 1;
    dev->CreateShaderResourceView(g_map.Get(), &sv, g_srv->GetCPUDescriptorHandleForHeapStart());

    D3D12_GRAPHICS_PIPELINE_STATE_DESC q = {};
    q.pRootSignature = g_root.Get();
    q.VS = {g_rainMapVS, sizeof(g_rainMapVS)};
    D3D12_INPUT_ELEMENT_DESC il = {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
    q.InputLayout = {&il, 1};
    q.SampleMask = UINT_MAX;
    q.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    q.DepthStencilState.DepthEnable = TRUE;   // depth clip off: what is higher than the map's top still counts
    q.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    q.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    q.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    q.SampleDesc.Count = 1;
    if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_mapPso)))) return false;
    q.InputLayout = {};
    q.PS = {g_rainPS, sizeof(g_rainPS)};
    q.RasterizerState.DepthClipEnable = TRUE;
    q.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
    q.BlendState.IndependentBlendEnable = TRUE;
    D3D12_RENDER_TARGET_BLEND_DESC& b = q.BlendState.RenderTarget[0];
    b.BlendEnable = TRUE;
    b.SrcBlend = D3D12_BLEND_SRC_ALPHA; b.DestBlend = D3D12_BLEND_INV_SRC_ALPHA; b.BlendOp = D3D12_BLEND_OP_ADD;
    b.SrcBlendAlpha = D3D12_BLEND_ZERO; b.DestBlendAlpha = D3D12_BLEND_ONE; b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    q.BlendState.RenderTarget[1] = b;
    q.NumRenderTargets = 2;
    q.RTVFormats[0] = scene;
    q.RTVFormats[1] = kReactiveFormat;
    q.VS = {g_rainDropVS, sizeof(g_rainDropVS)};
    if (FAILED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_dropPso)))) return false;
    q.VS = {g_rainSplashVS, sizeof(g_rainSplashVS)};
    return SUCCEEDED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_splashPso)));
}

void RainMap(ID3D12GraphicsCommandList* cl, const FramePacket& p, const float cam[3], const RainWorld& w) {
    if (!Raining(p) || !w.indices) return;
    if (g_mapWorld == w.seq && fabsf(cam[0] - g_at[0]) < kMoved && fabsf(cam[2] - g_at[2]) < kMoved && fabsf(cam[1] - g_at[1]) < 2000) return;
    memcpy(g_at, cam, sizeof(g_at));
    g_mapWorld = w.seq;
    Barrier(cl, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    const D3D12_CPU_DESCRIPTOR_HANDLE dsv = g_dsv->GetCPUDescriptorHandleForHeapStart();
    cl->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
    cl->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr);
    const D3D12_VIEWPORT vp = {0, 0, (float)kMapSize, (float)kMapSize, 0, 1};
    const D3D12_RECT sc = {0, 0, (LONG)kMapSize, (LONG)kMapSize};
    cl->RSSetViewports(1, &vp);
    cl->RSSetScissorRects(1, &sc);
    ID3D12DescriptorHeap* heaps[] = {g_srv.Get()};
    cl->SetDescriptorHeaps(1, heaps);
    cl->SetGraphicsRootSignature(g_root.Get());
    cl->SetPipelineState(g_mapPso.Get());
    RainConstants k = {};
    k.viewProj[0] = 1 / kHalf; k.viewProj[12] = -g_at[0] / kHalf;                       // x -> x
    k.viewProj[9] = 1 / kHalf; k.viewProj[13] = -g_at[2] / kHalf;                       // z -> y
    k.viewProj[6] = -1 / kRange; k.viewProj[14] = (g_at[1] + kAbove) / kRange;          // height -> depth, the highest nearest
    k.viewProj[15] = 1;
    cl->SetGraphicsRoot32BitConstants(0, sizeof(k) / 4, &k, 0);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->IASetVertexBuffers(0, 1, &w.vb);
    cl->IASetIndexBuffer(&w.ib);
    cl->DrawIndexedInstanced(w.indices, 1, 0, 0, 0);
    if (w.waterIndices) {   // drops end on water too
        cl->IASetVertexBuffers(0, 1, &w.waterVb);
        cl->IASetIndexBuffer(&w.waterIb);
        cl->DrawIndexedInstanced(w.waterIndices, 1, 0, 0, 0);
    }
    Barrier(cl, D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
}

void RainDraw(ID3D12GraphicsCommandList* cl, const FramePacket& p, const float cam[3], const float viewProj[16], const float fog[3], float height) {
    if (!Raining(p) || !g_mapWorld) return;
    RainConstants k = {};
    memcpy(k.viewProj, viewProj, sizeof(k.viewProj));
    memcpy(k.cam, cam, sizeof(k.cam));
    k.time = fmodf(p.sky.cloudTime, 512);
    for (int i = 0; i < 3; ++i) k.colour[i] = p.sky.snow > 0.5f ? fog[i] * 2.0f + 0.22f : fog[i] * 1.7f + 0.10f;
    k.snow = p.sky.snow;
    k.mapAt[0] = g_at[0]; k.mapAt[1] = g_at[2];
    k.mapHalf = kHalf; k.mapTop = g_at[1] + kAbove; k.mapRange = kRange; k.mapSize = (float)kMapSize;
    k.pixel = 2 / ((p.proj[5] > 0.01f ? p.proj[5] : 1) * (height > 1 ? height : 1));
    ID3D12DescriptorHeap* heaps[] = {g_srv.Get()};
    cl->SetDescriptorHeaps(1, heaps);
    cl->SetGraphicsRootSignature(g_root.Get());
    cl->SetGraphicsRoot32BitConstants(0, sizeof(k) / 4, &k, 0);
    cl->SetGraphicsRootDescriptorTable(1, g_srv->GetGPUDescriptorHandleForHeapStart());
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->SetPipelineState(g_splashPso.Get());
    if (p.sky.snow < 0.5f) cl->DrawInstanced(6, (UINT)(kSplashes * p.sky.rain), 0, 0);
    cl->SetPipelineState(g_dropPso.Get());
    cl->DrawInstanced(6, (UINT)(kDrops * p.sky.rain), 0, 0);
}

void RainReset() {
    g_root.Reset(); g_mapPso.Reset(); g_dropPso.Reset(); g_splashPso.Reset(); g_map.Reset(); g_dsv.Reset(); g_srv.Reset();
    g_mapWorld = 0;
}
}  // namespace g2r
