#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <wrl/client.h>
#include "device.h"
#include "flies.h"
#include "fly_ps.h"
#include "fly_vs.h"
#include "motion.h"

using Microsoft::WRL::ComPtr;
namespace g2r {
namespace {
struct Constants { float viewProj[16], cam[3], time, strength, pixel, pad[2]; };   // flies.hlsl
ComPtr<ID3D12RootSignature> g_root;
ComPtr<ID3D12PipelineState> g_pso;
}  // namespace

bool FliesSetup(DXGI_FORMAT scene) {
    ID3D12Device* dev = Device();
    D3D12_ROOT_PARAMETER rp[2] = {};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rp[0].Constants.Num32BitValues = sizeof(Constants) / 4;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    D3D12_ROOT_SIGNATURE_DESC rs = {2, rp, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_NONE};
    ComPtr<ID3DBlob> blob, err;
    if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)) ||
        FAILED(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&g_root)))) return false;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC q = {};
    q.pRootSignature = g_root.Get();
    q.VS = {g_flyVS, sizeof(g_flyVS)};
    q.PS = {g_flyPS, sizeof(g_flyPS)};
    q.SampleMask = UINT_MAX;
    q.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    q.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    q.RasterizerState.DepthClipEnable = TRUE;
    q.DepthStencilState.DepthEnable = TRUE;
    q.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    q.BlendState.IndependentBlendEnable = TRUE;
    D3D12_RENDER_TARGET_BLEND_DESC& b = q.BlendState.RenderTarget[0];   // added
    b.BlendEnable = TRUE;
    b.SrcBlend = D3D12_BLEND_ONE; b.DestBlend = D3D12_BLEND_ONE; b.BlendOp = D3D12_BLEND_OP_ADD;
    b.SrcBlendAlpha = D3D12_BLEND_ZERO; b.DestBlendAlpha = D3D12_BLEND_ONE; b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    q.BlendState.RenderTarget[1] = b;
    q.BlendState.RenderTarget[1].BlendOp = D3D12_BLEND_OP_MAX;
    q.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    q.NumRenderTargets = 2;
    q.RTVFormats[0] = scene; q.RTVFormats[1] = kReactiveFormat;
    q.DSVFormat = DXGI_FORMAT_D32_FLOAT;
    q.SampleDesc.Count = 1;
    return SUCCEEDED(dev->CreateGraphicsPipelineState(&q, IID_PPV_ARGS(&g_pso)));
}

float FliesOut(const SkyState& s) {
    if (!s.on) return 0;
    const float t = (std::min)((std::max)((-0.05f - s.sunDir[1]) / 0.15f, 0.0f), 1.0f);
    return t * t * (3 - 2 * t) * (std::max)(0.0f, 1 - 4 * s.rain);
}

void FliesDraw(ID3D12GraphicsCommandList* cl, const FramePacket& p, const float cam[3], const float viewProj[16], float height, D3D12_GPU_VIRTUAL_ADDRESS at, uint32_t count) {
    const float out = FliesOut(p.sky);
    if (!count || out <= 0 || !g_pso) return;
    Constants k = {};
    memcpy(k.viewProj, viewProj, sizeof(k.viewProj));
    memcpy(k.cam, cam, sizeof(k.cam));
    k.time = fmodf(p.sky.cloudTime, 4096);
    k.strength = out;
    k.pixel = 2 / ((p.proj[5] > 0.01f ? p.proj[5] : 1) * (height > 1 ? height : 1));
    cl->SetGraphicsRootSignature(g_root.Get());
    cl->SetPipelineState(g_pso.Get());
    cl->SetGraphicsRoot32BitConstants(0, sizeof(k) / 4, &k, 0);
    cl->SetGraphicsRootShaderResourceView(1, at);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(6, count, 0, 0);
}
void FliesReset() { g_root.Reset(); g_pso.Reset(); }
}  // namespace g2r
