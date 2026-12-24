// g2render's D3D12 device: adapter chosen by LUID (the one ddraw.dll renders on), one direct queue, a local fence.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#include <stdint.h>

namespace g2r {
// luid 0: the high-performance adapter (what ddraw.dll's renderer picks). False if no D3D12 device.
bool InitDevice(uint64_t luid);
void ShutdownDevice();
ID3D12Device* Device();
bool DeviceLost();             // the graphics card dropped our device: nothing works any more, a new process is needed
ID3D12CommandQueue* Queue();
uint64_t Signal();             // local fence: signals the next value on the queue and returns it
void WaitFor(uint64_t value);  // CPU-waits for a value from Signal
void WaitIdle();
// This process's video memory: local usage and budget, and non-local (system memory) usage. False if unknown.
bool VideoMemory(uint64_t* usage, uint64_t* budget, uint64_t* nonLocal);
}  // namespace g2r
