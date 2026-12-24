#include "device.h"
#include <dxgi1_6.h>
#include <wrl/client.h>
#include "log.h"
#include <vector>

using Microsoft::WRL::ComPtr;

namespace g2r {
namespace {
ComPtr<ID3D12Device> g_dev;
ComPtr<ID3D12CommandQueue> g_queue;
ComPtr<ID3D12Fence> g_fence;
ComPtr<IDXGIAdapter3> g_adapter3;
HANDLE g_event = nullptr;
uint64_t g_value = 0;
}  // namespace

bool InitDevice(uint64_t luid) {
    if (g_dev) return true;
    if (GetEnvironmentVariableW(L"G2R_DEBUG", nullptr, 0)) {   // developers: Microsoft's checks, reported on shutdown
        ComPtr<ID3D12Debug> d;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&d)))) d->EnableDebugLayer(); else RLog("no D3D12 debug layer on this PC");
    }
    ComPtr<IDXGIFactory4> f;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&f)))) { RLog("CreateDXGIFactory2 failed"); return false; }
    ComPtr<IDXGIAdapter1> adapter;
    if (luid) {
        LUID l = {(DWORD)(luid & 0xFFFFFFFFu), (LONG)(luid >> 32)};
        if (FAILED(f->EnumAdapterByLuid(l, IID_PPV_ARGS(&adapter)))) RLog("adapter LUID %016llX not found - using the default", (unsigned long long)luid);
    }
    if (!adapter) {
        ComPtr<IDXGIFactory6> f6;
        if (SUCCEEDED(f.As(&f6))) f6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
    }
    HRESULT hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&g_dev));
    if (FAILED(hr)) { RLog("D3D12CreateDevice failed %08lX", hr); return false; }
    if (adapter) {
        DXGI_ADAPTER_DESC1 ad;
        adapter->GetDesc1(&ad);
        RLog("adapter %ls", ad.Description);
        adapter.As(&g_adapter3);
    }
    D3D12_COMMAND_QUEUE_DESC qd = {D3D12_COMMAND_LIST_TYPE_DIRECT};
    if (FAILED(g_dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&g_queue))) ||
        FAILED(g_dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&g_fence)))) {
        RLog("queue/fence creation failed");
        g_dev.Reset();
        return false;
    }
    g_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return true;
}

void ShutdownDevice() {
    if (g_queue) WaitIdle();
    ComPtr<ID3D12InfoQueue> q;
    if (g_dev && SUCCEEDED(g_dev.As(&q))) {
        const UINT64 n = q->GetNumStoredMessages();
        RLog("D3D12 debug layer: %llu messages, the errors:", (unsigned long long)n);
        for (UINT64 i = 0; i < n; ++i) {
            SIZE_T len = 0;
            q->GetMessage(i, nullptr, &len);
            std::vector<char> b(len);
            if (SUCCEEDED(q->GetMessage(i, (D3D12_MESSAGE*)b.data(), &len)) && ((D3D12_MESSAGE*)b.data())->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) RLog("  %d: %.700s", (int)((D3D12_MESSAGE*)b.data())->ID, ((D3D12_MESSAGE*)b.data())->pDescription);
        }
    }
    g_fence.Reset();
    g_queue.Reset();
    g_dev.Reset();
    g_adapter3.Reset();
    if (g_event) { CloseHandle(g_event); g_event = nullptr; }
}

ID3D12Device* Device() { return g_dev.Get(); }
bool DeviceLost() { return g_dev && FAILED(g_dev->GetDeviceRemovedReason()); }
ID3D12CommandQueue* Queue() { return g_queue.Get(); }

uint64_t Signal() {
    g_queue->Signal(g_fence.Get(), ++g_value);
    return g_value;
}
void WaitFor(uint64_t v) {
    if (g_fence->GetCompletedValue() >= v) return;
    g_fence->SetEventOnCompletion(v, g_event);
    WaitForSingleObject(g_event, INFINITE);
}
void WaitIdle() { WaitFor(Signal()); }
bool VideoMemory(uint64_t* usage, uint64_t* budget, uint64_t* nonLocal) {
    if (!g_adapter3) return false;
    DXGI_QUERY_VIDEO_MEMORY_INFO local = {}, sys = {};
    if (FAILED(g_adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)) ||
        FAILED(g_adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &sys)))
        return false;
    *usage = local.CurrentUsage; *budget = local.Budget; *nonLocal = sys.CurrentUsage;
    return true;
}
}  // namespace g2r
