// g2render.exe (x64): renders Gothic II's static world for ddraw.dll. Started as "g2render.exe <parent pid>" inside
// the parent's kill-on-close job; also exits when the parent process ends. Log: g2render.log next to the exe.
// Per frame request: (re)open the shared targets when ControlBlock::gen changes, load a new world when worldSeq
// changes, take new textures from the ring, render the packet, then ack. An ack means the packet's fenceSignal
// has been submitted.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "ipc/g2ipc.h"
#include "device.h"
#include "world.h"
#include "upscale.h"
#include "rt_scene.h"
#include "framegen.h"
#include "hd_pack.h"
#include "hd_textures.h"
#include "log.h"

static uint32_t Abilities() { return g2r::UpscaleAvailable() | g2r::FrameGenAvailable() << 2 | (g2r::RaysReady() ? 16u : 0u) | 32u | 64u; }   // ControlBlock::upscalers
static void Refuse(ControlBlock* c, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(c->message, sizeof(c->message), fmt, ap);
    va_end(ap);
    c->message[sizeof(c->message) - 1] = 0;
    MemoryBarrier();
    c->rendererState = -1;
    RLog("refused: %s", c->message);
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { RLog("usage: g2render.exe <parent pid>"); return 2; }
    const DWORD pid = (DWORD)wcstoul(argv[1], nullptr, 10);
    wchar_t name[64];
    swprintf(name, 64, L"Local\\g2r_%lu_map", pid);
    HANDLE map = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
    if (!map) { RLog("no section for pid %lu (error %lu)", pid, GetLastError()); return 3; }
    uint8_t* head = (uint8_t*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, kG2BlobOffset);
    if (!head) { RLog("MapViewOfFile failed (error %lu)", GetLastError()); return 3; }
    ControlBlock* c = (ControlBlock*)head;
    if (c->magic != G2IPC_MAGIC) { Refuse(c, "bad magic %08X", c->magic); return 4; }
    if (c->version != G2IPC_VERSION) {
        Refuse(c, "protocol version %u, g2render.exe speaks %u - reinstall both files", c->version, G2IPC_VERSION);
        return 4;
    }
    const uint64_t blobSize = c->blobSize;
    uint8_t* view = (uint8_t*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, (SIZE_T)(kG2BlobOffset + blobSize));
    if (!view) { Refuse(c, "cannot map the %llu MB blob (error %lu)", (unsigned long long)(blobSize >> 20), GetLastError()); return 3; }
    UnmapViewOfFile(head);
    c = (ControlBlock*)view;
    uint8_t* blob = view + kG2BlobOffset;
    const uint64_t worldOff = G2WorldRegionOffset(blobSize);
    uint8_t* worldRegion = blob + worldOff;
    const size_t worldCap = (size_t)(blobSize - worldOff);
    uint8_t* meshRing = blob + G2MeshRingOffset(blobSize);

    HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, pid);
    swprintf(name, 64, L"Local\\g2r_%lu_req", pid);
    HANDLE req = OpenEventW(SYNCHRONIZE, FALSE, name);
    swprintf(name, 64, L"Local\\g2r_%lu_ack", pid);
    HANDLE ack = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    if (!parent || !req || !ack) { Refuse(c, "cannot open parent/events (error %lu)", GetLastError()); return 5; }

    RLog("running for pid %lu, blob %llu MB", pid, (unsigned long long)(blobSize >> 20));
    MemoryBarrier();
    c->rendererState = 1;
    bool device = false;
    uint32_t openedGen = 0;
    HANDLE hs[2] = {parent, req};
    // Without a working device this process is of no use: it ends, and the game starts another (WorldFrame's Revive).
    auto endIfLost = [&](uint32_t seq) {
        if (!g2r::DeviceLost()) return;
        RLog("frame %u: the graphics card dropped our device (%08lX) - ending, so that the game starts a new g2render", seq,
             (unsigned long)g2r::Device()->GetDeviceRemovedReason());
        sprintf_s(c->message, "the graphics card dropped our device (%08lX)", (unsigned long)g2r::Device()->GetDeviceRemovedReason());
        _exit(6);
    };
    bool fence = false;
    auto setUp = [&] {
        const uint64_t luid = ((uint64_t)(uint32_t)c->adapterLuidHi << 32) | c->adapterLuidLo;
        device = g2r::InitDevice(luid);
        if (!device) return;
        wchar_t dir[MAX_PATH];
        GetModuleFileNameW(nullptr, dir, MAX_PATH);
        if (wchar_t* slash = wcsrchr(dir, L'\\')) *slash = 0;
        g2r::UpscaleInit(dir);
        g2r::FrameGenInit(dir);
        g2r::HdOpen((std::wstring(dir) + L"\\gothic_d3d12_hd").c_str());
        g2r::HdTexOpen((std::wstring(dir) + L"\\gothic_d3d12_hd").c_str());
        strncpy_s(c->fsrName, g2r::UpscaleName(g2r::UpscaleMode::Fsr), _TRUNCATE);
        MemoryBarrier();
        strncpy_s(c->frameGenNote, g2r::FrameGenNote(), _TRUNCATE);
        c->upscalers = Abilities();
    };
    for (;;) {
        DWORD w = WaitForMultipleObjects(2, hs, FALSE, device ? 1000 : 100);
        if (w == WAIT_OBJECT_0) { RLog("parent exited"); break; }
        static bool early = false;              // once, as soon as the card is known: the game is in its menu. If it fails, the first frame tries again
        if (!device && !early && *(volatile uint32_t*)&c->adapterLuidLo) { early = true; setUp(); }
        if (w == WAIT_TIMEOUT && device && g2r::LastSignal() > g2r::SharedFenceCompleted()) {
            // idle for a second while our last signal is still not complete: say what the queue is stuck on
            static uint64_t reported = 0;
            if (reported != g2r::LastSignal()) {
                reported = g2r::LastSignal();
                const HRESULT why = g2r::Device()->GetDeviceRemovedReason();
                RLog("idle: signal %llu not complete (fence at %llu), device %08lX", (unsigned long long)g2r::LastSignal(),
                     (unsigned long long)g2r::SharedFenceCompleted(), (unsigned long)why);
            }
        }
        endIfLost(c->rendererFrameDone);
        if (w != WAIT_OBJECT_0 + 1) continue;
        if (const uint32_t bs = *(volatile uint32_t*)&c->betweenSeq; bs != c->betweenDone) {   // Phase 2: ddraw.dll has a finished picture
            MemoryBarrier();
            c->betweenMade = device && g2r::RenderBetween(c->betweenMode, c->betweenWait, c->betweenSignal) ? 1 : 0;
            c->upscalers = Abilities();
            MemoryBarrier();
            c->betweenDone = bs;
            SetEvent(ack);
            if (*(volatile uint32_t*)&c->frameSeq == c->rendererFrameDone) continue;   // else one event stood for both
        }
        const uint32_t seq = *(volatile uint32_t*)&c->frameSeq;
        MemoryBarrier();
        FramePacket p;
        memcpy(&p, view + G2PacketOffset(seq), sizeof(p));
        const uint32_t gen = c->gen;
        if (gen && !fence) {
            if (!device) setUp();
            fence = device && g2r::OpenFence(pid);
            if (!fence) {   // right after a crash of the graphics driver another try can work
                RLog("no D3D12 device or shared fence - ending");
                strcpy_s(c->message, device ? "no shared fence" : "no D3D12 device");
                _exit(6);
            }
        }
        uint32_t drawnWorld = 0;
        if (device) {
            if (gen && gen != openedGen) {
                openedGen = gen;
                if (!g2r::OpenTargets(pid, gen, c->rtW, c->rtH)) RLog("frame %u: targets of generation %u not opened", seq, gen);
            }
            const uint32_t ws = *(volatile uint32_t*)&c->worldSeq;
            if (ws && ws != g2r::LoadedWorldSeq() && g2r::LoadWorld(worldRegion, worldCap)) g2r::WindowsBoth(c->windowBoth);
            LARGE_INTEGER q0, q1, q2, qf;
            QueryPerformanceCounter(&q0);
            g2r::ConsumeTextures(blob);
            g2r::ConsumeMeshes(meshRing);
            QueryPerformanceCounter(&q1);
            if (p.frameSeq == seq) {
                // draw only the world the packet asks for; an older one would composite the wrong level
                const bool current = p.worldSeq && p.worldSeq == g2r::LoadedWorldSeq();
                if (!current) { p.worldSeq = 0; }
                const VobInstance* inst = (const VobInstance*)(blob + G2InstanceSlotOffset(blobSize, p.frameSeq));
                if (g2r::RenderFrame(p, inst, blob + G2ModelSlotOffset(blobSize, p.frameSeq),
                                     (const PreviewInstance*)(blob + G2PreviewSlotOffset(blobSize, p.frameSeq)),
                                     blob + G2EffectSlotOffset(blobSize, p.frameSeq)) && current) drawnWorld = p.worldSeq;
                c->doorModels = g2r::DoorModels();
            }
            QueryPerformanceCounter(&q2);
            QueryPerformanceFrequency(&qf);
            static double texSum = 0, texMax = 0, drawSum = 0, drawMax = 0;
            static uint32_t timed = 0;
            const double tex = (q1.QuadPart - q0.QuadPart) * 1000.0 / qf.QuadPart, draw = (q2.QuadPart - q1.QuadPart) * 1000.0 / qf.QuadPart;
            texSum += tex; drawSum += draw;
            if (tex > texMax) texMax = tex;
            if (draw > drawMax) drawMax = draw;
            static uint32_t slowLogged = 0;   // stall diagnosis: a frame the graphics card took long over
            const double gpuMs = g2r::LastGpuFrameMs();
            uint64_t vmUse = 0, vmBudget = 0, vmSys = 0;
            if (gpuMs > 15.0 && slowLogged < 20) {
                ++slowLogged;
                g2r::VideoMemory(&vmUse, &vmBudget, &vmSys);
                RLog("frame %u: slow on the graphics card: %.1f ms (instances %u, models %u, previews %u); video memory %llu of %llu MB, "
                     "system memory %llu MB", seq, gpuMs, p.instanceCount, p.modelCount, p.previewCount, (unsigned long long)(vmUse >> 20),
                     (unsigned long long)(vmBudget >> 20), (unsigned long long)(vmSys >> 20));
            }
            if (++timed == 600) {
                const g2r::GpuStats gs = g2r::GpuFrameStats(true);
                g2r::VideoMemory(&vmUse, &vmBudget, &vmSys);
                RLog("frame %u: last 600 frames - textures avg %.2f max %.2f ms, draw recording avg %.2f max %.2f ms, graphics card "
                     "avg %.2f max %.2f ms; video memory %llu of %llu MB, system memory %llu MB", seq, texSum / timed, texMax,
                     drawSum / timed, drawMax, gs.frames ? gs.sumMs / gs.frames : 0.0, gs.maxMs, (unsigned long long)(vmUse >> 20),
                     (unsigned long long)(vmBudget >> 20), (unsigned long long)(vmSys >> 20));
                if (gs.frames) RLog("  of it: ray scene %.2f, solid things %.2f, probes %.2f, light %.2f, smoothing %.2f, the rest %.2f ms", gs.stepMs[0] / gs.frames, gs.stepMs[1] / gs.frames,
                                    gs.stepMs[2] / gs.frames, gs.stepMs[3] / gs.frames, gs.stepMs[4] / gs.frames, gs.stepMs[5] / gs.frames);
                texSum = texMax = drawSum = drawMax = 0;
                timed = 0;
            }
            endIfLost(seq);
        }
        if (device) c->upscalers = Abilities();   // one that stops working is known at once
        c->rendererWorldSeq = drawnWorld;
        MemoryBarrier();
        c->rendererFrameDone = seq;
        SetEvent(ack);
    }
    _exit(0);                                // at once: the loader and other threads still run, and there is nothing to save
}
