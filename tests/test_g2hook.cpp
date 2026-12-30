#include "../src/autotest.h"
#include "../src/sky_state.h"
// Unit tests for g2hook. Build: build_test.bat; run: build\test_g2hook.exe (exit code = failures).
#define WIN32_LEAN_AND_MEAN
#include <algorithm>
#include <windows.h>
#include <ddraw.h>
#include <stdio.h>
#include <string>
#include <string.h>
#include <stdint.h>
#include "common.h"
#include "build_id.h"
#include "hook.h"
#include "g2hook_init.h"
#include "engine_probe.h"
#include "dyn_lights.h"
#include "ray_vobs.h"
#include "window_state.h"
#include "painted_windows.h"
#include "g2_addresses.h"
#include "exports_resolve.h"
#include "crash_log.h"
#include "camera_trace.h"
#include "camera_smooth.h"
#include "frame_profile.h"
#include "d3d7_trace.h"
#include "renderer_mode.h"
#include "draw_origin.h"
#include "input_trace.h"
#include "input_gate.h"
#include "menu_art.h"
#include "settings.h"
#include "creature_range.h"
#include <array>
#include "cauldron.h"
#include "doors.h"
#include "experience.h"
#include "loot_armor.h"
#include "settings_screen.h"
#include "water_probe.h"
#include "model_probe.h"
#include "model_mesh.h"
#include "model_frame.h"
#include "diagonal.h"
#include "even_run.h"
#include "world_dump.h"
#include "world_extract.h"
#include "world_trees.h"
#include "texture_feed.h"
#include "vob_probe.h"
#include "vob_mesh.h"
#include "vob_frame.h"
#include "probe1e.h"
#include "world_frame.h"
#include "world_light.h"
#include <array>
#include <vector>
#include <deque>
#include <array>

static int g_fail = 0;
#define CHECK(e) do { if (!(e)) { printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); ++g_fail; } } while (0)
#define RUN(t) do { printf("%s\n", #t); t(); } while (0)

static std::string ReadFileStr(const std::wstring& path) {
    std::string s; FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return s;
    char buf[4096]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) s.append(buf, n);
    fclose(f); return s;
}

static std::wstring ExeDir() {
    wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring s(p); return s.substr(0, s.find_last_of(L"\\/") + 1);
}

static void test_identify_checksum() {
    CHECK(IdentifyChecksum(0x008A3E89) == ExeBuild::G2_26Fix);
    CHECK(IdentifyChecksum(0x008A3EA9) == ExeBuild::G2_26Fix4GB);
    CHECK(IdentifyChecksum(0x008AE133) == ExeBuild::Unknown);
}

static void test_unsupported_checksum_passthrough() {
    G2HookInitWithChecksum(0x008AE133);
    CHECK(HookCount() == 0);
    std::string log = ReadFileStr(std::wstring(ModuleDir()) + L"gothic_d3d12.log");
    CHECK(log.find("unsupported exe checksum 0x008AE133 - pass-through") != std::string::npos);
}

static void test_paths_from_module_dir() {
    wchar_t old[MAX_PATH]; GetCurrentDirectoryW(MAX_PATH, old);
    SetCurrentDirectoryW(L"C:\\Windows");
    CHECK(ExeDir() == ModuleDir());
    Log("path test line");
    std::string log = ReadFileStr(ExeDir() + L"gothic_d3d12.log");
    CHECK(log.find("path test line") != std::string::npos);
    SetCurrentDirectoryW(old);
}

static int g_devices = 0;
static BOOL WINAPI CountDev(GUID*, LPSTR, LPSTR, LPVOID, HMONITOR) { ++g_devices; return TRUE; }

static void test_forwarding_resolves_all_exports() {
    // build\fwd\ddraw.dll (ours) + build\fwd\ddraw_gog.dll (copy of GOG's), prepared by build_test.bat
    HMODULE m = LoadLibraryW((ExeDir() + L"fwd\\ddraw.dll").c_str());
    CHECK(m != nullptr);
    if (!m) return;
    const char* names[] = {"AcquireDDThreadLock", "CompleteCreateSysmemSurface", "D3DParseUnknownCommand",
        "DDInternalLock", "DDInternalUnlock", "DirectDrawCreate", "DirectDrawCreateClipper", "DirectDrawCreateEx",
        "DirectDrawEnumerateA", "DirectDrawEnumerateExA", "DirectDrawEnumerateExW", "DirectDrawEnumerateW",
        "DllGetClassObject", "ReleaseDDThreadLock"};
    for (const char* n : names) {
        bool ok = GetProcAddress(m, n) != nullptr;
        if (!ok) printf("  missing export %s\n", n);
        CHECK(ok);
    }
    auto en = (HRESULT(WINAPI*)(LPDDENUMCALLBACKEXA, LPVOID, DWORD))GetProcAddress(m, "DirectDrawEnumerateExA");
    CHECK(en && en(CountDev, nullptr, 0) == DD_OK);
    CHECK(g_devices >= 1);
    std::string log = ReadFileStr(ExeDir() + L"fwd\\gothic_d3d12.log");
    CHECK(log.find("exe checksum 0x") != std::string::npos);
}

// Review Important 2: with neither GOG's nor the system ddraw providing an export, the stub jumped to 0.
static void test_missing_exports_fail_cleanly() {
    void* fn[kExportCount];
    ResolveExports(nullptr, nullptr, fn);
    for (int i = 0; i < kExportCount; ++i) CHECK(fn[i] != nullptr);
    auto create = (HRESULT(WINAPI*)(GUID*, void**, IUnknown*))fn[5];        // DirectDrawCreate, 12 bytes
    void* dd = (void*)1;
    CHECK(create(nullptr, &dd, nullptr) == (HRESULT)0x80004005);
    auto createEx = (HRESULT(WINAPI*)(GUID*, void**, REFIID, IUnknown*))fn[7];   // DirectDrawCreateEx, 16 bytes
    CHECK(createEx(nullptr, &dd, IID_IUnknown, nullptr) == (HRESULT)0x80004005);
    // every stub must pop exactly its export's argument bytes: ESP is the same before and after
    for (int i = 0; i < kExportCount; ++i) {
        void* f = fn[i];
        int words = kExportArgBytes[i] / 4;
        uintptr_t before, after;
        __asm {
            mov before, esp
            mov ecx, words
        push_args:
            test ecx, ecx
            jz call_it
            push 0
            dec ecx
            jmp push_args
        call_it:
            call f
            mov after, esp
            mov esp, before
        }
        if (before != after) printf("  %s pops %d bytes, expected %d\n", kExportNames[i],
                                    (int)(after - before) + kExportArgBytes[i], kExportArgBytes[i]);
        CHECK(before == after);
    }
}

// Session 2 left an unexplained exit with no WER record: serious exceptions must reach our log.
static void RaiseHandledAccessViolation() {
    __try { *(volatile int*)8 = 1; } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// Session 1C-5: the game hung at the end of a conversation (music kept playing) and left nothing in the log. A watchdog
// reports where the main thread is when no frame was presented for 5 s, then every 10 s, at most 3 times, and only
// while the game is the front window (in the background it is paused on purpose).
static void test_profile_line_averages_per_frame() {
    double sums[kProfStages] = {};
    sums[kProfPresent] = 200; sums[kProfTexFeed] = 50;
    const std::string l = ProfileLine(sums, 100, 1000, "tracked 7");
    CHECK(l.find("profile: 100 frames, frame avg 10.00 ms") == 0);
    CHECK(l.find("present 2.000") != std::string::npos && l.find("texfeed 0.500") != std::string::npos);
    CHECK(l.find("| tracked 7") != std::string::npos);
}

static void test_code_return_candidates_keep_only_the_range() {
    // session 1C-7: the hang stack showed only system DLLs; the game's own frames are what tell where it waits
    const uintptr_t stack[] = {0x10, 0x00401000, 0x76001234, 0x0040FFFF, 0x00410000, 0x00405555, 0x00400FFF};
    uintptr_t out[2] = {};
    CHECK(CodeReturnCandidates(stack, 7, 0x00401000, 0x00410000, out, 2) == 2);
    CHECK(out[0] == 0x00401000 && out[1] == 0x0040FFFF);   // in order, end exclusive, capped at max
    CHECK(CodeReturnCandidates(stack, 7, 0x00500000, 0x00600000, out, 2) == 0);
}

// ---- camera trace (camera bob work: what the camera really does while walking)
struct FakeCamera {
    alignas(4) uint8_t cam[0x930] = {};
    alignas(4) uint8_t vob[0x120] = {};
    FakeCamera() { const uint32_t v = (uint32_t)(uintptr_t)vob; memcpy(cam + 0x920, &v, 4); }
    void Pose(float x, float y, float z, float atY) {
        float t[16] = {1, 0, 0, x,  0, 1, atY, y,  0, 0, 1, z,  0, 0, 0, 1};
        memcpy(vob + 0x3C, t, sizeof(t));
    }
};
static void test_camera_trace_reads_camera_vob() {
    FakeCamera c;
    c.Pose(10, 175.5f, -30, -0.25f);
    CameraTraceReset();
    CHECK(CameraTraceSample(c.cam, nullptr, 1.5, nullptr));
    std::string csv = CameraTraceCsv();
    CHECK(csv.find("t,camX,camY,camZ,atX,atY,atZ,upX,upY,upZ,playerY,camVob") == 0);
    CHECK(csv.find("1.50000,10.00,175.50,-30.00,0.0000,-0.2500,1.0000,0.0000,1.0000,0.0000,,") != std::string::npos);
    uint8_t* none[1] = {nullptr};   // a camera without a connected vob is skipped
    alignas(4) uint8_t empty[0x930] = {};
    CHECK(!CameraTraceSample(empty, nullptr, 2.0, nullptr));
    (void)none;
}
static void test_camera_trace_keeps_last_samples() {
    FakeCamera c;
    CameraTraceReset();
    for (int i = 0; i < kCameraTraceSamples + 100; ++i) { c.Pose(0, (float)i, 0, 0); CameraTraceSample(c.cam, nullptr, i * 0.01, nullptr); }
    std::string csv = CameraTraceCsv();
    size_t rows = 0;
    for (char ch : csv) rows += ch == '\n';
    CHECK(rows == (size_t)kCameraTraceSamples + 1);              // header + the last samples
    CHECK(csv.find(",100.00,") != std::string::npos && csv.find(",99.00,") == std::string::npos);
}

// ---- diagonal movement probe (input_trace)
struct DiEvent { uint32_t ofs, data, time, seq; };   // DIDEVICEOBJECTDATA (DirectInput 7, 16 bytes)
static void test_input_keyboard_state_lists_held_keys() {
    InputTraceReset();
    uint8_t k[256] = {};
    k[0x11] = 0x80; k[0x20] = 0x80; k[0x30] = 0x01;   // W, D held; low bit alone is not "down"
    InputNoteKeyboardState(k, sizeof(k));
    InputFrame f = InputTake();
    CHECK(f.nHeld == 2 && f.held[0] == 0x11 && f.held[1] == 0x20);
    InputNoteKeyboardState(k, 16);                     // wrong size: ignored, state kept
    CHECK(InputTake().nHeld == 2);
}
static void test_input_keyboard_events_track_down_up() {
    InputTraceReset();
    DiEvent e[3] = {{0x11, 0x80, 0, 1}, {0x1E, 0x80, 0, 2}, {0x11, 0x00, 0, 3}};   // W down, A down, W up
    InputNoteKeyboardEvents(e, sizeof(DiEvent), 3);
    InputFrame f = InputTake();
    CHECK(f.nHeld == 1 && f.held[0] == 0x1E);
    uint8_t big[20 * 2] = {};                          // DirectInput 8 sized records (20 bytes) also read
    DiEvent d = {0x20, 0x80, 0, 4};
    memcpy(big, &d, sizeof(d));
    InputNoteKeyboardEvents(big, 20, 1);
    CHECK(InputTake().nHeld == 2);
}
static void test_input_mouse_state_sums_deltas() {
    InputTraceReset();
    int32_t m[4] = {5, -2, 0, 0};
    ((uint8_t*)&m[3])[0] = 0x80;                       // button 0
    InputNoteMouseState(m, 16);
    int32_t m2[5] = {7, 1, 0, 0, 0};
    ((uint8_t*)&m2[3])[1] = 0x80;                      // DIMOUSESTATE2: button 1
    InputNoteMouseState(m2, 20);
    InputFrame f = InputTake();
    CHECK(f.dx == 12 && f.dy == -1 && f.buttons == 2);
    CHECK(InputTake().dx == 0);                        // summed since the last take
}
static void test_input_mouse_events_sum_deltas() {
    InputTraceReset();
    DiEvent e[3] = {{0, (uint32_t)-3, 0, 1}, {4, 2, 0, 2}, {12, 0x80, 0, 3}};   // X -3, Y +2, button 0 down
    InputNoteMouseEvents(e, sizeof(DiEvent), 3);
    InputFrame f = InputTake();
    CHECK(f.dx == -3 && f.dy == 2 && f.buttons == 1);
}
static void test_input_ignores_null_buffers() {
    InputTraceReset();
    InputNoteKeyboardEvents(nullptr, sizeof(DiEvent), 5);   // a peek/flush call
    InputNoteMouseEvents(nullptr, sizeof(DiEvent), 5);
    InputNoteKeyboardState(nullptr, 256);
    InputNoteMouseState(nullptr, 16);
    InputFrame f = InputTake();
    CHECK(f.nHeld == 0 && f.dx == 0 && f.buttons == 0);
}
static void test_camera_trace_records_hero_and_input() {
    FakeCamera c;
    c.Pose(10, 175.5f, -30, -0.25f);
    alignas(4) uint8_t hero[0x120] = {};
    float t[16] = {};
    t[3] = 100; t[7] = 20; t[11] = -50;               // position
    t[2] = 0.6f; t[10] = 0.8f;                        // at (forward) x, z
    memcpy(hero + 0x3C, t, sizeof(t));
    InputFrame in = {};
    in.held[0] = 0x11; in.held[1] = 0x20; in.nHeld = 2; in.dx = -7; in.dy = 3; in.buttons = 1;
    CameraTraceReset();
    CHECK(CameraTraceSample(c.cam, hero, 1.5, &in));
    std::string csv = CameraTraceCsv();
    CHECK(csv.find("playerY,camVob,playerX,playerZ,heroAtX,heroAtZ,keys,mdx,mdy,mbtn,ani,aniFrame\n") != std::string::npos);
    CHECK(csv.find(",100.00,-50.00,0.6000,0.8000,11 20,-7,3,1,,\n") != std::string::npos);
}

static void test_hero_dump_writes_hero_bytes() {
    static uint8_t hero[kHeroDumpBytes];
    for (unsigned i = 0; i < kHeroDumpBytes; ++i) hero[i] = (uint8_t)(i * 7);
    wchar_t path[MAX_PATH];
    GetTempPathW(MAX_PATH, path);
    wcscat_s(path, L"g2hook_hero_test.bin");
    CHECK(HeroDumpWrite(hero, path));
    FILE* f = nullptr;
    _wfopen_s(&f, path, L"rb");
    CHECK(f != nullptr);
    if (!f) return;
    static uint8_t back[kHeroDumpBytes + 1];
    const size_t n = fread(back, 1, sizeof(back), f);
    fclose(f);
    DeleteFileW(path);
    CHECK(n == kHeroDumpBytes && memcmp(back, hero, kHeroDumpBytes) == 0);
    CHECK(!HeroDumpWrite(nullptr, path));
}
// ---- camera bob removal (camera_smooth)
static float RunSmooth(Smooth2* s, float (*raw)(float), float seconds, float settle, float* pp, float* worst,
                       float tau, float catchUp, float snap) {
    const float dt = 1.0f / 144;
    float lo = 1e9f, hi = -1e9f, out = 0;
    for (float t = 0; t < seconds; t += dt) {
        out = Smooth2Step(s, raw(t), dt, tau, catchUp, snap);
        if (worst && fabsf(out - raw(t)) > *worst) *worst = fabsf(out - raw(t));
        if (t >= settle) { lo = out < lo ? out : lo; hi = out > hi ? out : hi; }
    }
    if (pp) *pp = hi - lo;
    return out;
}
static float PitchBob(float t) { return -8 + 0.3f * sinf(6.2831853f * 2.5f * t); }
static float PitchStop(float t) { return t < 1 ? -8.0f : -14.0f; }
static float HeightBob(float t) { return 150 + 1.0f * sinf(6.2831853f * 2.5f * t); }

static void test_cam_smooth_removes_step_bob() {
    Smooth2 s = {};
    float pp = 0;
    RunSmooth(&s, PitchBob, 6, 3, &pp, nullptr, 4, 0.5f, 10);
    printf("  pitch bounce 0.600 deg -> %.3f\n", pp);
    CHECK(pp <= 0.6f * 0.12f);
    Smooth2 h = {};
    RunSmooth(&h, HeightBob, 6, 3, &pp, nullptr, 4, 1.5f, 150);
    CHECK(pp <= 2.0f * 0.12f);
}
static float MouseTilt(float t) { return t < 1 ? 0.0f : t < 2 ? 30 * (t - 1) : 30.0f; }   // 30 deg/s mouse look
static void test_cam_smooth_catches_up() {
    // session CB-3: the camera stayed tilted after slopes and lagged mouse look (up to 4 deg behind) - elastic now
    Smooth2 s = {};
    float worst = 0;
    RunSmooth(&s, MouseTilt, 2.5f, 9, nullptr, &worst, 4, 0.5f, 10);
    printf("  30 deg/s mouse tilt: worst lag %.2f deg\n", worst);
    CHECK(worst <= 1.2f);
    Smooth2 t = {};
    const float dt = 1.0f / 144;
    for (int i = 0; i < 144; ++i) Smooth2Step(&t, -8, dt, 4, 0.5f, 10);
    float out = 0;
    for (int i = 0; i < 15; ++i) out = Smooth2Step(&t, -14, dt, 4, 0.5f, 10);   // a 6 deg change (stopping)
    CHECK(fabsf(out - -14) <= 0.1f);         // back in place within ~0.1 s
}
static void test_cam_smooth_snaps() {
    Smooth2 s = {};
    RunSmooth(&s, PitchBob, 1, 9, nullptr, nullptr, 4, 0.5f, 10);
    CHECK(Smooth2Step(&s, 30, 1.0f / 144, 4, 0.5f, 10) == 30);    // camera cut
    CHECK(Smooth2Step(&s, 31, 1.0f / 144, 4, 0.5f, 10) != 31);    // smoothing again
    CHECK(Smooth2Step(&s, -5, 1.0f, 4, 0.5f, 10) == -5);          // pause / alt-tab
}
static float TiltDuringClimb(float t) { return t < 1 ? -8.0f : -8 + 20 * (t - 1); }   // 20 deg/s for 0.5 s
static void test_cam_smooth_no_jolt_when_lagging() {
    // session CB-2: climbing felt choppy - a hard clamp turns the follow speed on and off in one frame
    Smooth2 s = {};
    const float dt = 1.0f / 144;
    float prev = 0, prevV = 0, worstChange = 0;
    for (int i = 0; i < 144 * 2; ++i) {
        const float t = i * dt, out = Smooth2Step(&s, t < 1.5f ? TiltDuringClimb(t) : 2.0f, dt, 4, 0.5f, 10);
        const float v = out - prev;
        if (i > 1 && fabsf(v - prevV) > worstChange) worstChange = fabsf(v - prevV);
        prev = out; prevV = v;
    }
    printf("  worst frame-to-frame change of tilt speed %.4f deg (raw 0.139)\n", worstChange);
    CHECK(worstChange <= 0.139f / 2);         // smoother than the game's own camera at the start and end of the climb
}
static void test_cam_smooth_holds_when_no_time_passed() {
    // session CB-2: a frame with dt = 0 (coarse clock) was treated as a cut and jumped to the raw value
    Smooth2 s = {};
    RunSmooth(&s, PitchBob, 1, 9, nullptr, nullptr, 4, 0.5f, 10);
    const float held = Smooth2Step(&s, -7, 1.0f / 144, 4, 0.5f, 10);
    CHECK(Smooth2Step(&s, -6, 0, 4, 0.5f, 10) == held);
}
static void Yaw(float m[16], float yawDeg, float pitchDeg) {   // a camera pose: yaw about Y, then pitch
    const float y = yawDeg * 0.0174533f, p = pitchDeg * 0.0174533f;
    const float at[3] = {sinf(y) * cosf(p), sinf(p), cosf(y) * cosf(p)};
    const float right[3] = {cosf(y), 0, -sinf(y)};
    const float up[3] = {at[1] * right[2] - at[2] * right[1], at[2] * right[0] - at[0] * right[2], at[0] * right[1] - at[1] * right[0]};
    for (int k = 0; k < 3; ++k) { m[k * 4 + 0] = right[k]; m[k * 4 + 1] = up[k]; m[k * 4 + 2] = at[k]; }
    m[3] = 10; m[7] = 150; m[11] = -20; m[12] = m[13] = m[14] = 0; m[15] = 1;
}
static void test_cam_set_pitch_keeps_right_and_position() {
    float m[16], o[16];
    Yaw(m, 35, -8);
    memcpy(o, m, sizeof(m));
    CHECK(fabsf(CamPitchDeg(m) - -8) < 0.01f);
    CamSetPitch(m, -11.5f);
    CHECK(fabsf(CamPitchDeg(m) - -11.5f) < 0.01f);
    for (int k = 0; k < 3; ++k) { CHECK(fabsf(m[k * 4] - o[k * 4]) < 1e-5f); CHECK(m[k * 4 + 3] == o[k * 4 + 3]); }
    float dot = 0, la = 0, lu = 0;
    for (int k = 0; k < 3; ++k) { dot += m[k * 4 + 1] * m[k * 4 + 2]; la += m[k * 4 + 2] * m[k * 4 + 2]; lu += m[k * 4 + 1] * m[k * 4 + 1]; }
    CHECK(fabsf(dot) < 1e-4f && fabsf(la - 1) < 1e-4f && fabsf(lu - 1) < 1e-4f);
    Yaw(m, 35, -8);
    float a = 0;
    for (int k = 0; k < 3; ++k) a += m[k * 4 + 2] * o[k * 4 + 2];
    CHECK(fabsf(a - 1) < 1e-5f);             // yaw untouched: same at as the original pose
}
// What the view is built from: the camera vob as zCCamera::Activate sees it (DM-7).
static void ViewSeen(FakeCamera& c, float out[16]) {
    CameraActivateBegin(c.cam);
    memcpy(out, c.vob + 0x3C, 16 * sizeof(float));
    CameraActivateEnd();
}
static void test_camera_view_swap_nests() {
    // DM-12: the whole zCBspTree::Render holds our view (effects read the camera vob while drawn); the Activates
    // inside it must not undo that, and the end restores exactly the engine's camera.
    FakeCamera c;
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 150, 0, 0, 1, -300, 0, 0, 0, 1};
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothEnable(false);
    CameraSetDiagonalOffset(-70, 12, -30, 3);
    CameraSmoothBefore(c.cam, 9000000000LL, 1000000);
    CHECK(CameraActivateBegin(c.cam));          // draw phase
    CameraActivateBegin(c.cam);                 // an Activate inside it
    CameraActivateEnd();
    float seen[16];
    memcpy(seen, c.vob + 0x3C, sizeof(seen));
    CHECK(fabsf(seen[3] + 70) < 0.01f && fabsf(seen[7] - 162) < 0.01f);   // still our view
    CameraActivateEnd();
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);                       // the engine's camera
    CameraSmoothAfter();
}
static void test_camera_view_swapped_only_during_activate() {
    // DM-7: inside zCWorld::Render the engine draws with the first Activate's view, then moves its camera from the vob
    // and activates again. Our camera must be in the vob only during Activate, never when the engine moves it.
    FakeCamera c;
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 150, 0, 0, 1, -300, 0, 0, 0, 1};
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothEnable(false);
    CameraSetDiagonalOffset(-70, 12, -30, 3);
    CameraSmoothBefore(c.cam, 8000000000LL, 1000000);
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);          // not written before the view is built
    float seen[16];
    CameraActivateBegin(c.cam);
    memcpy(seen, c.vob + 0x3C, sizeof(seen));
    CameraActivateEnd();
    CHECK(fabsf(seen[3] + 70) < 0.01f && fabsf(seen[7] - 162) < 0.01f && fabsf(CamPitchDeg(seen) - 3) < 0.01f);
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);          // the engine's camera again, before its camera logic
    float moved[16];
    memcpy(moved, m, sizeof(m));
    moved[11] += 5;                                          // the engine's camera logic moves it
    memcpy(c.vob + 0x3C, moved, sizeof(moved));
    CameraActivateBegin(c.cam);                              // second Activate: still our view
    memcpy(seen, c.vob + 0x3C, sizeof(seen));
    CameraActivateEnd();
    CHECK(fabsf(seen[3] + 70) < 0.01f && fabsf(seen[7] - 162) < 0.01f);
    CHECK(memcmp(c.vob + 0x3C, moved, sizeof(moved)) == 0);  // the engine's move is kept as it made it
    CameraSmoothAfter();
    CHECK(memcmp(c.vob + 0x3C, moved, sizeof(moved)) == 0);
    // after the world render (focus names, effects re-activate the camera): still this frame's view, so labels and
    // particles line up with the world; the engine's camera restored straight after
    CameraActivateBegin(c.cam);
    memcpy(seen, c.vob + 0x3C, sizeof(seen));
    CameraActivateEnd();
    CHECK(fabsf(seen[3] + 70) < 0.01f && fabsf(seen[7] - 162) < 0.01f);
    CHECK(memcmp(c.vob + 0x3C, moved, sizeof(moved)) == 0);
    CameraSmoothBefore(c.cam, 8000000000LL + 5000, 1000000);   // next frame, nothing to change: no swap any more
    CameraActivateBegin(c.cam);
    CHECK(memcmp(c.vob + 0x3C, moved, sizeof(moved)) == 0);
    CameraActivateEnd();
    CameraSmoothAfter();
    FakeCamera other;
    other.Pose(1, 2, 3, 0);
    float o0[16];
    memcpy(o0, other.vob + 0x3C, sizeof(o0));
    CameraSetDiagonalOffset(-70, 12, -30, 3);
    CameraSmoothBefore(c.cam, 8000000000LL + 10000, 1000000);
    CameraActivateBegin(other.cam);                          // another camera (an item preview): untouched
    CHECK(memcmp(other.vob + 0x3C, o0, sizeof(o0)) == 0);
    CameraActivateEnd();
    CameraSmoothAfter();
}
// Running down a slope at 25 to 28 ms a frame: the smoothed height falls evenly, not fast and slow by turns.
static void test_smooth_height_is_even_on_a_slope_at_40_fps() {
    Smooth2 s = {};
    float y = 0, last = 0, lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 120; ++i) {
        const float dt = i & 1 ? 0.028f : 0.025f;
        y -= 150 * dt;
        const float out = Smooth2Step(&s, y, dt, 4, 6, 200), v = (last - out) / dt;
        if (i > 60) { lo = fminf(lo, v); hi = fmaxf(hi, v); }
        last = out;
    }
    printf("  down a slope at 150 cm/s: smoothed %.0f to %.0f cm/s, %.1f cm behind\n", lo, hi, last - y);
    CHECK(lo > 135 && hi < 165 && last - y > 3 && last - y < 25);
}
static void test_camera_smooth_restores_the_vob() {
    FakeCamera c;
    float m[16];
    Yaw(m, 20, -8);
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothEnable(true);
    const long long f = 1000000;             // ticks per second
    CameraSmoothBefore(c.cam, 5000000000LL, f);   // first frame: snaps, unchanged (a large tick count, as in game)
    CameraSmoothAfter();
    Yaw(m, 20, -8.3f); m[7] = 151;           // the head bounced
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothBefore(c.cam, 5000000000LL + f / 144, f);
    float seen[16];
    ViewSeen(c, seen);
    CHECK(fabsf(seen[7] - 151) > 0.5f);                          // the render sees a smoothed height ...
    CHECK(fabsf(CamPitchDeg(seen) - -8.3f) > 0.1f);              // ... and pitch
    CameraSmoothAfter();
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);              // restored exactly afterwards
    CameraSmoothBefore(c.cam, 5000000000LL + 2 * f / 144, f);
    float moved[16];
    Yaw(moved, 90, 0); moved[7] = 400;                           // the engine moved the camera during the render
    memcpy(c.vob + 0x3C, moved, sizeof(moved));
    CameraSmoothAfter();
    CHECK(memcmp(c.vob + 0x3C, moved, sizeof(moved)) == 0);      // its write is kept
    CameraSmoothEnable(false);
}

static void test_cam_smooth_recovers_from_nan() {
    // final review I2: a NaN from the engine must not stick in the filter (NaN never compares > snap)
    Smooth2 s = {};
    RunSmooth(&s, PitchBob, 1, 9, nullptr, nullptr, 4, 0.5f, 10);
    const float nan = sqrtf(-1.0f);
    CHECK(isnan(Smooth2Step(&s, nan, 1.0f / 144, 4, 0.5f, 10)));    // passed through, not stored
    CHECK(Smooth2Step(&s, 12, 1.0f / 144, 4, 0.5f, 10) == 12);      // next finite value: snaps, filter is clean
    CHECK(Smooth2Step(&s, 12.2f, 1.0f / 144, 4, 0.5f, 10) != 12.2f); // and smooths again
}
static void test_camera_smooth_leaves_a_nan_camera_alone() {
    FakeCamera c;
    float m[16];
    Yaw(m, 20, -8);
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothEnable(true);
    const long long f = 1000000;
    CameraSmoothBefore(c.cam, 5000000000LL, f);
    CameraSmoothAfter();
    m[7] = sqrtf(-1.0f);                                          // the engine handed us a broken camera
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothBefore(c.cam, 5000000000LL + f / 144, f);
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);              // not written
    CameraSmoothAfter();
    Yaw(m, 20, -8.3f); m[7] = 151;
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothBefore(c.cam, 5000000000LL + 2 * f / 144, f);
    float seen[16];
    ViewSeen(c, seen);
    CHECK(seen[7] == seen[7] && fabsf(seen[7] - 151) < 200);    // finite afterwards
    CameraSmoothAfter();
    CameraSmoothEnable(false);
}

static void test_camera_yaw_correction_for_one_render() {
    // diagonal running: the rendered camera is turned about the hero, then given back to the game
    FakeCamera c;
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 150, 0, 0, 1, -300, 0, 0, 0, 1};   // 300 behind (0, 0), facing +z
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothEnable(false);                     // works without [Camera] SmoothVertical too
    CameraSetYawCorrection(-45, 0, 0);
    CameraSmoothBefore(c.cam, 5000000000LL, 1000000);
    float seen[16];
    ViewSeen(c, seen);
    CHECK(fabsf(VobYawDeg(seen) + 45) < 0.01f);
    CHECK(fabsf(sqrtf(seen[3] * seen[3] + seen[11] * seen[11]) - 300) < 0.01f && seen[7] == 150);
    CameraSmoothAfter();
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);   // restored
    CameraSmoothBefore(c.cam, 5000000000LL + 10000, 1000000);   // the correction lasts one render only
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);
    CameraSmoothAfter();
}
static void test_camera_diagonal_offset_for_one_render() {
    // diagonal running: the rendered camera is moved by (dx, dz) and its pitch changed, then given back to the game
    FakeCamera c;
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 150, 0, 0, 1, -300, 0, 0, 0, 1};
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothEnable(false);
    CameraSetDiagonalOffset(-70, 12, -30, 3);
    CameraSmoothBefore(c.cam, 6000000000LL, 1000000);
    float seen[16];
    ViewSeen(c, seen);
    CHECK(fabsf(seen[3] + 70) < 0.01f && fabsf(seen[11] + 330) < 0.01f && fabsf(seen[7] - 162) < 0.01f);
    CHECK(fabsf(CamPitchDeg(seen) - 3) < 0.01f);
    CameraSmoothAfter();
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);   // restored
    CameraSmoothBefore(c.cam, 6000000000LL + 10000, 1000000);   // one render only
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);
    CameraSmoothAfter();
    CameraSetDiagonalOffset(NAN, 0, 0, 0);               // never writes a broken value
    CameraSmoothBefore(c.cam, 6000000000LL + 20000, 1000000);
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);
    CameraSmoothAfter();
}
static void test_camera_stays_in_the_head() {
    // first person: the game's camera falls half a metre behind a running hero; the picture's stays with them
    FakeCamera c;
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 150, 0, 0, 1, -300, 0, 0, 0, 1};
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothEnable(false);
    CameraSetYawCorrection(-45, 20, -250);
    CameraSetDiagonalOffset(-70, 12, -30, 3);      // meant for a camera behind the hero
    CameraHoldAt(20, -250);
    CameraSmoothBefore(c.cam, 7000000000LL, 1000000);
    float seen[16];
    ViewSeen(c, seen);
    CHECK(fabsf(seen[3] - 20) < 0.01f && fabsf(seen[11] + 250) < 0.01f && fabsf(seen[7] - 150) < 0.01f);
    CHECK(fabsf(CamPitchDeg(seen)) < 0.01f && fabsf(VobYawDeg(seen) + 45) < 0.01f);
    CameraSmoothAfter();
    CHECK(memcmp(c.vob + 0x3C, m, sizeof(m)) == 0);   // restored
    CameraSmoothBefore(c.cam, 7000000000LL + 10000, 1000000);   // one render only
    ViewSeen(c, seen);
    CHECK(memcmp(seen, m, sizeof(m)) == 0);
    CameraSmoothAfter();
    CameraHoldAt(NAN, 0);
    CameraSmoothBefore(c.cam, 7000000000LL + 20000, 1000000);
    ViewSeen(c, seen);
    CHECK(memcmp(seen, m, sizeof(m)) == 0);
    CameraSmoothAfter();
}
static void test_camera_flight_is_not_held_in_the_head() {   // a scene's camera takes over without a change of mode
    float hero[16] = {1, 0, 0, 100, 0, 1, 0, 0, 0, 0, 1, 200, 0, 0, 0, 1}, cam[16];
    const auto near_ = [&](float x, float y, float z) { memcpy(cam, hero, sizeof(cam)); cam[3] += x; cam[7] += y; cam[11] += z; return CameraNearHead(cam, hero); };
    CHECK(near_(0, 81, 0) && near_(35, 74, -40) && near_(-60, 85, 60));   // standing, running, faster
    CHECK(!near_(300, 81, 0) && !near_(0, 81, -200) && !near_(0, 600, 0) && !near_(NAN, 81, 0));
}
static void test_camera_mode_is_first_person() {
    uint8_t ai[0x300] = {};
    CHECK(!CameraInHead(nullptr) && !CameraInHead(ai));          // no name yet
    const auto mode = [&](const char* s) { *(const char**)(ai + 0x274) = s; *(uint32_t*)(ai + 0x278) = (uint32_t)strlen(s); return CameraInHead(ai); };
    CHECK(mode("CAMMODFIRSTPERSON") && !mode("CAMMODNORMAL") && !mode("CAMMODFIRSTPERSONX") && !mode("CAMMODFIRST"));
    *(uintptr_t*)(ai + 0x274) = 8;                               // unreadable
    *(uint32_t*)(ai + 0x278) = 17;
    CHECK(!CameraInHead(ai));
}
static void test_camera_diagonal_offset_never_reaches_the_game_camera() {
    // DM-6: the engine moves the camera during the render, starting from the corrected one. The correction must be
    // taken back out of what it wrote, or it is added again every frame (camera 23 m behind, looking up 20 deg).
    FakeCamera c;
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 150, 0, 0, 1, -300, 0, 0, 0, 1};
    memcpy(c.vob + 0x3C, m, sizeof(m));
    CameraSmoothEnable(false);
    for (int frame = 0; frame < 50; ++frame) {
        CameraSetDiagonalOffset(-70, 12, -30, 3);
        CameraSmoothBefore(c.cam, 7000000000LL + frame * 7000, 1000000);
        float w[16];
        memcpy(w, c.vob + 0x3C, sizeof(w));
        w[11] += 2;                                     // the engine's own camera step during the render
        memcpy(c.vob + 0x3C, w, sizeof(w));
        CameraSmoothAfter();
    }
    float g[16], seen[16];
    memcpy(g, c.vob + 0x3C, sizeof(g));                // the game's own camera
    CHECK(fabsf(g[3]) < 0.1f);                          // no sideways drift kept
    CHECK(fabsf(g[11] - (-300 + 100)) < 0.1f);          // only the engine's 50 steps of 2 cm
    CHECK(fabsf(g[7] - 150) < 0.1f);                    // no height kept
    CHECK(fabsf(CamPitchDeg(g)) < 0.05f);               // no pitch kept
    ViewSeen(c, seen);                                  // a later Activate this frame: one offset, never summed
    CHECK(fabsf(seen[3] + 70) < 0.1f && fabsf(seen[7] - 162) < 0.1f);
}
static void test_camera_smooth_usable_with_the_engine_probe() {
    // final review I1: a default install has [Debug] EngineProbe=1, which owns zCWorld::Render
    CHECK(CameraSmoothUsable(true, true, true));
    CHECK(CameraSmoothUsable(true, true, false));   // the probe's detour still calls the smoothing
    CHECK(CameraSmoothUsable(true, false, true));
    CHECK(!CameraSmoothUsable(true, false, false));
    CHECK(!CameraSmoothUsable(false, true, true));
}
static void test_camera_smooth_only_in_the_hero_world() {
    // the inventory and chest previews render each item through zCWorld::Render with their own world: no smoothing there
    alignas(16) uint8_t hero[0x200] = {};
    int mainWorld = 0, previewWorld = 0;
    void* hw = &mainWorld;
    memcpy(hero + 0xB8, &hw, sizeof(hw));
    CHECK(WorldIsHeroWorld(&mainWorld, hero));
    CHECK(!WorldIsHeroWorld(&previewWorld, hero));
    CHECK(!WorldIsHeroWorld(&mainWorld, nullptr));     // no hero yet (menu): leave the camera alone
    CHECK(!WorldIsHeroWorld(nullptr, hero));
    CHECK(!WorldIsHeroWorld(&mainWorld, (void*)0x10)); // a bad hero pointer never faults
}
static void test_key_binding_parses_gothic_ini_codes() {
    const KeyBinding up = ParseKeyBinding("16020d02");    // 0x0216 (not a key/button: ignored), 0x020D right mouse
    CHECK(up.nDik == 0 && up.mouseMask == 2);
    const KeyBinding sr = ParseKeyBinding("1d022000");    // 0x021D ignored, 0x0020 D
    CHECK(sr.nDik == 1 && sr.dik[0] == 0x20 && sr.mouseMask == 0);
    const KeyBinding w = ParseKeyBinding("c8001100");     // arrow up + W
    CHECK(w.nDik == 2 && w.dik[0] == 0xC8 && w.dik[1] == 0x11);
    CHECK(ParseKeyBinding("").nDik == 0 && ParseKeyBinding(nullptr).nDik == 0 && ParseKeyBinding("zz").nDik == 0);
    bool down[256] = {};
    CHECK(!KeyBindingHeld(sr, down, 0));
    down[0x20] = true;
    CHECK(KeyBindingHeld(sr, down, 0));
    CHECK(KeyBindingHeld(up, down, 2) && !KeyBindingHeld(up, down, 1));
}
static void test_diagonal_target_offsets() {
    CHECK(DiagonalTargetOffset({true, false, false, true}) == 45);
    CHECK(DiagonalTargetOffset({true, false, true, false}) == -45);
    CHECK(DiagonalTargetOffset({false, true, false, true}) == -45);
    CHECK(DiagonalTargetOffset({false, true, true, false}) == 45);
    CHECK(DiagonalTargetOffset({true, false, false, false}) == 0);
    CHECK(DiagonalTargetOffset({false, false, false, true}) == 0);
    CHECK(DiagonalTargetOffset({true, false, true, true}) == 0);    // both strafes: no direction
    CHECK(DiagonalTargetOffset({true, true, false, true}) == 0);    // forward and back
}
// runs the controller like the game does: the hero turns by heroTurn, moves along his yaw, the camera trails
static void RunDiag(DiagState* s, DiagIn* in, int frames, float* lastCorr, bool* hide) {
    for (int i = 0; i < frames; ++i) {
        const DiagOut o = DiagonalUpdate(s, *in);
        in->heroYaw += o.heroTurn;
        in->camYaw = in->heroYaw;   // the game's camera settles behind the hero
        if (lastCorr) *lastCorr = o.camYawCorrection;
        if (hide) *hide = o.hideStrafe;
        const float r = in->heroYaw / 57.2957795f;
        in->heroX += sinf(r) * 300 * in->dt;
        in->heroZ += cosf(r) * 300 * in->dt;
    }
}
static void test_diagonal_turns_hero_and_keeps_camera_on_aim() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1.0f / 144};
    float corr = 0; bool hide = false;
    RunDiag(&s, &in, 144, &corr, &hide);
    CHECK(hide);
    CHECK(fabsf(in.heroYaw - 55) < 0.5f);            // aim 10 + 45
    CHECK(fabsf(in.camYaw + corr - 10) < 0.5f);       // rendered camera faces the aim
    in.keys = {true, false, false, false};            // strafe released
    RunDiag(&s, &in, 144, &corr, &hide);
    CHECK(!hide);
    CHECK(fabsf(in.heroYaw - 10) < 0.5f);
    CHECK(fabsf(corr) < 0.5f);
}
static void test_diagonal_turn_is_smooth() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 0, 0, 1.0f / 144};
    RunDiag(&s, &in, 2, nullptr, nullptr);
    float maxStep = 0;
    for (int i = 0; i < 144; ++i) {
        const float before = in.heroYaw;
        RunDiag(&s, &in, 1, nullptr, nullptr);
        maxStep = fmaxf(maxStep, fabsf(in.heroYaw - before));
    }
    CHECK(maxStep < 45.0f / 20);                       // spread over at least ~20 frames (0.14 s)
    CHECK(maxStep > 0);
}
static void test_diagonal_off_with_weapon_or_standing() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, false, 0, 0, 0, 0, 1.0f / 144};   // weapon readied
    bool hide = true;
    RunDiag(&s, &in, 144, nullptr, &hide);
    CHECK(!hide && fabsf(in.heroYaw) < 0.01f);
    DiagState t = {};
    DiagIn st = {{true, false, false, true}, true, 0, 0, 0, 0, 1.0f / 144};
    for (int i = 0; i < 30; ++i) {   // standing still (e.g. in a dialog): strafe hidden, but no turn until moving
        const DiagOut o = DiagonalUpdate(&t, st);
        CHECK(o.hideStrafe && o.heroTurn == 0);
    }
}
static void test_diagonal_ignores_bad_frames() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 0, 0, 1.0f / 144};
    RunDiag(&s, &in, 144, nullptr, nullptr);
    DiagIn bad = in; bad.dt = 0;
    CHECK(DiagonalUpdate(&s, bad).heroTurn == 0);
    bad = in; bad.heroYaw = NAN;
    const DiagOut o = DiagonalUpdate(&s, bad);
    CHECK(o.heroTurn == 0 && o.camYawCorrection == 0 && _finite(s.offset));
}
// Held camera (DM-7). The game camera as recorded on a diagonal start (DM-5, traces 184257 / 092829): it swings
// ~100 cm to the side, comes ~50 cm closer, turns toward the hero's new heading and dips ~4.5 deg; the hero bobs
// ~8 cm with each step. The rendered camera must not move relative to the hero and the aim, nor tilt.
struct GameCam { float along, lat, up, pitch, yawLag; };   // in the game camera's own yaw frame; yawLag toward hero
static void PlaceGameCam(DiagIn* in, const GameCam& g) {
    const float y = in->camYaw / 57.2957795f;
    in->camX = in->heroX + g.along * sinf(y) + g.lat * cosf(y);
    in->camZ = in->heroZ + g.along * cosf(y) - g.lat * sinf(y);
    in->camY = g.up;
    in->camPitch = g.pitch;
}
struct Seen { float along, lat, y, pitch, yaw; };   // the rendered camera: relative to the hero in the aim frame
static Seen Rendered(const DiagIn& in, const DiagOut& o, float aimDeg) {
    float x = in.camX + o.camDX - in.heroX, z = in.camZ + o.camDZ - in.heroZ;
    const float c = cosf(o.camYawCorrection / 57.2957795f), s = sinf(o.camYawCorrection / 57.2957795f);
    const float rx = x * c + z * s, rz = z * c - x * s;   // RotateAboutPivotYDeg
    const float a = aimDeg / 57.2957795f;
    return {rx * sinf(a) + rz * cosf(a), rx * cosf(a) - rz * sinf(a), in.camY + o.camDY, in.camPitch + o.camPitchCorrection,
            in.camYaw + o.camYawCorrection};
}
// One frame of a hero running at 350 cm/s; the game camera eases (tau 0.3 s) toward `target`.
static Seen DiagStep(DiagState* s, DiagIn* in, GameCam* g, const GameCam& target, float t, float slope = 0) {
    const float k = 1 - expf(-in->dt / 0.3f);
    g->along += (target.along - g->along) * k; g->lat += (target.lat - g->lat) * k;
    g->up += (target.up - g->up) * k; g->pitch += (target.pitch - g->pitch) * k;
    const float groundY = slope * t;
    in->heroY = groundY + 4 * sinf(t * 6.2831853f / 0.4f);   // run bob, 8 cm peak to peak, 2.5 steps a second (recorded)
    in->camYaw += (in->heroYaw - g->yawLag - in->camYaw) * (1 - expf(-in->dt / 0.15f));   // turns toward the hero
    PlaceGameCam(in, {g->along, g->lat, groundY + g->up, g->pitch, 0});
    const DiagOut o = DiagonalUpdate(s, *in);
    const Seen r = Rendered(*in, o, 10);
    in->heroYaw += o.heroTurn;
    const float h = in->heroYaw / 57.2957795f;
    in->heroX += sinf(h) * 350 * in->dt; in->heroZ += cosf(h) * 350 * in->dt;
    return r;
}
static void test_diagonal_camera_holds_still_when_diagonal_starts() {
    DiagState s = {};
    DiagIn in = {{true, false, false, false}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    GameCam g = {-340, 0, 150, -11, 0};
    float t = 0;
    Seen r = {};
    for (int i = 0; i < 144; ++i, t += in.dt) r = DiagStep(&s, &in, &g, g, t);   // 1 s running forward
    const Seen start = r;
    CHECK(fabsf(start.along + 340) < 1 && fabsf(start.lat) < 1);
    in.keys.right = true;   // forward + strafe right
    float most[4] = {}, gameMost[2] = {};
    for (int i = 0; i < 144 * 2; ++i, t += in.dt) {
        const float dip = t - 1 < 0.25f ? 4.5f * (t - 1) / 0.25f : 4.5f * expf(-(t - 1.25f) / 0.6f);
        r = DiagStep(&s, &in, &g, {-290, 100, 155, -11 - dip, 0}, t);
        most[0] = fmaxf(most[0], fabsf(r.along - start.along));
        most[1] = fmaxf(most[1], fabsf(r.lat - start.lat));
        most[2] = fmaxf(most[2], fabsf(r.y - 150));
        most[3] = fmaxf(most[3], fabsf(r.pitch - start.pitch));
        gameMost[0] = fmaxf(gameMost[0], fabsf(g.lat));
        gameMost[1] = fmaxf(gameMost[1], fabsf(g.pitch + 11));
    }
    CHECK(gameMost[0] > 80 && gameMost[1] > 2.5f);   // the game camera really moves and tilts
    CHECK(most[0] < 2);     // no zoom
    CHECK(most[1] < 2);     // no sideways drift: the hero stays centred
    CHECK(most[2] < 1.5f);  // height steady above the hero's average height (bob removed)
    CHECK(most[3] < 0.2f);  // no tilt
    CHECK(fabsf(r.yaw - 10) < 0.5f);   // still facing the aim
}
static void test_diagonal_camera_follows_mouse_pitch_while_held() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    GameCam g = {-340, 0, 150, -11, 0};
    float t = 0;
    Seen r = {};
    for (int i = 0; i < 144; ++i, t += in.dt) r = DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t);
    const float before = r.pitch;
    for (int i = 0; i < 144; ++i, t += in.dt) {   // mouse moved for 0.2 s: the game pitch follows it with a lag
        in.mouseDy = i < 29 ? 12 : 0;
        r = DiagStep(&s, &in, &g, {-340, 0, 150, -21, 0}, t);
    }
    CHECK(fabsf((r.pitch - before) - (g.pitch + 11)) < 1.0f);   // the rendered camera looked down with the mouse
    CHECK(r.pitch - before < -7);
    CHECK(r.y > 150 + 30 && r.along < -250);   // it circles the hero: higher up, not farther away or in his neck
    CHECK(sqrtf(r.along * r.along + r.lat * r.lat) < 345);
}
// User 2026-12-29: "a little quick jiggle when I run diagonally and then change to running forward". The mouse is never quite
// still while steering: 3 steps up or down let the game camera's whole swing through (replayed sessions: 8.5 deg, 1 m).
static void test_diagonal_camera_ignores_the_swing_with_a_touched_mouse() {
    for (int dir = -1; dir <= 1; dir += 2) {
        DiagState s = {};
        DiagIn in = {{true, false, false, false}, true, 0, 0, 10, 10, 1.0f / 144, -11};
        GameCam g = {-340, 0, 150, -11, 0};
        float t = 0;
        Seen r = {};
        for (int i = 0; i < 144; ++i, t += in.dt) r = DiagStep(&s, &in, &g, g, t);
        const Seen rig = r;
        in.keys.right = true;
        for (int i = 0; i < 288; ++i, t += in.dt) DiagStep(&s, &in, &g, {-290, 100, 155, -15, 0}, t);
        in.keys.right = false;
        float most[3] = {};
        for (int i = 0; i < 72; ++i, t += in.dt) {
            in.mouseDy = i % 20 == 5 ? dir : 0;   // four single steps in half a second
            r = DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t);
            most[0] = fmaxf(most[0], fabsf(r.along - rig.along) + fabsf(r.lat - rig.lat));
            most[1] = fmaxf(most[1], fabsf(r.pitch - rig.pitch));
            most[2] = fmaxf(most[2], fabsf(r.y - rig.y));
        }
        printf("  touched mouse %+d: moved %.1f cm, tilt %.2f deg, height %.1f cm\n", dir, most[0], most[1], most[2]);
        CHECK(most[0] < 3 && most[1] < 0.8f && most[2] < 6);
    }
}
// What a long look up or down did not use up is no licence for the swing that follows (review, 2026-12-29).
static void test_diagonal_camera_ignores_the_swing_after_a_long_look() {
    for (int release = 0; release < 2; ++release) {
        DiagState s = {};
        DiagIn in = {{true, false, false, release == 1}, true, 0, 0, 10, 10, 1.0f / 144, -11};
        GameCam g = {-340, 0, 150, -11, 0};
        float t = 0;
        Seen r = {};
        const GameCam from = release ? GameCam{-290, 100, 155, -11, 0} : GameCam{-340, 0, 150, -11, 0};
        for (int i = 0; i < 288; ++i, t += in.dt) r = DiagStep(&s, &in, &g, from, t);
        for (int i = 0; i < 144; ++i, t += in.dt) {   // a second of looking down, 288 steps for 14 deg (the game: 0.05 a step)
            in.mouseDy = 2;
            GameCam look = from;
            look.pitch = -11 - 16.0f * i / 144;
            r = DiagStep(&s, &in, &g, look, t);
        }
        in.mouseDy = 0;
        const float end = g.pitch;
        for (int i = 0; i < 29; ++i, t += in.dt) { GameCam look = from; look.pitch = end; r = DiagStep(&s, &in, &g, look, t); }   // 0.2 s later
        const float before = r.pitch;
        in.keys.right = release == 0;
        float most = 0;
        for (int i = 0; i < 72; ++i, t += in.dt) {
            GameCam swing = release ? GameCam{-340, 0, 150, end - 6, 0} : GameCam{-290, 100, 155, end - 6, 0};
            r = DiagStep(&s, &in, &g, swing, t);
            most = fmaxf(most, fabsf(r.pitch - before));
        }
        printf("  %s after a long look: tilt %.2f deg, the game's %.2f\n", release ? "release" : "start", most, fabsf(g.pitch - end));
        CHECK(fabsf(g.pitch - end) > 4 && most < 1.3f);
    }
}
static float NoWall(void*, const float*, const float*) { return 1; }
// The game's camera comes closer when the hero bumps into something and slows down: with our own wall test that is no wall.
static void test_diagonal_camera_stays_back_when_the_hero_is_slowed() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    in.trace = &NoWall;
    GameCam g = {-400, 0, 150, -11, 0};
    float t = 0, most = 0;
    Seen r = {};
    for (int i = 0; i < 288; ++i, t += in.dt) r = DiagStep(&s, &in, &g, g, t);
    const float along = r.along;
    in.keys.right = false;
    for (int i = 0; i < 72; ++i, t += in.dt) {
        r = DiagStep(&s, &in, &g, {-260, 0, 150, -11, 0}, t);
        most = fmaxf(most, fabsf(r.along - along));
    }
    printf("  slowed hero: the game's camera at %.0f cm, ours moved %.1f\n", -g.along, most);
    CHECK(g.along > -320 && most < 3);
}
// Going straight again, the game's camera still swings back when the hero has finished turning: no single frame may show it.
static void test_diagonal_camera_turns_by_no_frame_after_the_release() {
    for (const float fps : {40.0f, 144.0f}) {
        DiagState s = {};
        DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1 / fps, -11};
        in.trace = &NoWall;
        GameCam g = {-340, 0, 150, -11, 0};
        float t = 0, yaw = 0, lat = 0, lag = 0;
        Seen r = {};
        for (int i = 0; i < 2 * fps; ++i, t += in.dt) r = DiagStep(&s, &in, &g, {-290, 100, 155, -11, 0}, t);
        in.keys.right = false;
        for (int i = 0; i < fps; ++i, t += in.dt) {
            const Seen p = r;
            r = DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t);
            yaw = fmaxf(yaw, fabsf(r.yaw - p.yaw)); lat = fmaxf(lat, fabsf(r.lat - p.lat));
            if (s.camMode == 2 && lag == 0) lag = fabsf(in.camYaw - 10);
        }
        printf("  after the release at %.0f fps: largest turn in a frame %.3f deg, sideways %.2f cm (game's camera %.1f deg off)\n", fps, yaw, lat, lag);
        CHECK(lag > 2 && yaw < 0.05f && lat < 0.6f);   // (half a cm: the end of handing back)
    }
}
// User: "the camera is bobbing up and down too much": on a slope the hero's steps came through, 2 cm at each.
static void test_diagonal_camera_does_not_bob_on_a_slope() {
    for (const float fps : {40.0f, 144.0f})
        for (const float slope : {-150.0f, 0.0f, 100.0f}) {
            DiagState s = {};
            DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1 / fps, -11};
            in.trace = &NoWall;
            GameCam g = {-340, 0, 150, -11, 0};
            float t = 0, lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
            for (int i = 0; i < 10 * fps; ++i, t += in.dt) {
                in.keys.right = t < 8;   // then straight on, while the camera is handed back
                const Seen r = DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t, slope);
                const float y = r.y - slope * t;
                const int k = t < 8 ? 0 : 1;
                if (t > 6) { lo[k] = fminf(lo[k], y); hi[k] = fmaxf(hi[k], y); }
            }
            printf("  slope %4.0f cm/s at %3.0f fps: the camera bobs by %.2f cm, %.2f after the release\n", slope, fps, hi[0] - lo[0], hi[1] - lo[1]);
            CHECK(hi[0] - lo[0] < 0.5f && hi[1] - lo[1] < 0.5f);
        }
}
// Bumps in the ground, one a second: the camera takes less of them than the hero does, and is not left behind on the hill they are on.
static void test_diagonal_camera_softens_bumpy_ground() {
    for (const float fps : {40.0f, 144.0f}) {
        DiagState s = {};
        DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1 / fps, -11};
        in.trace = &NoWall;
        GameCam g = {-340, 0, 150, -11, 0};
        float t = 0, lo = 1e9f, hi = -1e9f;
        for (int i = 0; i < 10 * fps; ++i, t += in.dt) {
            PlaceGameCam(&in, g);
            const float hill = t < 1 ? 0 : -130 * (t - 1);
            in.heroY = hill + 5 * sinf(t * 6.2831853f) + 4 * sinf(t * 6.2831853f / 0.4f);
            in.camY = hill + 150;
            const DiagOut o = DiagonalUpdate(&s, in);
            in.heroYaw += o.heroTurn;
            in.heroX += 350 * in.dt;
            const float y = in.camY + o.camDY - hill;
            if (t > 7) { lo = fminf(lo, y); hi = fmaxf(hi, y); }
        }
        printf("  bumps of 10 cm at %.0f fps: the camera moves by %.1f cm, %.1f off its height over the hero\n", fps, hi - lo, (lo + hi) / 2 - 150);
        CHECK(hi - lo < 7 && fabsf((lo + hi) / 2 - 150) < 3);
    }
}
// Down a ledge of a metre: the camera comes after him, and does not dive far under where it ends.
static void test_diagonal_camera_does_not_dive_at_a_ledge() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1.0f / 40, -11};
    in.trace = &NoWall;
    GameCam g = {-340, 0, 150, -11, 0};
    float t = 0, low = 1e9f, last = 0;
    for (int i = 0; i < 240; ++i, t += in.dt) {
        PlaceGameCam(&in, g);
        const float f = t - 2;
        in.heroY = f < 0 ? 0 : fmaxf(-100, -490 * f * f);   // falls, lands
        const DiagOut o = DiagonalUpdate(&s, in);
        in.heroYaw += o.heroTurn;
        in.heroX += 350 * in.dt;
        last = in.camY + o.camDY;
        low = fminf(low, last);
    }
    printf("  ledge: the camera ends at %.1f cm, lowest %.1f\n", last, low);
    CHECK(fabsf(last - 50) < 3 && low > 25);
}
// A run made here: the hips go with a surge, each foot stands for a part of the stride. Bones hang down (0, -45, 0) and bend about x.
struct MadeRun {
    enum { F = 20, N = 9 };     // root, pelvis, left thigh, calf, foot, right thigh, calf, foot, head
    AniSample s[F * N];
    RunLoop loop;
    static constexpr float kMin = -200, kScale = 800.0f / 65535;
    void Set(int f, int n, float ax, float x, float y, float z) {   // turned by ax about x, as the game stores it (the inverse turn)
        AniSample& a = s[f * N + n];
        const float q[3] = {-sinf(ax / 2), 0, 0}, p[3] = {x, y, z};
        for (int i = 0; i < 3; ++i) { a.rot[i] = (uint16_t)(q[i] / 2.1f * 65535 + 32767.5f); a.pos[i] = (uint16_t)((p[i] - kMin) / kScale + 0.5f); }
    }
    float Pos(int f, int n, int i) const { return s[f * N + n].pos[i] * kScale + kMin; }
    float Angle(int f, int n) const { return -2 * asinf((s[f * N + n].rot[0] - 32767) / 65535.0f * 2.1f); }
    void Ankle(int f, int leg, float out[2]) const {   // height and way ahead, in the world
        float a = 0, y = Pos(f, 0, 1), z = Pos(f, 0, 2);
        for (int k = 0; k < 3; ++k) {
            const int n = 2 + 3 * leg + k;
            const float dy = Pos(f, n, 1), dz = Pos(f, n, 2);
            y += dy * cosf(a) - dz * sinf(a); z += dy * sinf(a) + dz * cosf(a);
            a += Angle(f, n);
        }
        out[0] = y; out[1] = z;
    }
    float Turn(int f, int leg) const { return Angle(f, 2 + 3 * leg) + Angle(f, 3 + 3 * leg) + Angle(f, 4 + 3 * leg); }
    MadeRun(float surge) {
        for (int f = 0; f < F; ++f) {
            const float ph = f / (float)F, root = 13.8f * f + surge * sinf(ph * 6.2831853f);
            Set(f, 0, 0, 0, 95, root);
            Set(f, 1, 0, 0, 0, 0);
            Set(f, 8, 0.2f * sinf(ph * 6.2831853f), 0, 60, 0);
            for (int leg = 0; leg < 2; ++leg) {
                float u = ph + 0.5f * leg;
                u -= floorf(u);
                const float base = 13.8f * f;   // stands for half of the time, then swings on
                const float z = u < 0.5f ? -276 * (u - 0.25f) : -69 + 138 * (u - 0.5f) * 2, y = u < 0.5f ? 14 : 14 + 25 * sinf((u - 0.5f) * 6.2831853f);
                const float dz = base + z * 0.5f - root, dy = y - 95, d = fminf(sqrtf(dz * dz + dy * dy), 89), knee = 2 * acosf(d / 90);
                const float thigh = atan2f(-dz, -dy) - knee / 2;   // a turn by a takes (0, -1) to (sin a, -cos a) in (z, y) with the sign below
                Set(f, 2 + 3 * leg, -thigh - knee, leg ? 10.0f : -10.0f, 0, 0);
                Set(f, 3 + 3 * leg, knee, 0, -45, 0);
                Set(f, 4 + 3 * leg, thigh, 0, -45, 0);
            }
        }
        loop = {s, F, N, kMin, kScale, {{0, 1, 2, 3, 4}, {0, 1, 5, 6, 7}}};
    }
};
static void test_even_run() {
    const MadeRun old(7);
    MadeRun now = old;
    now.loop.samples = now.s;
    const float was = EvenRun(now.loop);
    float lo = 1e9f, hi = -1e9f, foot = 0, turn = 0, y = 0, shift = 0;
    for (int f = 0; f < MadeRun::F; ++f) {
        if (f) { const float d = now.Pos(f, 0, 2) - now.Pos(f - 1, 0, 2); lo = fminf(lo, d); hi = fmaxf(hi, d); }
        y = fmaxf(y, fabsf(now.Pos(f, 0, 1) - old.Pos(f, 0, 1)));
        shift += now.Pos(f, 0, 2) - old.Pos(f, 0, 2);
        for (int leg = 0; leg < 2; ++leg) {
            float a[2], b[2];
            old.Ankle(f, leg, a); now.Ankle(f, leg, b);
            foot = fmaxf(foot, fabsf(a[0] - b[0]) + fabsf((a[1] - b[1]) - 0));
            turn = fmaxf(turn, fabsf(old.Turn(f, leg) - now.Turn(f, leg)));
        }
        CHECK(!memcmp(&now.s[f * MadeRun::N + 8], &old.s[f * MadeRun::N + 8], sizeof(AniSample)));   // the rest is not touched
    }
    printf("  even run: to and fro %.1f cm; now %.2f to %.2f cm a frame, feet off by %.2f cm and %.4f\n", was, lo, hi, foot, turn);
    CHECK(was > 12 && was < 16);
    CHECK(hi - lo < 0.05f && fabsf(lo - 13.8f) < 0.3f);   // even, and as fast as before
    CHECK(foot < 0.3f && turn < 0.01f && y < 0.02f);
    CHECK(fabsf(shift / MadeRun::F) < 6);
    const MadeRun once = now;
    CHECK(EvenRun(now.loop) == 0 && !memcmp(once.s, now.s, sizeof(now.s)));   // a second time: nothing
    MadeRun still(0);
    const MadeRun same = still;
    still.loop.samples = still.s;
    CHECK(EvenRun(still.loop) == 0 && !memcmp(same.s, still.s, sizeof(same.s)));
    RunLoop bad = now.loop;
    bad.chain[1][4] = 99;
    CHECK(EvenRun(bad) == 0);
    bad = now.loop; bad.samples = nullptr;
    CHECK(EvenRun(bad) == 0);
    EvenRunFrame(nullptr);
}
// The game's objects made up in memory: a person whose start of the run is playing, with the run to follow.
struct MadeModel {
    struct Str { uint32_t vt, alloc; const char* text; int len, res; };
    uint8_t model[0x80], start[0x100], run[0x100], node[10][0x40], inst[10][0x10];
    const void *list[10], *insts[10], *channel;
    template <class T> static void Put(uint8_t* o, size_t at, T v) { memcpy(o + at, &v, sizeof(v)); }
    static void Name(uint8_t* o, size_t at, const char* s) { Put(o, at, Str{1, 0, s, (int)strlen(s), 31}); }
    MadeModel(MadeRun& r, const char* name, bool hands) {
        memset(this, 0, sizeof(*this));
        static const char* const kNodes[10] = {"BIP01", "BIP01 PELVIS", "BIP01 L THIGH", "BIP01 L CALF", "BIP01 L FOOT", "BIP01 R THIGH", "BIP01 R CALF", "BIP01 R FOOT", "BIP01 HEAD", "ZS_RIGHTHAND"};
        for (int i = 0; i < 10; ++i) { Name(node[i], g2::Node_Name, kNodes[i]); Put(inst[i], 4, (void*)node[i]); list[i] = node[i]; insts[i] = inst[i]; }
        Name(start, g2::Ani_Name, "T_RUN_2_RUNL"); Put(start, g2::Ani_Next, (void*)run); Put(start, g2::Ani_Samples, (void*)start);
        Name(run, g2::Ani_Name, name);
        Put(run, g2::Ani_Samples, (void*)r.s); Put(run, g2::Ani_NodeList, (void*)list); Put(run, g2::Ani_NumColumns, (int)MadeRun::N);
        Put(run, g2::Ani_PosMin, r.loop.posMin); Put(run, g2::Ani_PosScale, r.loop.posScale);
        Put(run, g2::Ani_NumFrames, (uint16_t)MadeRun::F); Put(run, g2::Ani_NumNodes, (uint16_t)MadeRun::N);
        channel = start;
        Put(model, g2::Model_NumActiveAnis, 1); Put(model, g2::Model_AniChannels, (void*)&channel);
        Put(model, g2::Model_NodeList, (void*)insts); Put(model, g2::Model_NodeList + 8, hands ? 10 : 9);
    }
};
static void test_even_run_finds_the_animation() {
    static MadeRun a(7), b(7), c(7), d(7);   // each at a place of its own: a place is looked at once
    const MadeRun old(7);
    const auto same = [&](const MadeRun& r) { return !memcmp(r.s, old.s, sizeof(old.s)); };
    MadeModel person(a, "S_RUNL", true), animal(b, "S_FISTRUNL", false), walk(c, "S_WALKL", true), broken(d, "S_RUNL", true);
    EvenRunFrame(person.model); CHECK(!same(a));            // before it plays
    EvenRunFrame(animal.model); CHECK(same(b));
    EvenRunFrame(walk.model); CHECK(same(c));
    MadeModel::Put(broken.run, g2::Ani_NodeList, (void*)8);  // no such place in memory
    EvenRunFrame(broken.model); CHECK(same(d));
    EvenRunFrame((const void*)16);
    // the recording says which animation he is in, and how far
    static uint8_t hero[0x200], vob[0x200], cam[0x1000];
    const struct { const void* ani; const void* next; float dir, frame; } playing = {person.run, nullptr, 1, 12.25f};
    person.channel = &playing;
    MadeModel::Put(person.model, g2::Model_AniChannels, (void*)&playing);
    MadeModel::Put(hero, g2::Vob_Visual, (void*)person.model);
    MadeModel::Put(cam, g2::Cam_ConnectedVob, (void*)vob);
    CameraTraceReset();
    CHECK(CameraTraceSample(cam, hero, 1.0, nullptr));
    CHECK(CameraTraceCsv().find(",S_RUNL,12.250\n") != std::string::npos);
    CameraTraceReset();
}
static void test_camera_distance_is_steady_while_running() {
    for (const float fps : {40.0f, 144.0f}) {
        StepMean s = {};
        const float dt = 1 / fps;
        float lo = 1e9f, hi = -1e9f, glo = 1e9f, ghi = -1e9f;
        for (int i = 0; i < 4 * fps; ++i) {
            const float t = i * dt, g = 385 + 8 * sinf(t * 6.2831853f / 0.8f) + 2 * sinf(t * 6.2831853f / 0.4f), r = g + SteadyDistance(&s, g, dt);
            if (t < 1.5f) continue;
            lo = fminf(lo, r); hi = fmaxf(hi, r); glo = fminf(glo, g); ghi = fmaxf(ghi, g);
        }
        printf("  running at %.0f fps: the game's camera swings by %.1f cm, ours by %.2f\n", fps, ghi - glo, hi - lo);
        CHECK(hi - lo < 0.5f);
    }
}
static void test_camera_distance_gives_way() {
    const float dt = 1.0f / 40;
    {   // a wall: in one frame, or within a quarter of a second
        for (const float fall : {130.0f, 13.0f}) {
            StepMean s = {};
            float g = 380, most = -1e9f, atLast = 0;
            for (int i = 0; i < 40; ++i) SteadyDistance(&s, g, dt);
            for (int i = 0; i < 60; ++i) {
                g = fmaxf(250, g - fall);
                atLast = SteadyDistance(&s, g, dt);
                most = fmaxf(most, atLast);
            }
            printf("  wall, %.0f cm a frame: at most %.1f cm further out than the game's\n", fall, most);
            CHECK(most < (fall > 100 ? 0.01f : 12.5f) && fabsf(atLast) < 0.1f);
        }
    }
    for (const float way : {140.0f, -140.0f}) {   // he starts to run and the camera drops back, or it comes in: smoothly on, never to and fro
        StepMean s = {};
        float last = 400, back = 0, step = 0;
        for (int i = 0; i < 40; ++i) SteadyDistance(&s, 400, dt);
        for (int i = 1; i < 120; ++i) {
            const float g = 400 + way * (1 - expf(-i * dt / 0.35f)), r = g + SteadyDistance(&s, g, dt);
            back = fmaxf(back, way > 0 ? last - r : r - last); step = fmaxf(step, fabsf(r - last));
            last = r;
        }
        printf("  start: %.2f cm the wrong way, largest step %.1f\n", back, step);
        CHECK(back < 0.1f && step < 11 && fabsf(last - 400 - way) < 1);
    }
    {   // in his head, far away (a scene) or broken: the game's own
        StepMean s = {};
        for (int i = 0; i < 40; ++i) CHECK(SteadyDistance(&s, 50.0f + i % 5, dt) == 0);
        for (int i = 0; i < 40; ++i) CHECK(SteadyDistance(&s, 900.0f + i % 5, dt) == 0);
        CHECK(SteadyDistance(&s, sqrtf(-1.0f), dt) == 0 && SteadyDistance(&s, 380, 0) == 0);
    }
}
static void test_diagonal_camera_eases_back_after_diagonal() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    GameCam g = {-340, 0, 150, -11, 0};
    float t = 0;
    Seen r = {}, prev = {};
    for (int i = 0; i < 288; ++i, t += in.dt) r = DiagStep(&s, &in, &g, {-290, 100, 155, -15, 0}, t);
    in.keys.right = false;
    float step = 0;
    prev = r;
    for (int i = 0; i < 144 * 3; ++i, t += in.dt) {
        r = DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t);
        step = fmaxf(step, fabsf(r.along - prev.along) + fabsf(r.lat - prev.lat));
        prev = r;
    }
    CHECK(step < 3);   // eases (at 144 fps), no jump
    const DiagOut o = DiagonalUpdate(&s, in);   // handed back: the game camera again, untouched
    CHECK(o.camDX == 0 && o.camDY == 0 && o.camDZ == 0 && o.camPitchCorrection == 0);
}
static void test_diagonal_camera_holds_until_game_camera_settles() {
    DiagState s = {};
    DiagIn in = {{true, false, false, false}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    GameCam g = {-340, 0, 150, -11, 0};
    float t = 0;
    Seen r = {};
    for (int i = 0; i < 144; ++i, t += in.dt) r = DiagStep(&s, &in, &g, g, t);   // running forward
    const Seen rig = r;
    in.keys.right = true;
    for (int i = 0; i < 288; ++i, t += in.dt) DiagStep(&s, &in, &g, {-290, 100, 155, -15, 0}, t);
    in.keys.right = false;   // back to forward only: the game camera swings back over the next second
    float most[3] = {};
    for (int i = 0; i < 72; ++i, t += in.dt) {   // 0.5 s
        r = DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t);
        most[0] = fmaxf(most[0], fabsf(r.along - rig.along) + fabsf(r.lat - rig.lat));
        most[1] = fmaxf(most[1], fabsf(r.pitch - rig.pitch));
        most[2] = fmaxf(most[2], fabsf(r.yaw - 10));
    }
    CHECK(fabsf(g.lat) > 15);   // the game camera is still swung
    CHECK(most[0] < 3);         // no swing shown: held where it was
    CHECK(most[1] < 0.3f);
    CHECK(most[2] < 0.5f);
    for (int i = 0; i < 144 * 4; ++i, t += in.dt) DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t);
    const DiagOut o = DiagonalUpdate(&s, in);   // handed back once settled
    CHECK(o.camDX == 0 && o.camDY == 0 && o.camDZ == 0 && o.camPitchCorrection == 0 && o.camYawCorrection == 0);
}
static void test_diagonal_camera_comes_in_at_walls() {
    // DM-13: the game pulls its camera in at walls; the held camera must not stay out (it shows through the wall),
    // and a pull-in is not a camera cut (the hold is kept, not re-taken at the pulled-in pose).
    DiagState s = {};
    DiagIn in = {{true, false, false, false}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    GameCam g = {-340, 0, 150, -11, 0};
    float t = 0;
    for (int i = 0; i < 144; ++i, t += in.dt) DiagStep(&s, &in, &g, g, t);
    in.keys.right = true;
    for (int i = 0; i < 288; ++i, t += in.dt) DiagStep(&s, &in, &g, {-290, 100, 155, -11, 0}, t);
    g = {-110, 40, 150, -11, 0};   // a wall: the game's camera snaps in
    Seen r = {};
    for (int i = 0; i < 43; ++i, t += in.dt) r = DiagStep(&s, &in, &g, {-110, 40, 150, -11, 0}, t);   // 0.3 s
    const float gameD = sqrtf(g.along * g.along + g.lat * g.lat);
    CHECK(sqrtf(r.along * r.along + r.lat * r.lat) < gameD + 5);   // in front of the wall
    CHECK(fabsf(r.lat) < 0.2f * fabsf(r.along) + 2);                // still behind the hero, on the aim
    float most = 0;
    Seen prev = r;
    for (int i = 0; i < 288; ++i, t += in.dt) {   // the wall is passed
        r = DiagStep(&s, &in, &g, {-290, 100, 155, -11, 0}, t);
        most = fmaxf(most, fabsf(r.along - prev.along));
        prev = r;
    }
    CHECK(fabsf(r.along + 340) < 5 && fabsf(r.lat) < 3);   // back out to the held distance (the hold was kept)
    CHECK(most < 6);                                       // eased out, no jump
}
static float g_wallAt = 0;   // fake wall: a plane at this distance behind the hero's start point (0: none)
static float FakeWall(void*, const float s[3], const float e[3]) {
    const float dx = e[0] - s[0], dz = e[2] - s[2], d = sqrtf(dx * dx + dz * dz);
    return g_wallAt > 0 && d > g_wallAt ? g_wallAt / d : 1.0f;
}
static void test_diagonal_camera_stops_at_walls_it_tests_itself() {
    // DM-14: the game's camera, swung to the other side, can stay clear of a wall the held camera is in; the held
    // camera tests its own line from the hero and stays in front of the wall.
    DiagState s = {};
    DiagIn in = {{true, false, false, false}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    in.trace = &FakeWall;
    GameCam g = {-340, 0, 150, -11, 0};
    float t = 0;
    g_wallAt = 0;
    for (int i = 0; i < 144; ++i, t += in.dt) DiagStep(&s, &in, &g, g, t);
    in.keys.right = true;
    for (int i = 0; i < 144; ++i, t += in.dt) DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t);
    g_wallAt = 150;   // a wall 1.5 m behind (the game's camera does not see it)
    Seen r = DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t);
    t += in.dt;
    CHECK(sqrtf(r.along * r.along + r.lat * r.lat) < 150);   // in front of the wall at once
    g_wallAt = 0;
    float most = 0;
    Seen prev = r;
    for (int i = 0; i < 288; ++i, t += in.dt) {
        r = DiagStep(&s, &in, &g, {-340, 0, 150, -11, 0}, t);
        most = fmaxf(most, fabsf(r.along - prev.along));
        prev = r;
    }
    CHECK(fabsf(r.along + 340) < 5);   // back out once clear
    CHECK(most < 6);                   // eased out
    g_wallAt = 0;
}
static void test_diagonal_camera_follows_slopes() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    GameCam g = {-340, 0, 150, -11, 0};
    float t = 0, worst = 0, later = 0;
    for (int i = 0; i < 144 * 5; ++i, t += in.dt) {
        const Seen r = DiagStep(&s, &in, &g, g, t, 100);   // climbing 1 m/s, all at once
        const float off = fabsf(r.y - (100 * t + 150));
        worst = fmaxf(worst, off);
        if (t > 2.5f) later = fmaxf(later, off);
    }
    printf("  climbing from one moment to the next: the camera is %.1f cm behind at most, %.1f later\n", worst, later);
    CHECK(worst < 35 && later < 10);   // soft: a stiff follower shows every bump
}
static void test_diagonal_camera_cut_drops_the_hold() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    GameCam g = {-340, 0, 150, -11, 0};
    float t = 0;
    for (int i = 0; i < 144; ++i, t += in.dt) DiagStep(&s, &in, &g, g, t);
    g = {120, 200, 170, 5, 0};   // a dialog camera cut: shown as the game places it
    for (int i = 0; i < 3; ++i, t += in.dt) {
        const Seen r = DiagStep(&s, &in, &g, g, t);
        CHECK(fabsf(r.along - 120) < 1 && fabsf(r.lat - 200) < 1 && fabsf(r.pitch - 5) < 0.1f);
    }
}
static void test_diagonal_no_camera_offset_when_strafing_alone() {
    DiagState s = {};
    DiagIn in = {{false, false, false, true}, true, 0, 0, 0, 0, 1.0f / 144, -11};
    float most = 0;
    for (int i = 0; i < 288; ++i) {
        const DiagOut o = DiagonalUpdate(&s, in);
        in.heroX += 300.0f / 144;   // strafing right, facing along +Z
        most = fmaxf(most, fabsf(o.camDX) + fabsf(o.camDY) + fabsf(o.camDZ) + fabsf(o.camPitchCorrection));
    }
    CHECK(most < 0.01f);
}
static void test_diagonal_camera_outputs_finite_on_bad_frames() {
    DiagState s = {};
    DiagIn in = {{true, false, false, true}, true, 0, 0, 0, 0, 1.0f / 144, -11};
    RunDiag(&s, &in, 100, nullptr, nullptr);
    DiagIn bad = in; bad.camPitch = NAN;
    DiagOut o = DiagonalUpdate(&s, bad);
    CHECK(_finite(o.camDX) && _finite(o.camDY) && _finite(o.camDZ) && _finite(o.camPitchCorrection));
    bad = in; bad.heroX = INFINITY;
    o = DiagonalUpdate(&s, bad);
    CHECK(o.camDX == 0 && o.camDY == 0 && o.camDZ == 0 && o.camPitchCorrection == 0);
    o = DiagonalUpdate(&s, in);
    CHECK(_finite(o.camDX) && _finite(o.camDY) && _finite(o.camDZ) && _finite(o.camPitchCorrection));
}
static void PutRec(uint8_t* r, uint32_t ofs, uint32_t data) { memset(r, 0, 16); memcpy(r, &ofs, 4); memcpy(r + 4, &data, 4); }
static void test_strafe_hidden_from_the_first_read() {
    CHECK(StrafeHideNow(false, {true, false, false, true}));    // forward held, strafe right just pressed
    CHECK(StrafeHideNow(false, {false, true, true, false}));    // back + left
    CHECK(!StrafeHideNow(false, {false, false, false, true}));  // strafing alone passes
    CHECK(!StrafeHideNow(false, {true, false, true, true}));    // both strafes: no diagonal
    CHECK(StrafeHideNow(true, {false, false, false, true}));    // the frame's decision still holds
}
static void test_strafe_filter_forgets_keys_after_focus_loss() {
    // final review I1: no key-up arrives while unfocused; a strafe the game never saw must not be made up later
    StrafeFilter f = {};
    bool strafe[256] = {};
    strafe[0x20] = true;
    uint32_t rec[4] = {0x20, 0x80, 0, 0};
    StrafeFilterEvents(&f, rec, 16, 1, 1, strafe, true);   // D pressed during a diagonal: hidden
    CHECK(f.real[0x20] && !f.game[0x20]);
    StrafeFilterForgetReal(&f);                            // alt-tab, D released elsewhere
    uint32_t out[4] = {};
    CHECK(StrafeFilterEvents(&f, out, 16, 0, 1, strafe, false) == 0);   // diagonal over: no phantom D-down
    f.game[0x20] = true;                                   // the game still thinks D is down
    StrafeFilterForgetReal(&f);
    CHECK(StrafeFilterEvents(&f, out, 16, 0, 1, strafe, false) == 1 && out[0] == 0x20 && out[1] == 0);   // released
}
static void test_input_forgets_held_keys() {
    InputTraceReset();
    uint32_t rec[4] = {0x20, 0x80, 0, 0};
    InputNoteKeyboardEvents(rec, 16, 1);
    uint32_t m[4] = {0, 0, 0, 0};
    InputNoteMouseState(m, 16);
    uint8_t ms[16] = {};
    ms[13] = 0x80;   // right button
    InputNoteMouseState(ms, 16);
    CHECK(InputKeysDown()[0x20] && InputMouseButtons() == 2);
    InputForgetHeld();
    CHECK(!InputKeysDown()[0x20] && InputMouseButtons() == 0);
}
static void test_diagonal_starts_fresh_for_a_new_hero() {
    // final review I2: a quickload mid-diagonal must not turn the loaded hero back by 45 deg
    DiagState s = {};
    int heroA, heroB, world;
    CHECK(DiagonalNoteOwner(&s, &heroA, &world));
    DiagIn in = {{true, false, false, true}, true, 0, 0, 10, 10, 1.0f / 144, -11};
    for (int i = 0; i < 144; ++i) {
        const DiagOut o = DiagonalUpdate(&s, in);
        in.heroYaw += o.heroTurn;
        in.heroZ += 2.4f;
    }
    CHECK(s.offset > 40);
    CHECK(!DiagonalNoteOwner(&s, &heroA, &world));   // same hero: kept
    CHECK(DiagonalNoteOwner(&s, &heroB, &world));    // loaded
    CHECK(s.offset == 0);
    in.keys = {false, false, false, false};
    const DiagOut o = DiagonalUpdate(&s, in);
    CHECK(o.heroTurn == 0);
}
static void test_strafe_filter_hides_and_restores_key() {
    StrafeFilter f = {};
    bool strafe[256] = {};
    strafe[0x20] = true;
    uint8_t buf[8 * 16];
    PutRec(buf, 0x20, 0x80); PutRec(buf + 16, 0x11, 0x80);   // D down, W down
    unsigned n = StrafeFilterEvents(&f, buf, 16, 2, 8, strafe, false);
    CHECK(n == 2);   // not hidden: D passes (re-synthesised at the end)
    bool sawD = false, sawW = false;
    for (unsigned i = 0; i < n; ++i) { uint32_t o; memcpy(&o, buf + i * 16, 4); sawD |= o == 0x20; sawW |= o == 0x11; }
    CHECK(sawD && sawW);
    n = StrafeFilterEvents(&f, buf, 16, 0, 8, strafe, true);   // now hidden: the game gets D up
    CHECK(n == 1);
    uint32_t o, d; memcpy(&o, buf, 4); memcpy(&d, buf + 4, 4);
    CHECK(o == 0x20 && (d & 0x80) == 0);
    PutRec(buf, 0x20, 0x80);   // a repeat D down while hidden: dropped
    CHECK(StrafeFilterEvents(&f, buf, 16, 1, 8, strafe, true) == 0);
    n = StrafeFilterEvents(&f, buf, 16, 0, 8, strafe, false);  // shown again, D still really down: D down
    memcpy(&o, buf, 4); memcpy(&d, buf + 4, 4);
    CHECK(n == 1 && o == 0x20 && (d & 0x80));
    PutRec(buf, 0x20, 0x00);   // D released while hidden: game had it down -> up passes once
    StrafeFilterEvents(&f, buf, 16, 0, 8, strafe, true);
    n = StrafeFilterEvents(&f, buf, 16, 1, 8, strafe, true);
    CHECK(n == 0);   // the game already saw D up when it was hidden
    CHECK(StrafeFilterEvents(&f, buf, 16, 0, 0, strafe, false) == 0);   // no room: nothing written
    CHECK(StrafeFilterEvents(&f, nullptr, 16, 0, 8, strafe, true) == 0);
}
static void test_strafe_filter_passes_taps() {
    // a quick side-step: D down and up inside one read, not hidden -> the game must see both
    StrafeFilter f = {};
    bool strafe[256] = {};
    strafe[0x20] = true;
    uint8_t buf[4 * 16];
    PutRec(buf, 0x20, 0x80); PutRec(buf + 16, 0x20, 0x00);
    CHECK(StrafeFilterEvents(&f, buf, 16, 2, 4, strafe, false) == 2);
    uint32_t d0, d1; memcpy(&d0, buf + 4, 4); memcpy(&d1, buf + 20, 4);
    CHECK((d0 & 0x80) && !(d1 & 0x80));
}
static void test_strafe_filter_waits_for_room() {
    StrafeFilter f = {};
    bool strafe[256] = {};
    strafe[0x20] = true;
    uint8_t buf[2 * 16];
    PutRec(buf, 0x20, 0x80);
    StrafeFilterEvents(&f, buf, 16, 1, 2, strafe, false);
    PutRec(buf, 0x11, 0x80); PutRec(buf + 16, 0x12, 0x80);   // full buffer: the D up must wait
    CHECK(StrafeFilterEvents(&f, buf, 16, 2, 2, strafe, true) == 2);
    CHECK(StrafeFilterEvents(&f, buf, 16, 0, 2, strafe, true) == 1);
    uint32_t o; memcpy(&o, buf, 4);
    CHECK(o == 0x20);
}
static void test_yaw_rotation_helpers() {
    float m[16] = {1, 0, 0, 100, 0, 1, 0, 50, 0, 0, 1, 200, 0, 0, 0, 1};   // facing +z: yaw 0
    CHECK(fabsf(VobYawDeg(m)) < 1e-4f);
    RotateYawDeg(m, 90);
    CHECK(fabsf(VobYawDeg(m) - 90) < 1e-3f);           // now facing +x
    CHECK(fabsf(m[2] - 1) < 1e-5f && m[3] == 100 && m[11] == 200);
    float c[16] = {1, 0, 0, 0, 0, 1, 0, 5, 0, 0, 1, -100, 0, 0, 0, 1};    // 100 behind the pivot (0, 0), facing it
    RotateAboutPivotYDeg(c, 90, 0, 0);
    CHECK(fabsf(VobYawDeg(c) - 90) < 1e-3f);
    CHECK(fabsf(c[3] + 100) < 1e-3f && fabsf(c[11]) < 1e-3f && c[7] == 5);   // still 100 behind, still facing it
}
static void test_hang_report_timing() {
    // second argument: how long the game has been in front (0 = in the background)
    CHECK(!HangReportDue(4999, 99999, 0));
    CHECK(HangReportDue(5000, 99999, 0));
    CHECK(!HangReportDue(5000, 0, 0));       // paused in the background
    CHECK(!HangReportDue(14999, 99999, 1));
    CHECK(HangReportDue(15000, 99999, 1));
    CHECK(!HangReportDue(60000, 99999, 3));  // at most 3 reports
    CHECK(!HangReportDue(30000, 1000, 0));   // back from alt-tab 1 s ago: the game has not had time to present
    CHECK(HangReportDue(30000, 5000, 0));
}

static void test_hang_stack_copy_stays_in_the_stack_region() {
    CHECK(StackWordsToCopy(0x1000, 0x2000, 4096) == 0x1000 / sizeof(uintptr_t));   // clamped to the region end
    CHECK(StackWordsToCopy(0x1000, 0x100000, 512) == 512);                         // clamped to the buffer
    CHECK(StackWordsToCopy(0x2000, 0x1000, 512) == 0);                             // sp outside the region
}

static void test_crash_log_records_access_violation() {
    InstallCrashLog();
    RaiseHandledAccessViolation();
    std::string log = ReadFileStr(std::wstring(ModuleDir()) + L"gothic_d3d12.log");
    CHECK(log.find("exception C0000005") != std::string::npos);
}

// Phase 1A Task 1: counting thunks on a COM vtable (fake object; real vtables live in GOG's read-only .rdata).
static int __stdcall FakeA(void*) { return 10; }
static int __stdcall FakeB(void*, int x) { return 20 + x; }
static int __stdcall FakeC(void*) { return 30; }
static int __stdcall FakeD(void*, int x, int y) { return x * y; }
struct FakeCom { void** vtbl; };

static void test_trace_counts_vtable_calls() {
    // own page, read-only like a real vtable in .rdata
    void** vt = (void**)VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    vt[0] = (void*)&FakeA; vt[1] = (void*)&FakeB; vt[2] = (void*)&FakeC; vt[3] = (void*)&FakeD;
    DWORD old; VirtualProtect(vt, 4096, PAGE_READONLY, &old);
    FakeCom obj{vt};
    static const char* const names[] = {"a", "b", "c", "d"};
    CHECK(TraceWrap(&obj, "IFake", names, 4));
    CHECK(!TraceWrap(&obj, "IFake", names, 4));   // same vtable is wrapped once
    auto b = (int(__stdcall*)(void*, int))obj.vtbl[1];
    auto d = (int(__stdcall*)(void*, int, int))obj.vtbl[3];
    CHECK(b(&obj, 5) == 25);
    CHECK(b(&obj, 1) == 21);
    CHECK(d(&obj, 6, 7) == 42);
    CHECK(TraceCount("IFake", "b") == 2);
    CHECK(TraceCount("IFake", "d") == 1);
    CHECK(TraceCount("IFake", "a") == 0);
    TraceDump("test");
    std::string log = ReadFileStr(std::wstring(ModuleDir()) + L"gothic_d3d12.log");
    CHECK(log.find("trace IFake::b 2") != std::string::npos);
}

// Deferred minor: in menus and cutscenes the camera has no connected vob; that is not a fault.
static void test_camera_without_vob_is_not_a_fault() {
    auto cam = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);   // zeroed
    int f0 = ProbeItemFaults("camera");
    float pos[3], fwd[3], fov[2], clip[2];
    for (int i = 0; i < 5; ++i) CHECK(!ProbeCameraFrom(cam, pos, fwd, fov, clip));
    CHECK(ProbeItemFaults("camera") == f0);
    CHECK(!ProbeItemDisabled("camera"));
    VirtualFree(cam, 0, MEM_RELEASE);
}

// Deferred minor: execute-only pages cannot be read; Readable must say so.
static void test_execute_only_page_not_readable() {
    auto rw = VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN, PAGE_READWRITE);
    auto x = VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN, PAGE_EXECUTE);
    CHECK(ProbeReadable(rw, 16));
    CHECK(!ProbeReadable(x, 16));
    VirtualFree(rw, 0, MEM_RELEASE);
    VirtualFree(x, 0, MEM_RELEASE);
}

// Deferred minor: GOG's wrapper calling back into our exports while we load it must not deadlock.
static ReentrantOnce g_once2;
static int g_runs = 0, g_innerReturned = 0;
static void InnerInit() { ++g_runs; g_once2.Run(InnerInit); ++g_innerReturned; }
static DWORD WINAPI ReentryThread(void*) { g_once2.Run(InnerInit); return 0; }
static void test_reentrant_init_does_not_deadlock() {
    HANDLE t = CreateThread(nullptr, 0, ReentryThread, nullptr, 0, nullptr);
    CHECK(WaitForSingleObject(t, 3000) == WAIT_OBJECT_0);
    CloseHandle(t);
    CHECK(g_runs == 1);
    CHECK(g_innerReturned == 1);
    g_once2.Run(InnerInit);   // later calls: nothing runs again
    CHECK(g_runs == 1);
}

// Hook target with a known 6-byte prologue (push ebp; mov ebp,esp; sub esp,8): returns a*3+1.
extern "C" __declspec(naked) int __cdecl HookTarget(int) {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 8
        mov eax, [ebp + 8]
        lea eax, [eax + eax * 2 + 1]
        mov esp, ebp
        pop ebp
        ret
    }
}
static const uint8_t kTargetPrologue[6] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08};
static int (__cdecl* g_tramp)(int) = nullptr;
static int g_detourCalls = 0;
static int __cdecl HookDetour(int a) { ++g_detourCalls; return g_tramp(a); }

static void test_hook_local_function() {
    uint8_t before[6]; memcpy(before, (void*)&HookTarget, 6);
    CHECK(memcmp(before, kTargetPrologue, 6) == 0);
    int n0 = HookCount();
    CHECK(InstallJmpHook((uintptr_t)&HookTarget, (void*)&HookDetour, kTargetPrologue, 6, (void**)&g_tramp));
    CHECK(HookCount() == n0 + 1);
    CHECK(HookTarget(5) == 16);
    CHECK(g_detourCalls == 1);
    RemoveAllHooks();
    CHECK(memcmp((void*)&HookTarget, kTargetPrologue, 6) == 0);
    CHECK(HookTarget(2) == 7);
    CHECK(g_detourCalls == 1);
}

extern "C" __declspec(naked) int __cdecl HookTarget2(int) {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 8
        mov eax, [ebp + 8]
        add eax, 100
        mov esp, ebp
        pop ebp
        ret
    }
}

// Review Important 3: one hook of a set failing while the others install leaves the vob sets leaking.
static void test_hook_set_is_all_or_nothing() {
    const uint8_t wrong[6] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10};
    void* t1 = nullptr; void* t2 = nullptr;
    HookSpec set[] = {{(uintptr_t)&HookTarget, (void*)&HookDetour, kTargetPrologue, 6, &t1, "first"},
                      {(uintptr_t)&HookTarget2, (void*)&HookDetour, wrong, 6, &t2, "second"}};
    int n0 = HookCount();
    CHECK(!InstallHookSet(set, 2));
    CHECK(HookCount() == n0);
    CHECK(memcmp((void*)&HookTarget, kTargetPrologue, 6) == 0);   // first one was not patched either
    CHECK(t1 == nullptr && t2 == nullptr);
    set[1].prologue = kTargetPrologue;
    CHECK(InstallHookSet(set, 2));
    CHECK(HookCount() == n0 + 2);
    RemoveAllHooks();
    CHECK(HookTarget2(1) == 101);
}

static void test_hook_rejects_mismatched_prologue() {
    const uint8_t wrong[6] = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10};
    void* tramp = nullptr;
    CHECK(!InstallJmpHook((uintptr_t)&HookTarget, (void*)&HookDetour, wrong, 6, &tramp));
    CHECK(memcmp((void*)&HookTarget, kTargetPrologue, 6) == 0);
    CHECK(tramp == nullptr);
}

// ---------------------------------------------------------------- engine probe (simulated engine objects)
// A fake engine object: vtable slot 0 points at "mov eax, classdef; ret" bytes (never executed, only read).
struct FakeObj {
    uint8_t code[8];
    void* vtable[4];
    alignas(4) uint8_t mem[0x200];
    explicit FakeObj(uintptr_t classDef) {
        memset(mem, 0, sizeof(mem));
        code[0] = 0xB8; memcpy(code + 1, &classDef, 4); code[5] = 0xC3;
        vtable[0] = code;
        *(void**)mem = vtable;
    }
    void* ptr() { return mem; }
    template <class T> void set(size_t off, T v) { memcpy(mem + off, &v, sizeof(T)); }
};

// Review Important 4: the vob containers are not thread-safe; only the game's main thread may change them.
static DWORD WINAPI AddFromOtherThread(LPVOID vob) { ProbeOnVobAdded((void*)0x1000, vob); return 0; }

static void test_vob_bookkeeping_only_on_main_thread() {
    ProbeSetMainThread(GetCurrentThreadId());
    FakeObj a(1);
    uint32_t foreign0 = ProbeForeignThreadCalls();
    HANDLE t = CreateThread(nullptr, 0, AddFromOtherThread, a.ptr(), 0, nullptr);
    WaitForSingleObject(t, INFINITE); CloseHandle(t);
    CHECK(VobCount((void*)0x1000) == 0);
    CHECK(ProbeForeignThreadCalls() == foreign0 + 1);
    ProbeOnVobAdded((void*)0x1000, a.ptr());
    CHECK(VobCount((void*)0x1000) == 1);
    ProbeOnDispose((void*)0x1000);
}

static void test_classdef_read_without_calling() {
    FakeObj v(g2::ClassDef_oCNpc);
    CHECK(ProbeClassDefOf(v.ptr()) == g2::ClassDef_oCNpc);
}

static void* const kW1 = (void*)0x1000;
static void* const kW2 = (void*)0x2000;

static void test_vob_set_tracks_add_remove() {
    ProbeOnDispose(kW1);
    FakeObj a(1), b(2), c(3);
    ProbeOnVobAdded(kW1, a.ptr()); ProbeOnVobAdded(kW1, b.ptr()); ProbeOnVobAdded(kW1, c.ptr());
    ProbeOnVobRemoved(kW1, b.ptr());
    CHECK(VobCount(kW1) == 2);
    ProbeOnDispose(kW1);
}

// Session 1: disposing a small extra world (inventory view) wiped the main level's vob set.
static void test_vob_sets_are_per_world() {
    FakeObj a(1), b(2), c(3);
    ProbeOnVobAdded(kW1, a.ptr()); ProbeOnVobAdded(kW1, b.ptr());
    ProbeOnVobAdded(kW2, c.ptr());
    CHECK(VobCount(kW1) == 2 && VobCount(kW2) == 1);
    CHECK(ProbeSampledWorld() == kW1);          // the largest world is the level
    ProbeOnDispose(kW2);
    CHECK(VobCount(kW1) == 2 && VobCount(kW2) == 0);
    ProbeOnVobRemoved(kW2, a.ptr());             // removal from another world leaves kW1 alone
    CHECK(VobCount(kW1) == 2);
    ProbeOnDispose(kW1);
    CHECK(ProbeSampledWorld() == nullptr);
}

// Session 1: a VirtualQuery per field read over 23k vobs stalled the game 0.4-0.9 s per sample.
static void test_sampling_queries_memory_map_rarely() {
    const int n = 20000, stride = 0x200;
    FakeObj proto(3);   // supplies the vtable and code bytes every fake vob points at
    auto block = (uint8_t*)VirtualAlloc(nullptr, (size_t)n * stride, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    for (int i = 0; i < n; ++i) {
        memcpy(block + (size_t)i * stride, proto.ptr(), sizeof(void*));
        ProbeOnVobAdded(kW1, block + (size_t)i * stride);
    }
    uint32_t q0 = ProbeMemQueries();
    DWORD t0 = GetTickCount();
    ProbeSampleNow();
    DWORD ms = GetTickCount() - t0;
    uint32_t q = ProbeMemQueries() - q0;
    printf("  %d vobs: %u memory queries, %lu ms\n", n, q, ms);
    CHECK(q < 200);
    CHECK(!ProbeItemDisabled("vobs"));
    std::string log = ReadFileStr(std::wstring(ModuleDir()) + L"gothic_d3d12.log");
    CHECK(log.find("cd00000003=20000") != std::string::npos);
    ProbeOnDispose(kW1);
    VirtualFree(block, 0, MEM_RELEASE);
}

static void test_world_cleared_on_dispose() {
    auto world = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    auto vob = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    ProbeOnFrame(world);
    ProbeOnVobAdded(world, vob);
    ProbeOnDispose(world);
    CHECK(VobCount(world) == 0);
    DWORD old;
    VirtualProtect(world, 0x1000, PAGE_READWRITE | PAGE_GUARD, &old);   // any read clears the guard
    VirtualProtect(vob, 0x1000, PAGE_READWRITE | PAGE_GUARD, &old);
    ProbeSampleNow();
    MEMORY_BASIC_INFORMATION mi;
    VirtualQuery(world, &mi, sizeof(mi)); CHECK((mi.Protect & PAGE_GUARD) != 0);
    VirtualQuery(vob, &mi, sizeof(mi)); CHECK((mi.Protect & PAGE_GUARD) != 0);
    VirtualFree(world, 0, MEM_RELEASE);
    VirtualFree(vob, 0, MEM_RELEASE);
}

static void test_probe_survives_bad_pointer() {
    ProbeOnDispose(kW1);
    auto page = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
    ProbeOnVobAdded(kW1, page);
    for (int i = 0; i < 3; ++i) ProbeSampleNow();
    CHECK(ProbeItemDisabled("vobs"));
    std::string log = ReadFileStr(std::wstring(ModuleDir()) + L"gothic_d3d12.log");
    CHECK(log.find("probe: vobs faults=3 (disabled)") != std::string::npos);
    ProbeOnDispose(kW1);
    VirtualFree(page, 0, MEM_RELEASE);
}

static void SetLight(FakeObj& l, float x, float range, uint32_t color, uint32_t info) {
    l.set<float>(g2::Vob_WorldPosX, x); l.set<uint32_t>(g2::Light_Color, color);
    l.set<float>(g2::Light_Range, range); l.set<uint32_t>(g2::Light_Info, info);
}
static void test_moving_lights_are_committed_fresh_and_fade_with_distance() {
    const float cam[3] = {};
    WorldLight out[4];
    FakeObj lamp(g2::ClassDef_zCVobLight), baked(g2::ClassDef_zCVobLight), off(g2::ClassDef_zCVobLight), far1(g2::ClassDef_zCVobLight), item(g2::ClassDef_oCItem);
    SetLight(lamp, 500, 400, 0xFFFF8000u, 0x2A); SetLight(baked, 500, 400, 0xFFFFFFFFu, 0x12B);   // bit 0: static
    SetLight(off, 500, 0, 0xFFFFFFFFu, 0x2A); SetLight(far1, kDynLightReach * 0.9f, 400, 0xFFFF8000u, 0x2A);
    for (FakeObj* o : {&lamp, &baked, &off, &far1, &item}) ProbeOnVobAdded(kW1, o->ptr());
    CHECK(DynLightsCommit(out, 4, cam) == 2);
    CHECK(out[0].pos[0] == 500 && out[0].range == 400 && fabsf(out[0].color[0] - 1) < 1e-4f && fabsf(out[0].color[1] - 128 / 255.0f) < 1e-4f && out[0].color[2] == 0);
    CHECK(out[1].color[0] > 0.01f && out[1].color[0] < 0.5f && out[1].id != out[0].id);
    lamp.set<uint32_t>(g2::Light_Color, 0xFF800000u); lamp.set<float>(g2::Vob_WorldPosX, kDynLightReach + 1);
    CHECK(DynLightsCommit(out, 4, cam) == 1);                          // it moved out of reach
    lamp.set<float>(g2::Vob_WorldPosX, 100.0f);
    CHECK(DynLightsCommit(out, 4, cam) == 2 && fabsf(out[0].color[0] - 128 / 255.0f) < 1e-4f);   // it flickers
    ProbeOnVobRemoved(kW1, lamp.ptr());
    CHECK(DynLightsCommit(out, 4, cam) == 1);
    ProbeOnDispose(kW1);
    CHECK(DynLightsCommit(out, 4, cam) == 0);
}
static void test_static_lights_are_sent_for_ray_tracing() {
    const float cam[3] = {};
    WorldLight out[4];
    FakeObj baked(g2::ClassDef_zCVobLight);
    SetLight(baked, 500, 400, 0xFF800000u, 0x12B);
    ProbeOnVobAdded(kW1, baked.ptr());
    CHECK(DynLightsCommit(out, 4, cam) == 0);                          // in the baked light already
    DynLightsWantStatic(true);
    CHECK(DynLightsCommit(out, 4, cam) == 1 && out[0].range == 400);
    DynLightsWantStatic(false);
    CHECK(DynLightsCommit(out, 4, cam) == 0);
    ProbeOnDispose(kW1);
}
static void test_light_strength_is_continuous_over_distance() {        // no step above 3 % within a metre
    const float cam[3] = {};
    WorldLight out[1];
    FakeObj lamp(g2::ClassDef_zCVobLight);
    SetLight(lamp, 0, 400, 0xFFFFFFFFu, 0x2A);
    ProbeOnVobAdded(kW1, lamp.ptr());
    float before = 1, worst = 0;
    for (float x = 0; x < kDynLightReach + 500; x += 100) {
        lamp.set<float>(g2::Vob_WorldPosX, x);
        const float now = DynLightsCommit(out, 1, cam) ? out[0].color[0] : 0;
        worst = fmaxf(worst, fabsf(now - before));
        before = now;
    }
    CHECK(worst < 0.03f && before == 0);
    ProbeOnDispose(kW1);
}
static void test_lights_without_room_leave_smoothly() {   // the first one left out has strength 0, its neighbour hardly any
    const float cam[3] = {};
    std::vector<FakeObj*> l;
    for (int i = 0; i < 20; ++i) { l.push_back(new FakeObj(g2::ClassDef_zCVobLight)); SetLight(*l[i], 100.0f * (i + 1), 300, 0xFFFFFFFFu, 0x2A); ProbeOnVobAdded(kW1, l[i]->ptr()); }
    WorldLight out[10];
    CHECK(DynLightsCommit(out, 10, cam) == 10);
    CHECK(out[0].color[0] == 1 && out[0].pos[0] == 100 && out[9].pos[0] == 1000 && out[9].color[0] < 0.25f);
    ProbeOnDispose(kW1);
    for (FakeObj* o : l) delete o;
}

static void test_light_fields_decode() {
    FakeObj l(g2::ClassDef_zCVobLight);
    l.set<float>(g2::Vob_WorldPosX, 100.0f); l.set<float>(g2::Vob_WorldPosY, 200.0f); l.set<float>(g2::Vob_WorldPosZ, -300.0f);
    l.set<uint32_t>(g2::Light_Color, 0xFF8040C0u);
    l.set<float>(g2::Light_Range, 1500.0f);
    l.set<uint32_t>(g2::Light_Info, 0x20u);
    ProbeLight li;
    CHECK(ProbeDecodeLight(l.ptr(), &li));
    CHECK(li.info == 0x20u);
    CHECK(li.range == 1500.0f);
    CHECK(li.r == 0x80 && li.g == 0x40 && li.b == 0xC0);
    CHECK(li.pos[0] == 100.0f && li.pos[1] == 200.0f && li.pos[2] == -300.0f);
    FakeObj notLight(g2::ClassDef_oCItem);
    CHECK(!ProbeDecodeLight(notLight.ptr(), &li));
}

// [Renderer] Mode=d3d12 is honoured only on the supported exe; anything else renders through GOG's wrapper.
static void test_unsupported_exe_forces_gog() {
    CHECK(ChooseRenderer(ExeBuild::Unknown, "d3d12") == RendererMode::Gog);
    CHECK(ChooseRenderer(ExeBuild::G2_26Fix4GB, "d3d12") == RendererMode::D3D12);
    CHECK(ChooseRenderer(ExeBuild::G2_26Fix, "D3D12") == RendererMode::D3D12);
    CHECK(ChooseRenderer(ExeBuild::G2_26Fix4GB, "gog") == RendererMode::Gog);
    CHECK(ChooseRenderer(ExeBuild::G2_26Fix4GB, "") == RendererMode::Gog);
    CHECK(ChooseRenderer(ExeBuild::G2_26Fix4GB, "nonsense") == RendererMode::Gog);
}

// Mode gog (the default; the test exe is unsupported anyway): DirectDrawCreateEx returns GOG's object.
static void test_mode_gog_forwards_create() {
    HMODULE m = LoadLibraryW((ExeDir() + L"fwd\\ddraw.dll").c_str());
    HMODULE gog = GetModuleHandleW(L"ddraw_gog.dll");
    auto create = m ? (HRESULT(WINAPI*)(GUID*, LPVOID*, REFIID, IUnknown*))GetProcAddress(m, "DirectDrawCreateEx") : nullptr;
    CHECK(create && gog);
    if (!create || !gog) return;
    IUnknown* dd = nullptr;
    CHECK(create(nullptr, (void**)&dd, IID_IDirectDraw7, nullptr) == DD_OK && dd);
    if (!dd) return;
    HMODULE owner = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) * (void**)dd, &owner);
    CHECK(owner == gog);
    dd->Release();
}

// ---- Phase 1B Task 1: draw origins and the world mesh dump
// Session 1 showed the stack scan returns stale addresses; draws are classified by engine phase instead:
// inside zCWorld::Render, inside zCBspTree::Render (vobs), inside the renderer's poly flush (world batches).
static void test_draw_phase_counts() {
    DrawOriginReset();
    CHECK(CurrentDrawPhase() == DrawPhase::Outside);
    NoteDrawOriginFor(0x1C4, 6);
    SetDrawPhaseFlag(DrawPhase::World, true);
    SetDrawPhaseFlag(DrawPhase::Bsp, true);
    CHECK(CurrentDrawPhase() == DrawPhase::Bsp);
    NoteDrawOriginFor(0x112, 4);
    SetDrawPhaseFlag(DrawPhase::Bsp, false);
    SetDrawPhaseFlag(DrawPhase::Flush, true);
    CHECK(CurrentDrawPhase() == DrawPhase::Flush);
    NoteDrawOriginFor(0x252, 4);
    NoteDrawOriginFor(0x252, 4);
    SetDrawPhaseFlag(DrawPhase::Flush, false);
    CHECK(CurrentDrawPhase() == DrawPhase::World);
    SetDrawPhaseFlag(DrawPhase::World, false);
    CHECK(DrawOriginCount(0x1C4, DrawPhase::Outside) == 1);
    CHECK(DrawOriginCount(0x112, DrawPhase::Bsp) == 1);
    CHECK(DrawOriginCount(0x252, DrawPhase::Flush) == 2);
    CHECK(DrawOriginCount(0x252, DrawPhase::Bsp) == 0);
}

static void test_drop_modes() {
    CHECK(!ShouldDropDraw(0, 0x252, DrawPhase::Flush));                  // 0: nothing dropped
    CHECK(ShouldDropDraw(1, 0x112, DrawPhase::Flush));                   // 1: everything in the flush
    CHECK(!ShouldDropDraw(1, 0x112, DrawPhase::Bsp));
    CHECK(ShouldDropDraw(2, 0x252, DrawPhase::Outside));                 // 2: fvf 0x252 anywhere
    CHECK(!ShouldDropDraw(2, 0x142, DrawPhase::Flush));
    CHECK(ShouldDropDraw(3, 0x1C4, DrawPhase::World));                   // 3: fans inside the world render
    CHECK(!ShouldDropDraw(3, 0x1C4, DrawPhase::Outside));                //    (UI fans stay)
    CHECK(ShouldDropDraw(4, 0x142, DrawPhase::Bsp));                     // 4: everything inside zCBspTree::Render
    CHECK(ShouldDropDraw(5, 0x142, DrawPhase::Flush));                   // 5: fvf 0x142 inside the world render
    CHECK(!ShouldDropDraw(5, 0x142, DrawPhase::Outside));
    CHECK(ShouldDropDraw(6, 0x112, DrawPhase::Bsp));                     // 6: fvf 0x112 anywhere
    CHECK(kDropModes == 7);
}

struct FakeVertex { float p[3]; int a, b; };
struct FakeFeature { float n[3]; uint32_t lightStat, lightDyn; float u, v; };
struct FakeString { void* vt; uint32_t alloc; const char* ptr; uint32_t len, res; };
struct FakePolyWorld {
    FakeVertex v[4] = {{{0, 0, 0}}, {{100, 0, 0}}, {{100, 0, 100}}, {{0, 0, 100}}};
    FakeFeature f[4] = {{{0, 1, 0}, 0xFF808080, 0, 0, 0}, {{0, 1, 0}, 0xFF808080, 0, 1, 0},
                        {{0, 1, 0}, 0xFF404040, 0, 1, 1}, {{0, 1, 0}, 0xFF404040, 0, 0, 1}};
    void* vp[4]; void* fp[4];
    alignas(4) uint8_t poly[2][0x40] = {};
    alignas(4) uint8_t material[0x100] = {};
    alignas(4) uint8_t texture[0x100] = {};
    alignas(4) uint8_t lightmap[0x60] = {};
    void* polyList[2];
    alignas(4) uint8_t tree[0x60] = {};
    template <class T> static void put(uint8_t* m, size_t off, T x) { memcpy(m + off, &x, sizeof(T)); }
    FakePolyWorld() {
        for (int i = 0; i < 4; ++i) { vp[i] = &v[i]; fp[i] = &f[i]; }
        FakeString tn = {nullptr, 0, "STONE_WALL.TGA", 14, 14}, mn = {nullptr, 0, "STONE", 5, 5};
        memcpy(texture + 0x10, &tn, sizeof(tn));
        memcpy(material + 0x10, &mn, sizeof(mn));
        put<void*>(material, 0x34, texture);
        put<uint32_t>(material, 0x38, 0xFFC0C0C0);
        float lm[9] = {1, 2, 3, 0, 0, 0.01f, 0.01f, 0, 0};
        memcpy(lightmap + 0x24, lm, sizeof(lm));
        put<void*>(lightmap, 0x48, texture);
        for (int k = 0; k < 2; ++k) {
            put<void*>(poly[k], 0x00, vp);
            put<void*>(poly[k], 0x18, material);
            put<void*>(poly[k], 0x2C, fp);
            put<uint8_t>(poly[k], 0x30, k == 0 ? 4 : 3);
            polyList[k] = poly[k];
        }
        put<void*>(poly[1], 0x1C, lightmap);
        put<void*>(tree, 0x10, polyList);
        put<int>(tree, 0x24, 2);
    }
};

static void test_world_poly_reads_fake_polygon() {
    FakePolyWorld w;
    WorldPoly p;
    CHECK(ReadWorldPoly(w.poly[0], &p));
    CHECK(p.n == 4);
    CHECK(p.pos[1][0] == 100.0f && p.pos[2][2] == 100.0f);
    CHECK(p.uv[2][0] == 1.0f && p.uv[2][1] == 1.0f);
    CHECK(p.nrm[0][1] == 1.0f);
    CHECK(p.lightStat[3] == 0xFF404040);
    CHECK(p.material == (uintptr_t)w.material);
    CHECK(p.lightmap == 0);
    CHECK(ReadWorldPoly(w.poly[1], &p));
    CHECK(p.n == 3 && p.lightmap == (uintptr_t)w.lightmap);
    CHECK(p.lmOrigin[0] == 1.0f && p.lmUp[2] == 0.01f && p.lmRight[0] == 0.01f);
    CHECK(p.lmTexture == (uintptr_t)w.texture);
    char name[64];
    CHECK(ReadZString(w.texture + 0x10, name, sizeof(name)) && !strcmp(name, "STONE_WALL.TGA"));
    w.put<uint8_t>(w.poly[0], 0x30, 0);
    CHECK(!ReadWorldPoly(w.poly[0], &p));
    w.put<uint8_t>(w.poly[0], 0x30, kMaxPolyVerts + 1);
    CHECK(!ReadWorldPoly(w.poly[0], &p));
    auto bad = (uint8_t*)VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_NOACCESS);
    CHECK(!ReadWorldPoly(bad, &p));
    VirtualFree(bad, 0, MEM_RELEASE);
}

static void test_world_dump_writes_file() {
    FakePolyWorld w;
    std::wstring path = std::wstring(ModuleDir()) + L"test_world.bin";
    CHECK(DumpWorld(w.tree, path.c_str()) == 2);
    std::string f = ReadFileStr(path);
    CHECK(f.size() > 16 && !memcmp(f.data(), "G2WD", 4));
    uint32_t hdr[4];
    if (f.size() >= 16) memcpy(hdr, f.data(), 16);
    CHECK(hdr[1] == 1 && hdr[2] == 2 && hdr[3] == 1);   // version, polys, materials
    CHECK(f.find("STONE_WALL.TGA") != std::string::npos);
    DeleteFileW(path.c_str());
}

// A world of any number of polygons over the 4 corners of a 100x100 quad (n = 3 or 4), each with its own material.
struct FakeMat {
    alignas(4) uint8_t m[0x100] = {};
    alignas(4) uint8_t tex[0x100] = {};
    FakeString name;
    FakeMat(const char* n, uint32_t alphaFunc, uint32_t texFlags) {
        name = {nullptr, 0, n, (uint32_t)strlen(n), (uint32_t)strlen(n)};
        memcpy(m + 0x10, &name, sizeof(name));
        FakePolyWorld::put<void*>(m, 0x34, tex);
        FakePolyWorld::put<uint32_t>(m, 0x38, 0xFFC0C0C0);
        FakePolyWorld::put<uint32_t>(m, 0x74, alphaFunc);
        FakePolyWorld::put<uint32_t>(tex, 0x88, texFlags);
    }
    FakeString texName;
    void TexName(const char* n) { texName = {nullptr, 0, n, (uint32_t)strlen(n), (uint32_t)strlen(n)}; memcpy(tex + 0x10, &texName, sizeof(texName)); }
};
static void test_material_water_info_reads_fake_material() {
    FakeMat m("WATER_SEA", 2, 0);
    FakePolyWorld::put<uint32_t>(m.m, 0x40, 5);        // matGroup WATER
    FakePolyWorld::put<uint32_t>(m.m, 0x70, 0x4);      // texAniMap on
    FakePolyWorld::put<uint32_t>(m.m, 0x7C, 2);        // wave mode
    FakePolyWorld::put<float>(m.m, 0x80, 1.5f);
    FakePolyWorld::put<float>(m.m, 0x84, 30.0f);
    FakePolyWorld::put<float>(m.m, 0x88, 100.0f);
    FakePolyWorld::put<float>(m.m, 0x94, 0.01f);
    FakePolyWorld::put<float>(m.m, 0x98, -0.02f);
    MaterialWaterInfo w;
    CHECK(ReadMaterialWaterInfo(m.m, &w));
    CHECK(w.matGroup == 5 && w.alphaFunc == 2 && w.flags == 0x4 && w.waveMode == 2);
    CHECK(w.waveSpeed == 1.5f && w.waveMaxAmp == 30.0f && w.waveGrid == 100.0f);
    CHECK(w.flow[0] == 0.01f && w.flow[1] == -0.02f);
    CHECK(!ReadMaterialWaterInfo(nullptr, &w));
}
static void test_census_groups_draws_by_signature() {
    CensusDraw a = {"object", "WEB.3DS", 0x112, 4, 30, 5, 6, 0, 2, 128, 128, 1.0f}, faded = a;
    faded.alpha = 0.4f;
    CHECK(CensusNote(a));
    CHECK(!CensusNote(a));
    a.nv = 99;                       // the vertex count is not part of the signature
    CHECK(!CensusNote(a) && CensusCount(a) == 3);
    CHECK(CensusNote(faded) && CensusCount(faded) == 1);
    CensusReport();
    CHECK(CensusCount(a) == 0 && !CensusNote(a) && CensusCount(a) == 1);   // counted again, not "new" again
}
static void test_vob_wind_reads_fake_vob() {
    alignas(4) uint8_t vob[0x120] = {};
    FakePolyWorld::put<uint32_t>(vob, 0xD4, 2);
    FakePolyWorld::put<float>(vob, 0xD8, 0.75f);
    uint32_t mode = 0;
    float strength = 0;
    CHECK(ReadVobWind(vob, &mode, &strength));
    CHECK(mode == 2 && strength == 0.75f);
    CHECK(!ReadVobWind(nullptr, &mode, &strength));
}

static void test_faded_vob_left_to_stream() {
    // final review 2: a model the engine draws see-through (ghosts, fades) must not also be drawn solid by g2render
    alignas(4) uint8_t vob[0x120] = {};
    CHECK(!VobFaded(vob));                                    // visual alpha off
    FakePolyWorld::put<uint32_t>(vob, 0x104, 0x4);            // zCVob flags: visual alpha on
    FakePolyWorld::put<float>(vob, 0xCC, 0.5f);
    CHECK(VobFaded(vob));
    FakePolyWorld::put<float>(vob, 0xCC, 1.0f);               // on, but fully opaque: g2render may draw it
    CHECK(!VobFaded(vob));
    CHECK(!VobFaded(nullptr));
}

static void test_model_header_reads_fake_model() {
    alignas(4) uint8_t model[0x200] = {}, vob[16] = {};
    void* nodes[3] = {vob, vob, vob};
    void* skins[1] = {vob};
    FakePolyWorld::put<void*>(model, 0x60, vob);
    FakePolyWorld::put<void*>(model, 0x70, nodes);  FakePolyWorld::put<int>(model, 0x74, 4); FakePolyWorld::put<int>(model, 0x78, 3);
    FakePolyWorld::put<void*>(model, 0x7C, skins);  FakePolyWorld::put<int>(model, 0x80, 1); FakePolyWorld::put<int>(model, 0x84, 1);
    FakePolyWorld::put<int>(model, 0xA0, 2);   // attached vobs: zCList-like count at the array's third dword
    FakePolyWorld::put<float>(model, 0x128, 0.5f);
    FakePolyWorld::put<float>(model, 0x12C, 1.1f);
    ModelHeaderInfo h;
    CHECK(ReadModelHeader(model, &h));
    CHECK(h.homeVob == vob && h.nodeCount == 3 && h.softSkinCount == 1 && h.attachedCount == 2);
    CHECK(h.nodes == (uintptr_t)nodes && h.softSkins == (uintptr_t)skins);
    CHECK(h.fatness == 0.5f && h.scale == 1.1f);
    CHECK(!ReadModelHeader(nullptr, &h));
}

struct FakeMesh {
    FakeVertex v[4] = {{{0, 0, 0}}, {{100, 0, 0}}, {{100, 0, 100}}, {{0, 0, 100}}};
    FakeFeature f[4] = {{{0, 1, 0}, 0xFF101010, 0, 0, 0}, {{0, 1, 0}, 0xFF202020, 0, 1, 0},
                        {{0, 1, 0}, 0xFF303030, 0, 1, 1}, {{0, 1, 0}, 0xFF404040, 0, 0, 1}};
    void* vp[4]; void* fp[4];
    std::vector<std::vector<uint8_t>> polys;
    std::vector<void*> list;
    alignas(4) uint8_t tree[0x60] = {};
    std::deque<std::array<FakeVertex, 4>> moved;      // quads placed at an x offset (own vertices)
    std::deque<std::array<void*, 4>> movedPtr;
    FakeMesh() { for (int i = 0; i < 4; ++i) { vp[i] = &v[i]; fp[i] = &f[i]; } }
    void Add(FakeMat& mat, uint8_t n, float dx = 0) {
        void** verts = vp;
        if (dx != 0) {
            moved.emplace_back();
            movedPtr.emplace_back();
            for (int i = 0; i < 4; ++i) { moved.back()[i] = v[i]; moved.back()[i].p[0] += dx; movedPtr.back()[i] = &moved.back()[i]; }
            verts = movedPtr.back().data();
        }
        polys.emplace_back(0x40, 0);
        FakePolyWorld::put<void*>(polys.back().data(), 0x00, verts);
        FakePolyWorld::put<void*>(polys.back().data(), 0x18, mat.m);
        FakePolyWorld::put<void*>(polys.back().data(), 0x2C, fp);
        FakePolyWorld::put<uint8_t>(polys.back().data(), 0x30, n);
    }
    void* Tree() {
        list.clear();
        for (auto& p : polys) list.push_back(p.data());
        FakePolyWorld::put<void*>(tree, 0x10, list.data());
        FakePolyWorld::put<int>(tree, 0x24, (int)list.size());
        return tree;
    }
};
static const WorldVertex* Verts(const std::vector<uint8_t>& b, const WorldHeader& h) { return (const WorldVertex*)(b.data() + h.vtxOffset); }
static const uint32_t* Idx(const std::vector<uint8_t>& b, const WorldHeader& h) { return (const uint32_t*)(b.data() + h.idxOffset); }
static const WorldGroup* Groups(const std::vector<uint8_t>& b, const WorldHeader& h) { return (const WorldGroup*)(b.data() + h.groupOffset); }
static const WorldMaterial* Mats(const std::vector<uint8_t>& b, const WorldHeader& h) { return (const WorldMaterial*)(b.data() + h.matOffset); }

static void test_quad_becomes_two_triangles() {
    FakeMat a("STONE", 1, 0);
    FakeMesh mesh;
    mesh.Add(a, 4);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.magic == G2WORLD_MAGIC);
    CHECK(h.vtxCount == 4 && h.idxCount == 6 && h.matCount == 1 && h.groupCount == 1);
    CHECK(!memcmp(blob.data(), &h, sizeof(h)));   // the header is also at the start of the blob
    const uint32_t* ix = Idx(blob, h);
    const uint32_t want[6] = {0, 1, 2, 0, 2, 3};   // fan, engine winding kept
    CHECK(!memcmp(ix, want, sizeof(want)));
    const WorldVertex* v = Verts(blob, h);
    CHECK(v[2].pos[0] == 100.0f && v[2].pos[2] == 100.0f);
    CHECK(v[2].uv[0] == 1.0f && v[2].uv[1] == 1.0f);
    CHECK(v[1].nrm[1] == 1.0f);
    CHECK(v[3].color == 0xFF404040);
    CHECK(v[0].tree == 0);
    CHECK(Mats(blob, h)[0].texId == (uint32_t)(uintptr_t)a.tex && Mats(blob, h)[0].alphaMode == 0);
    CHECK(h.boundsMin[0] == 0.0f && h.boundsMax[2] == 100.0f);
}

static void test_materials_grouped() {
    FakeMat a("A", 1, 0), b("B", 1, 1 /* texture has alpha: alpha test */);
    FakeMesh mesh;
    mesh.Add(a, 3); mesh.Add(b, 3); mesh.Add(a, 3);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.matCount == 2 && h.groupCount == 2 && h.idxCount == 9 && h.vtxCount == 9);
    const WorldGroup* g = Groups(blob, h);
    const WorldMaterial* m = Mats(blob, h);
    uint32_t aGroup = m[g[0].matIndex].texId == (uint32_t)(uintptr_t)a.tex ? 0 : 1;
    CHECK(g[aGroup].indexCount == 6 && g[1 - aGroup].indexCount == 3);
    CHECK(g[0].firstIndex == 0 && g[1].firstIndex == g[0].indexCount);
    CHECK(m[g[1 - aGroup].matIndex].alphaMode == 1);
    const uint32_t* ix = Idx(blob, h);
    for (uint32_t i = 0; i < h.idxCount; ++i) CHECK(ix[i] < h.vtxCount);
}

// Trees built into the level mesh (session 2026-12-22: the trees that never swayed): trunk, branches and leaves of
// one tree share its base, top and phase; bark without leaves (stumps, logs) stays still.
static void AddTreePoly(std::vector<TreePoly>& ps, TreePart part, float x, float y0, float y1, float z, float half) {
    TreePoly p = {};
    p.part = part; p.n = 4;
    const float q[4][3] = {{x - half, y0, z}, {x + half, y0, z}, {x + half, y1, z + 1}, {x - half, y1, z + 1}};
    memcpy(p.pos, q, sizeof(q));
    ps.push_back(p);
}
static void test_tree_part_by_name() {
    CHECK(TreePartOf("NW_NATURE_TREE_04.TGA") == TREEPART_LEAF);
    CHECK(TreePartOf("nw_nature_tree_needle_03") == TREEPART_LEAF);
    CHECK(TreePartOf("NW_NATURE_BRANCH_01") == TREEPART_LEAF);
    CHECK(TreePartOf("NW_NATURE_BARK_04.TGA") == TREEPART_BARK);
    CHECK(TreePartOf("NW_NATURE_STEIN_03.TGA") == TREEPART_NONE);
    CHECK(TreePartOf("NW_CITY_STREET_01") == TREEPART_NONE);   // STREET is not a TREE
    CHECK(TreePartOf("") == TREEPART_NONE && TreePartOf(nullptr) == TREEPART_NONE);
    // Phase 4E: what the level's trees carry; only the big broad-leaved ones have these two pairs
    CHECK(LevelTreePart(TREEPART_LEAF, "NW_NATURE_TREE_NEEDLE_03.TGA") == WORLD_NEEDLES);
    CHECK(LevelTreePart(TREEPART_LEAF, "NW_NATURE_TREE_04.TGA") == WORLD_CROWN && LevelTreePart(TREEPART_LEAF, "nw_nature_branch_01") == WORLD_CROWN);
    CHECK(LevelTreePart(TREEPART_LEAF, "NW_NATURE_TREE_01") == WORLD_CROWN_SUNNY && LevelTreePart(TREEPART_LEAF, "NW_NATURE_BRANCH_04.TGA") == WORLD_CROWN_SUNNY);
    CHECK(LevelTreePart(TREEPART_LEAF, "NW_NATURE_BRANCH_07.TGA") == WORLD_LEAVES && LevelTreePart(TREEPART_LEAF, "NW_NATURE_TREE_04_ROUND.TGA") == WORLD_LEAVES);
    CHECK(LevelTreePart(TREEPART_BARK, "NW_NATURE_BARK_04.TGA") == WORLD_BARK && LevelTreePart(TREEPART_NONE, "NW_NATURE_TREE_04.TGA") == WORLD_NO_TREE);
}
static void test_trees_grouped_from_level_mesh() {
    std::vector<TreePoly> ps;
    AddTreePoly(ps, TREEPART_BARK, 0, 100, 1100, 0, 50);         // 0 trunk A: base 100
    AddTreePoly(ps, TREEPART_BARK, 60, 700, 900, 0, 60);         // 1 a branch of A, not welded to it
    AddTreePoly(ps, TREEPART_LEAF, 0, 600, 1600, 0, 400);        // 2 crown of A
    AddTreePoly(ps, TREEPART_BARK, 2000, 0, 1000, 0, 50);        // 3 trunk B: base 0
    AddTreePoly(ps, TREEPART_LEAF, 2000, 500, 1500, 0, 400);     // 4 crown of B
    AddTreePoly(ps, TREEPART_BARK, 5000, 0, 60, 0, 50);          // 5 a stump
    AddTreePoly(ps, TREEPART_LEAF, 8000, 0, 150, 0, 100);        // 6 a bush, no trunk
    std::vector<uint32_t> of;
    std::vector<WorldTree> trees;
    GroupTrees(ps, 1.0f, &of, &trees);
    CHECK(of.size() == ps.size() && !trees.empty() && trees[0].wind == 0);   // entry 0: not a tree
    CHECK(of[0] && of[0] == of[1] && of[0] == of[2]);
    CHECK(of[3] && of[3] == of[4] && of[3] != of[0]);
    CHECK(of[5] == 0);                                           // nothing to move
    CHECK(of[6] && of[6] != of[0]);
    const WorldTree a = trees[of[0]], b = trees[of[3]], bush = trees[of[6]];
    CHECK(a.minY == 100 && a.maxY == 1600 && b.minY == 0 && b.maxY == 1500);
    CHECK(a.wind > 0.3f && a.wind < 1.0f && a.phase != b.phase);
    CHECK(bush.wind > 0 && bush.wind < a.wind);
    GroupTrees(ps, 0.0f, &of, &trees);                           // [Wind] Amplitude=0: everything still
    for (uint32_t t : of) CHECK(t == 0);
}
static void test_level_mesh_trees_extracted() {
    FakeMat bark("NW_NATURE_BARK_04", 1, 0), leaf("NW_NATURE_TREE_04", 1, 1), stone("STONE", 1, 0);
    FakeMesh mesh;
    for (auto& v : mesh.v) v.p[1] = v.p[2] * 10;                 // stand the quad up: 0..1000
    mesh.Add(bark, 4); mesh.Add(leaf, 4); mesh.Add(stone, 4);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    WorldTreesEnable(true, 1.0f);
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.treeCount == 2);                                     // entry 0 + the tree
    const WorldTree* t = (const WorldTree*)(blob.data() + h.treeOffset);
    CHECK(t[1].minY == 0 && t[1].maxY == 1000 && t[1].wind > 0);
    uint32_t inTree = 0;
    for (uint32_t i = 0; i < h.vtxCount; ++i) inTree += Verts(blob, h)[i].tree == 1;
    CHECK(h.vtxCount == 12 && inTree == 8);
    WorldTreesEnable(false, 1.0f);                               // [Vegetation] Source=stream: as before
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.treeCount == 1);
    for (uint32_t i = 0; i < h.vtxCount; ++i) CHECK(Verts(blob, h)[i].tree == 0);
}

// ---- Phase 1G: the sky controller
struct FakeSky {
    alignas(4) uint8_t b[0x700] = {};
    float& f(size_t off) { return *(float*)(b + off); }
    FakeSky(float time) {   // the values of a real controller (2026-12-22)
        f(0x80) = time; f(0x69C) = 0.25f; *(int*)(b + 0x30) = 1;   // 1 rain, 0 snow
        const float sun[7] = {200, -0.514f, 0, 0.857f, 1, 0, 0}, moon[7] = {400, -0.351f, 0, 0.936f, 1, 0, 0};
        memcpy(b + 0x5F4 + 0x24, sun, sizeof(sun)); memcpy(b + 0x634 + 0x24, moon, sizeof(moon));
    }
};
static void test_sky_state_from_controller() {
    SkyState s;
    FakeSky noon(0.0f), midnight(0.5f), rise(0.7f), set(0.3f), before(0.999f), after(0.001f);
    CHECK(ReadSkyState(noon.b, &s) && s.on == 1 && s.time == 0 && s.rain == 0.25f && s.snow == 0);
    CHECK(s.sunDir[1] > 0.8f && fabsf(s.sunDir[2]) < 0.01f && s.moonDir[1] < 0);
    CHECK(fabsf(s.sunDir[0] * s.sunDir[0] + s.sunDir[1] * s.sunDir[1] + s.sunDir[2] * s.sunDir[2] - 1) < 1e-3f);
    CHECK(ReadSkyState(midnight.b, &s) && s.sunDir[1] < -0.5f && s.moonDir[1] > 0.8f);
    CHECK(ReadSkyState(rise.b, &s) && fabsf(s.sunDir[1]) < 0.01f && s.sunDir[2] > 0.8f);     // the engine's 4:48
    CHECK(ReadSkyState(set.b, &s) && fabsf(s.sunDir[1]) < 0.01f && s.sunDir[2] < -0.8f);     // and 19:12, opposite
    SkyState a, z;
    CHECK(ReadSkyState(before.b, &a) && ReadSkyState(after.b, &z));
    CHECK(fabsf(a.sunDir[2] - z.sunDir[2]) < 0.02f);                                          // no jump at noon
}
static void test_sky_state_tells_snow_from_rain() {
    SkyState s;
    FakeSky c(0.1f);
    CHECK(ReadSkyState(c.b, &s) && s.snow == 0);
    *(int*)(c.b + 0x30) = 0;
    CHECK(ReadSkyState(c.b, &s) && s.snow == 1 && s.rain == 0.25f);
}
static void test_sky_clock_is_fine_grained() {   // rain falls 11 m/s: a clock in 16 ms steps shows as judder
    const float start = SkyClock();
    float last = start, step = 0;
    int steps = 0;
    for (LARGE_INTEGER f, a, b = (QueryPerformanceFrequency(&f), QueryPerformanceCounter(&a), a); (b.QuadPart - a.QuadPart) * 20 < f.QuadPart; QueryPerformanceCounter(&b)) {
        const float t = SkyClock();
        if (t != last) { step = fmaxf(step, t - last); ++steps; last = t; }
    }
    CHECK(fabsf(last - start - 0.05f) < 0.005f && steps > 50);
}
static void test_sky_state_rejects_bad_controllers() {
    SkyState s;
    memset(&s, 0xFF, sizeof(s));
    CHECK(!ReadSkyState(nullptr, &s) && s.on == 0);
    CHECK(!ReadSkyState((const void*)(uintptr_t)16, &s) && s.on == 0);
    FakeSky wild(7.0f), nan(0.2f), empty(0.2f), wet(0.2f), dive(0.2f);
    nan.f(0x80) = sqrtf(-1.0f);
    memset(empty.b + 0x5F4, 0, 0x80);          // an indoor controller, or one not built yet
    wet.f(0x69C) = 40;
    *(int*)(dive.b + 0x4C) = 1;                // the camera is under water
    CHECK(!ReadSkyState(wild.b, &s) && s.on == 0);
    CHECK(!ReadSkyState(nan.b, &s) && s.on == 0);
    CHECK(!ReadSkyState(empty.b, &s) && s.on == 0);
    CHECK(ReadSkyState(wet.b, &s) && s.rain == 1);
    CHECK(ReadSkyState(dive.b, &s) && s.on == 0 && fabsf(s.sunDir[0]) + fabsf(s.sunDir[1]) > 0.5f);   // no sky to draw, but its light goes on
    CHECK(!SkyControllerIsOutdoor(wild.b) && !SkyControllerIsOutdoor(nullptr));
}

static void test_autotest_script_parsed() {
    AutoScript s;
    std::string e;
    CHECK(ParseAutoScript("slot 1  # the town\r\nwait 2.5\npos 1 -2 3\nlook 4 5\ntime 12 30\nshot\n\nquit", &s, &e));
    CHECK(s.slot == 1 && s.steps.size() == 6);
    CHECK(s.steps[0].kind == AutoStep::Wait && s.steps[0].a[0] == 2.5f);
    CHECK(s.steps[1].kind == AutoStep::Pos && s.steps[1].a[1] == -2 && s.steps[1].a[2] == 3);
    CHECK(s.steps[3].kind == AutoStep::Time && s.steps[3].a[1] == 30 && s.steps[5].kind == AutoStep::Quit);
    CHECK(!ParseAutoScript("slot 1\npos 1 2\n", &s, &e) && e.find("line 2") == 0);   // an argument is missing
    CHECK(!ParseAutoScript("wait 1\n", &s, &e));                                      // which save?
    CHECK(!ParseAutoScript("slot 1\njump\n", &s, &e));
    CHECK(ParseAutoScript("slot 1\nset Water.Source stream\n", &s, &e) && s.steps.back().kind == AutoStep::Set && !strcmp(s.steps.back().name, "Water.Source") && !strcmp(s.steps.back().value, "stream"));
    CHECK(!ParseAutoScript("slot 1\nset Water.Colour red\n", &s, &e));                       // no such setting
    CHECK(ParseAutoScript("slot 1\nwait 2\nload 4\nrain\nshot\n", &s, &e) && s.slot == 1);   // another save, mid-session
    CHECK(s.steps.size() == 4 && s.steps[1].kind != AutoStep::Wait && s.steps[1].a[0] == 4);
    CHECK(ParseAutoScript("slot 1\nscale 0.5\n", &s, &e) && s.steps.size() == 1 && s.steps[0].kind == AutoStep::Scale && s.steps[0].a[0] == 0.5f);
    CHECK(ParseAutoScript("slot 1\nmode 0\n", &s, &e) && s.steps.size() == 1 && s.steps[0].kind == AutoStep::Mode && s.steps[0].a[0] == 0);
    CHECK(!ParseAutoScript("slot 1\nmode 3\n", &s, &e));
    CHECK(ParseAutoScript("slot 1\ndetail 1\n", &s, &e) && s.steps.size() == 1 && s.steps[0].kind == AutoStep::Detail && s.steps[0].a[0] == 1);
    CHECK(ParseAutoScript("slot 1\nlevel 2\n", &s, &e) && s.steps[0].kind == AutoStep::Level && s.steps[0].a[0] == 2);
    CHECK(!ParseAutoScript("slot 1\nlevel 3\n", &s, &e) && !ParseAutoScript("slot 1\nlevel -1\n", &s, &e));
    CHECK(ParseAutoScript("slot 1\nreward 30\n", &s, &e) && s.steps.size() == 1 && s.steps[0].kind == AutoStep::Reward && s.steps[0].a[0] == 30);
    CHECK(ParseAutoScript("slot 1\ndefeat 1\nloot 1\ntake\n", &s, &e) && s.steps.size() == 3 && s.steps[0].kind == AutoStep::Defeat && s.steps[0].a[0] == 1 && s.steps[1].kind == AutoStep::Loot && s.steps[2].kind == AutoStep::Take);
    CHECK(ParseAutoScript("slot 1\nzoom 6\n", &s, &e) && s.steps[0].kind == AutoStep::Zoom && s.steps[0].a[0] == 6);
    CHECK(ParseAutoScript("slot 1\nmeet Orc_Shaman 2\n", &s, &e) && s.steps.size() == 1 && !strcmp(s.steps[0].name, "Orc Shaman") && s.steps[0].a[0] == 2);
    CHECK(ParseAutoScript("slot 1\nwho\nmeet 12\n", &s, &e) && s.steps.size() == 2 && s.steps[1].kind == AutoStep::Meet && s.steps[1].a[0] == 12);
    CHECK(!ParseAutoScript("slot 1\ndetail 2\n", &s, &e));
    CHECK(ParseAutoScript("slot 1\nfloor 0.5\n", &s, &e) && s.steps[0].kind == AutoStep::Floor && s.steps[0].a[0] == 0.5f);
    CHECK(ParseAutoScript("slot 1\nmist 0.5\n", &s, &e) && s.steps[0].kind == AutoStep::Mist && s.steps[0].a[0] == 0.5f);
    CHECK(ParseAutoScript("slot 1\nend\n", &s, &e) && s.steps.size() == 1 && s.steps[0].kind == AutoStep::EndRenderer);
    CHECK(ParseAutoScript("slot 1\nupscale 1 2 13\nkey 200\n", &s, &e) && s.steps.size() == 2 && s.steps[0].kind == AutoStep::Upscale && s.steps[0].a[2] == 13 && s.steps[1].kind == AutoStep::Key);
}

static void test_clutter_material_flag_from_names() {
    FakeMat grass("NW_GROUND_GRASS_01", 1, 0), wall("NW_CITY_WALL", 1, 0), decal("NW_NATURE_GRASS_DECAL_01", 1, 0),
            path("NW_NATURE_TRANS_KIES_WALDBODEN_01", 1, 0), blades("NW_GRASS_BLADES", 1, 1 /* has alpha */);
    for (FakeMat* m : {&grass, &wall, &decal, &path, &blades}) memcpy(m->tex + 0x10, &m->name, sizeof(m->name));   // the picture named as the material
    FakeMesh mesh;
    mesh.Add(grass, 4); mesh.Add(wall, 4); mesh.Add(decal, 4); mesh.Add(path, 4); mesh.Add(blades, 4);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    WorldClutterMaterials(" grass, WALDBODEN ,");
    CHECK(IsClutterGround("NW_NATURE_WALDBODEN_03.TGA") && !IsClutterGround("NW_NATURE_STEIN_03") && !IsClutterGround(nullptr));
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.matCount == 5);
    const uint32_t want[5] = {1, 0, 0, 0, 0};
    for (int i = 0; i < 5; ++i) CHECK(Mats(blob, h)[i].clutter == want[i]);
    for (const char* yes : {"NW_NATURE_DARKWOOD_BODEN_01.TGA", "NW_NATURE_WBODEN_VAR_03.TGA"}) CHECK(IsForestGround(yes));
    for (const char* no : {"NW_NATURE_DARKWOOD_PATH_07.TGA", "NW_CITY_HAFENKAI_BODEN_01.TGA", "NW_NATURE_SEEBODEN_01.TGA", "NW_NATURE_DARKWOOD_BODEN_TRANS_01.TGA", ""}) CHECK(!IsForestGround(no));
    CHECK(!IsForestGround(nullptr));
    const uint32_t land[5] = {1, 0, 2, 1, 0};
    for (int i = 0; i < 5; ++i) CHECK(Mats(blob, h)[i].land == land[i]);
    for (const char* yes : {"NW_NATURE_CAVE_MOSS_01.TGA", "NW_MISC_CRYSTAL_01.TGA", "NW_NATURE_ROOT_01.TGA"}) CHECK(IsNature(yes));
    for (const char* no : {"NW_CITY_ROOF_01.TGA", "NW_MONASTERY_WOODWALL_02.TGA", "NW_MISC_MAYA_WALL_02.TGA", "NW_CITY_MOSS_WALL_01.TGA", ""}) CHECK(!IsNature(no));
    for (const char* yes : {"NW_NATURE_STEIN_07.TGA", "NW_NATURE_DARKWOOD_BODEN_01.TGA", "NW_MISC_CAVEWALL_02.TGA", "OW_SURFACE_MOUNTAIN_03.TGA", "NW_SEQ_CANYONWALL_03.TGA", "nw_nature_seesand_01.tga"}) CHECK(IsNaturalGround(yes));
    for (const char* no : {"NW_NATURE_BARK_04.TGA", "NW_CITY_STONEGROUND_01.TGA", "NW_NATURE_STAIRS_01.TGA", "NW_MONASTERY_GROUND_04.TGA", "NW_NATURE_TREE_04.TGA", "OW_ICEDRAGON_WOODWALL_01.TGA", "NW_MISC_SWAMPWATER_01.TGA", "", (const char*)nullptr}) CHECK(!IsNaturalGround(no));
    for (const char* yes : {"NW_NATURE_STEIN_07.TGA", "NW_MISC_CAVEWALL_02.TGA", "OW_SURFACE_MOUNTAIN_03.TGA", "NW_NATURE_DARKWOOD_FELS_01.TGA", "NW_DRAGONISLAND_ROCK_08_02.TGA"}) CHECK(IsRock(yes));
    for (const char* no : {"NW_NATURE_WALDBODEN_03.TGA", "NW_NATURE_DARKWOOD_FELS_TRANS_01.TGA", "NW_CITY_PFLASTERSTEIN_01.TGA", "NW_MISC_STRONG_STONEWALL_01.TGA", "OW_STONEDRAGON_GROUND_05.TGA", ""}) CHECK(!IsRock(no));
    // the other levels' names: ODFL, ODWA and ODPA are Gothic 1's floors, walls and paths, of boards as well as of grass
    for (const char* yes : {"OWODFLGRASSMI.TGA", "OWODWAMOUNTAINCLOSE.TGA", "OWODPAIGRASSDA.TGA", "OWODFLWOODGROUND.TGA", "OWODFLSTRAND.TGA", "OCODFLDARKDIRTSTONE.TGA", "OW_ICEDRAGON_SNOW_01.TGA", "OW_FIREDRAGON_VOLCANO_02.TGA", "OW_ICEDRAGON_TRANS_01.TGA",
                            "OW_STONEDRAGON_GROUND_05.TGA", "NW_DRAGONISLAND_ROCK_08_02.TGA", "NW_DRAGONISLAND_GROUND_01.TGA"}) { if (!IsNaturalGround(yes)) printf("  not ground: %s\n", yes); CHECK(IsNaturalGround(yes)); }
    for (const char* no : {"OWODFLBRETTER.TGA", "OWODWAOLDWOOD01.TGA", "OCODWAWOODMI.TGA", "OCODWABIGWOODLI.TGA", "OCODWALATTEN.TGA", "NCODWAWANDDA.TGA", "OW_STONEDRAGON_STONEWALL_06.TGA", "OW_STONEDRAGON_TOWERWALL_01.TGA", "OCODWAWEHRGANGDA.TGA",
                           "OCODWABRETTERWAND.TGA", "NCODWAPUTZ01.TGA", "OCODWAZIEGEL.TGA", "OCODWATOR.TGA", "OCODWAHUTROOFLI.TGA", "PCODWATRROCKHUT.TGA", "FMCODFLGROUNDDOOR.TGA", "NW_DRAGONISLAND_STATUE_01.TGA", "NW_DRAGONISLAND_ORCWALL_02.TGA",
                           "NW_DRAGONISLAND_ALCHEMY_RED_SHRINE_01.TGA", "NW_DRAGONISLAND_BIGDOOR_01.TGA", "NW_MISC_MAYA_GROUND_01.TGA"}) { if (IsNaturalGround(no)) printf("  not built: %s\n", no); CHECK(!IsNaturalGround(no)); }
    WorldClutterMaterials("");
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(Mats(blob, h)[0].clutter == 0);
}

static void test_blended_and_portal_polys_skipped() {
    // session DM-3: GHOSTOCCLUDER polygons are invisible occluders the game never draws (blue walls at night)
    FakeMat a("A", 1, 0), water("NW_WATER", 2, 0), portal("P:HUT_", 2, 0), ghost("GHOSTOCCLUDER", 1, 0);
    FakeMesh mesh;
    mesh.Add(a, 3); mesh.Add(water, 4); mesh.Add(portal, 4); mesh.Add(ghost, 4);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.vtxCount == 3 && h.matCount == 1);
    const WorldSkips s = WorldExtractLastSkips();   // why each skipped polygon was left out (logged per world)
    CHECK(s.blended == 1 && s.portal == 1 && s.occluder == 1);
    CHECK(s.tooFew == 0 && s.noMaterial == 0 && s.unreadable == 0);
}

static void test_doorways_are_known() {   // the game closes those of far rooms with a black panel (user 2026-12-27)
    FakeMat a("A", 1, 0), portal("P:HUT_", 2, 0);
    FakeMesh mesh;
    mesh.Add(a, 4); mesh.Add(portal, 4, 1000);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    const float in[3][3] = {{1000, 0.5f, 0}, {1100, -0.5f, 0}, {1100, 0, 100}};          // the doorway: 1000..1100, 0, 0..100
    const float part[3][3] = {{1020, 0, 10}, {1060, 0, 10}, {1060, 0, 60}};              // cut at the picture's edge
    const float wall[3][3] = {{0, 0, 0}, {100, 0, 0}, {100, 0, 100}};
    const float across[3][3] = {{1020, 0, 10}, {1060, 0, 10}, {1060, 60, 60}};
    const float beside[3][3] = {{1050, 0, 10}, {1200, 0, 10}, {1060, 0, 60}};
    CHECK(WorldIsDoorway(in, 3) && WorldIsDoorway(part, 3));
    CHECK(!WorldIsDoorway(wall, 3) && !WorldIsDoorway(across, 3) && !WorldIsDoorway(beside, 3));
    FakeMesh other;                                                                      // another level
    other.Add(a, 4);
    CHECK(WorldExtract(other.Tree(), blob.data(), blob.size(), &h));
    CHECK(!WorldIsDoorway(in, 3));
}
static void test_alpha_func_read_as_one_byte() {
    // session 1D-levelchange: after a savegame reload the bytes after the blend func are not zero
    // (NW_MISC_OLDSTONEPATH_01 read 0xFBB10101) - the func is the low byte, so these walls stay solid
    FakeMat a("A", 1, 0);
    FakePolyWorld::put<uint32_t>(a.m, 0x74, 0xFBB10101u);
    FakeMesh mesh;
    mesh.Add(a, 3);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.vtxCount == 3 && h.matCount == 1);
    CHECK(WorldExtractLastSkips().blended == 0);
}

// Phase 1H: the monastery's stained-glass windows (zCMaterial +0x78 = 1, "ignore the sun") are drawn with the constant
// light C8C8C8 at any hour; alpha 0 tells g2render to use the colour as it is, and the learner must not take
// such a vertex for a sample of the day/night table.
static void test_sunless_material_keeps_constant_light() {
    FakeMat wall("WALL", 1, 0), glass("WINDOW", 1, 0);
    FakePolyWorld::put<uint32_t>(glass.m, 0x78, 1);
    FakePolyWorld::put<uint32_t>(wall.m, 0x78, 0xCDCDCDFEu);   // the game sets bit 0 only (zCMaterial::InitValues): the rest is what was in memory
    FakeMesh mesh;
    float x = 0;   // find a quad offset whose first corner is one the learner keeps
    for (;; x += 100) { const float p[3] = {x, 0, 0}; if (LightKeepsPosition(p)) break; }
    mesh.Add(wall, 3, 1e6f); mesh.Add(glass, 3, x);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    const WorldVertex* v = (const WorldVertex*)(blob.data() + h.vtxOffset);
    int sunless = 0, lit = 0;
    for (uint32_t i = 0; i < h.vtxCount; ++i) { sunless += v[i].color == 0x00C8C8C8u; lit += (v[i].color >> 24) == 255; }
    CHECK(sunless == 3 && lit == 3);
    struct { float p[3]; uint32_t dif; } s = {{x, 0, 0}, 0xFFC8C8C8u};
    CHECK(LightSampleStream((const uint8_t*)&s, sizeof(s), 1, 12, false) == 0);
}

static FakeMat& WaterMat(FakeMat& m) { FakePolyWorld::put<uint32_t>(m.m, 0x40, 5); FakePolyWorld::put<float>(m.m, 0x84, 30.0f); return m; }
static const WaterBody* Bodies(const std::vector<uint8_t>& b, const WorldHeader& h) { return (const WaterBody*)(b.data() + h.waterBodyOffset); }

static void test_only_water_materials_extracted() {
    FakeMat a("A", 1, 0), water("NW_WATER", 2, 0), glass("GLASS", 2, 0);
    WaterMat(water);
    FakeMesh mesh;
    mesh.Add(a, 3); mesh.Add(water, 4); mesh.Add(glass, 4);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.vtxCount == 3 && h.matCount == 1);                    // the world itself is unchanged
    CHECK(h.waterBodyCount == 1 && h.waterVtxCount == 4 && h.waterIdxCount == 6);
    {
        FakePolyWorld::put<uint32_t>(water.m, 0x7C, 2);
        std::vector<uint8_t> waves(1 << 16);
        WorldHeader wh = {};
        CHECK(WorldExtract(mesh.Tree(), waves.data(), waves.size(), &wh) && Bodies(waves, wh)[0].waveAmp == 30.0f);
    }
    const WaterBody& b = Bodies(blob, h)[0];
    CHECK(b.texId == (uint32_t)(uintptr_t)water.tex && b.firstIndex == 0 && b.indexCount == 6);
    CHECK(b.level == 0 && b.waveAmp == 0 && b.kind == WATER_POND);   // 1 m across: a pond, and it has no wave mode
    const WaterVertex* wv = (const WaterVertex*)(blob.data() + h.waterVtxOffset);
    const uint32_t* wi = (const uint32_t*)(blob.data() + h.waterIdxOffset);
    for (int i = 0; i < 6; ++i) CHECK(wi[i] < 4);
    CHECK(wv[2].pos[0] == 100 && wv[2].pos[2] == 100);
}

static void test_waterfalls_are_water_too() {   // user 2026-12-28; by texture: their materials are of no water group
    FakeMat rock("NW_ROCK", 1, 0), solid("OWODWFALL_WATERFALL_01", 1, 0), sheet("OWODWFALL_A0", 2, 0), foam("HIT", 2, 0), moss("NW_MISC_WATERFALL_MOSS_01", 1, 0), glass("GLASS", 2, 0);
    solid.TexName("OWODWFALL_A0.TGA"); sheet.TexName("OWODWFALL_A0.TGA"); foam.TexName("OWODWFALL_HITSURFACE_A0.TGA"); moss.TexName("NW_MISC_WATERFALL_MOSS_01.TGA");
    FakeMesh mesh;
    mesh.Add(rock, 3); mesh.Add(solid, 4); mesh.Add(sheet, 4, 1000); mesh.Add(foam, 4, 2000); mesh.Add(moss, 3, 3000); mesh.Add(glass, 4, 4000);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.matCount == 3 && h.vtxCount == 10);                   // the solid sheet stays for the original water's sake, marked
    const WorldMaterial* m = (const WorldMaterial*)(blob.data() + h.matOffset);
    uint32_t marked = 0;
    for (uint32_t i = 0; i < h.matCount; ++i) if (m[i].fall) { ++marked; CHECK(m[i].texId == (uint32_t)(uintptr_t)solid.tex); }
    CHECK(marked == 1 && h.waterBodyCount == 3);
    int falls = 0, splashes = 0;
    for (uint32_t i = 0; i < h.waterBodyCount; ++i) { falls += Bodies(blob, h)[i].kind == WATER_FALL; splashes += Bodies(blob, h)[i].kind == WATER_SPLASH; }
    CHECK(falls == 2 && splashes == 1);
}
static void test_water_surface_known_once_published() {
    FakeMat rock("A", 1, 0), water("NW_WATER", 2, 0);
    WaterMat(water);
    int waterPixels = 0, rockPixels = 0;
    FakePolyWorld::put<void*>((uint8_t*)water.tex, 0xD4, &waterPixels);
    FakePolyWorld::put<void*>((uint8_t*)rock.tex, 0xD4, &rockPixels);
    // the sea's texture is animated: frames linked at +0x58, back to the first
    FakeMat frame1("", 2, 0), frame2("", 2, 0);   // only the first frame is marked as animated
    int pixels1 = 0, pixels2 = 0;
    FakePolyWorld::put<void*>((uint8_t*)frame1.tex, 0xD4, &pixels1);
    FakePolyWorld::put<void*>((uint8_t*)frame2.tex, 0xD4, &pixels2);
    FakeMesh mesh;
    FakeMat fall("OWODWFALL_A0", 2, 0);
    int fallPixels = 0;
    fall.TexName("OWODWFALL_A0.TGA");
    FakePolyWorld::put<void*>((uint8_t*)fall.tex, 0xD4, &fallPixels);
    mesh.Add(rock, 3); mesh.Add(water, 4); mesh.Add(fall, 4, 5000);
    std::vector<uint8_t> blob(1 << 16);
    ControlBlock c = {};
    WorldForget();
    CHECK(!WorldIsWaterSurface(&waterPixels));
    CHECK(WorldPublish(mesh.Tree(), blob.data(), blob.size(), &c, 1));
    CHECK(WorldIsWaterSurface(&waterPixels) && !WorldIsWaterSurface(&rockPixels) && !WorldIsWaterSurface(nullptr));
    CHECK(!WorldIsWaterSurface(&waterPixels, true) && WorldIsWaterSurface(&fallPixels, true) && WorldIsWaterSurface(&fallPixels));
    CHECK(!WorldIsWaterSurface(&pixels1));   // the frames are linked when the texture is loaded, often after the level
    FakePolyWorld::put<uint32_t>((uint8_t*)water.tex, 0x88, 2);
    FakePolyWorld::put<void*>((uint8_t*)water.tex, 0x58, frame1.tex);
    FakePolyWorld::put<void*>((uint8_t*)frame1.tex, 0x58, frame2.tex);
    FakePolyWorld::put<void*>((uint8_t*)frame2.tex, 0x58, water.tex);
    CHECK(WorldIsWaterSurface(&pixels1) && WorldIsWaterSurface(&pixels2));
    WorldForget();
    CHECK(!WorldIsWaterSurface(&waterPixels));
}
static void test_water_bodies_split_by_connectivity() {
    FakeMat water("NW_WATER", 2, 0);
    WaterMat(water);
    FakeMesh mesh;
    mesh.Add(water, 4); mesh.Add(water, 4, 100); mesh.Add(water, 4, 5000);   // two touching quads, one far away
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.waterBodyCount == 2);
    if (h.waterBodyCount == 2) {
        const WaterBody* b = Bodies(blob, h);
        CHECK(b[0].indexCount + b[1].indexCount == 18);
        CHECK((b[0].indexCount == 12) != (b[1].indexCount == 12));
        CHECK(b[0].firstIndex + b[0].indexCount <= h.waterIdxCount && b[1].firstIndex + b[1].indexCount <= h.waterIdxCount);
    }
}

static void test_water_region_tied_to_world_seq() {
    FakeMat a("A", 1, 0), water("NW_WATER", 2, 0);
    WaterMat(water);
    FakeMesh mesh;
    mesh.Add(a, 4); mesh.Add(water, 4);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h = {};
    CHECK(WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    // the water lives inside the world blob, after the world's arrays, under the same header and worldSeq
    CHECK(h.waterVtxOffset >= h.groupOffset && h.waterIdxOffset > h.waterVtxOffset && h.waterBodyOffset > h.waterIdxOffset);
    CHECK(!memcmp(blob.data(), &h, sizeof(h)) && h.worldSeq != 0);
}

static void test_blob_too_small_fails_cleanly() {
    FakeMat a("A", 1, 0);
    FakeMesh mesh;
    for (int i = 0; i < 50; ++i) mesh.Add(a, 4);
    std::vector<uint8_t> blob(1024, 0xAB);
    WorldHeader h = {};
    h.worldSeq = 77;
    CHECK(!WorldExtract(mesh.Tree(), blob.data(), blob.size(), &h));
    CHECK(h.worldSeq == 77 && h.vtxCount == 0);
    CHECK(blob[0] == 0xAB && blob[1023] == 0xAB);
    CHECK(ReadFileStr(std::wstring(ModuleDir()) + L"gothic_d3d12.log").find("world: blob too small") != std::string::npos);
}

static void test_world_change_replaces_blob() {
    FakeMat a("A", 1, 0);
    FakeMesh w1, w2;
    w1.Add(a, 4);
    w2.Add(a, 3); w2.Add(a, 3);
    std::vector<uint8_t> blob(1 << 16);
    WorldHeader h1 = {}, h2 = {};
    CHECK(WorldExtract(w1.Tree(), blob.data(), blob.size(), &h1));
    CHECK(WorldExtract(w2.Tree(), blob.data(), blob.size(), &h2));
    CHECK(h2.worldSeq == h1.worldSeq + 1);
    CHECK(h2.vtxCount == 6 && h2.idxCount == 6);
    CHECK(((const WorldHeader*)blob.data())->worldSeq == h2.worldSeq);
}

// Final review: a level whose extraction fails must not leave the previous level's world published (g2render
// would composite it under the new level's camera); the published tree is the only one that composites.
static void test_failed_extraction_unpublishes_previous_world() {
    FakeMat a("A", 1, 0);
    FakeMesh w1, w2;
    w1.Add(a, 4);
    w2.Add(a, 3); w2.Add(a, 3);
    std::vector<uint8_t> blob(1 << 16);
    ControlBlock c = {};
    CHECK(WorldPublish(w1.Tree(), blob.data(), blob.size(), &c, 1));
    CHECK(c.worldSeq != 0);
    CHECK(WorldPublish(w1.Tree(), blob.data(), blob.size(), &c, 1));          // same tree: still the world
    CHECK(!WorldPublish(w2.Tree(), blob.data(), 64, &c, 1));                   // new level does not fit
    CHECK(c.worldSeq == 0);                                                    // the old one is withdrawn
    CHECK(!WorldPublish(w2.Tree(), blob.data(), blob.size(), &c, 1));          // not retried every frame
    CHECK(c.worldSeq == 0);
    CHECK(!WorldPublish(w1.Tree(), blob.data(), blob.size(), &c, 100));        // below minPolys: not the world
}

// A new g2render: the level goes out again under a new number, from what already lies in the region.
static void test_level_is_sent_again_without_reading_it() {
    FakeMat a("A", 1, 0);
    FakeMesh w1, w2;
    w1.Add(a, 4);
    w2.Add(a, 3); w2.Add(a, 3);
    std::vector<uint8_t> blob(1 << 16);
    ControlBlock c = {};
    WorldForget();
    CHECK(WorldPublish(w1.Tree(), blob.data(), blob.size(), &c, 1));
    const uint32_t first = c.worldSeq;
    const size_t tracked = TextureFeedTrackedCount();
    CHECK(first != 0 && tracked > 0);
    WorldHeader h;
    memcpy(&h, blob.data(), sizeof(h));
    blob[(size_t)h.vtxOffset] ^= 0x55;                                                 // a mark that reading the level would wipe out
    const uint8_t mark = blob[(size_t)h.vtxOffset];
    WorldSendAgain(&c);
    CHECK(c.worldSeq == 0 && TextureFeedTrackedCount() == 0);
    CHECK(WorldPublish(w1.Tree(), blob.data(), blob.size(), &c, 1));
    CHECK(c.worldSeq > first && ((WorldHeader*)blob.data())->worldSeq == c.worldSeq);
    CHECK(TextureFeedTrackedCount() == tracked && MeshFeedWorldSeq() == c.worldSeq);
    CHECK(blob[(size_t)h.vtxOffset] == mark);
    const uint32_t second = c.worldSeq;
    CHECK(WorldPublish(w1.Tree(), blob.data(), blob.size(), &c, 1) && c.worldSeq == second);   // once
    WorldSendAgain(&c);
    CHECK(WorldPublish(w2.Tree(), blob.data(), blob.size(), &c, 1) && c.worldSeq > second);    // meanwhile another level: read
    CHECK(((WorldHeader*)blob.data())->vtxCount == 6);
    WorldForget();
}

// Review 1E: textures of the level left behind must not be asked for again, even when the new level is not published.
static void test_failed_extraction_forgets_old_textures() {
    FakeMat a("A", 1, 0);
    FakeMesh w1, w2;
    w1.Add(a, 4);
    w2.Add(a, 3); w2.Add(a, 3);
    std::vector<uint8_t> blob(1 << 16);
    ControlBlock c = {};
    WorldForget();
    CHECK(WorldPublish(w1.Tree(), blob.data(), blob.size(), &c, 1));
    CHECK(TextureFeedTrackedCount() == 1);
    CHECK(!WorldPublish(w2.Tree(), blob.data(), 64, &c, 1));
    CHECK(TextureFeedTrackedCount() == 0);
    WorldForget();
}

static void test_water_textures_tracked_at_publish() {
    FakeMat a("A", 1, 0), water("NW_WATER", 2, 0);
    WaterMat(water);
    FakeMesh w;
    w.Add(a, 4); w.Add(water, 4);
    std::vector<uint8_t> blob(1 << 16);
    ControlBlock c = {};
    WorldForget();
    CHECK(WorldPublish(w.Tree(), blob.data(), blob.size(), &c, 1));
    CHECK(TextureFeedTrackedCount() == 2);   // the world's texture and the water's
    WorldForget();
}

struct FakeSurf { uint32_t px[4]; };
static bool FakeReader(void* s, TexRecord* r, std::vector<uint8_t>* bytes) {
    auto f = (FakeSurf*)s;
    r->w = 2; r->h = 2; r->levels = 1; r->fmt = G2TEX_BGRA8;
    bytes->assign((const uint8_t*)f->px, (const uint8_t*)f->px + sizeof(f->px));
    return true;
}
static std::vector<std::pair<TexRecord, std::vector<uint8_t>>> ReadRing(uint8_t* region) {
    std::vector<std::pair<TexRecord, std::vector<uint8_t>>> out;
    auto hd = (TexRingHeader*)region;
    uint8_t* data = region + sizeof(TexRingHeader);
    while (hd->readPos < hd->writePos) {
        uint64_t off = hd->readPos % hd->cap;
        if (hd->cap - off < sizeof(TexRecord)) { hd->readPos += hd->cap - off; continue; }
        TexRecord r;
        memcpy(&r, data + off, sizeof(r));
        if (r.id == 0) { hd->readPos += hd->cap - off; continue; }   // skip to the ring start
        out.push_back({r, std::vector<uint8_t>(data + off + sizeof(r), data + off + sizeof(r) + r.bytes)});
        hd->readPos += G2TexRecordSize(r.bytes);
    }
    return out;
}

static void test_texture_refill_resends() {
    alignas(4) uint8_t tex[0x100] = {};
    FakeSurf s = {{1, 2, 3, 4}};
    FakePolyWorld::put<void*>(tex, 0xD4, &s);
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    TextureFeedReset();
    TextureFeedSetReader(&FakeReader);
    TextureFeedTrack((uintptr_t)tex);
    TextureFeedDirty(&s);
    TextureFeedFlushTo(region.data());
    s.px[0] = 9;
    TextureFeedDirty(&s);
    TextureFeedFlushTo(region.data());
    TextureFeedFlushTo(region.data());   // nothing dirty: no record
    auto recs = ReadRing(region.data());
    CHECK(recs.size() == 2);
    if (recs.size() == 2) {
        CHECK(recs[0].first.id == (uint32_t)(uintptr_t)tex && recs[1].first.id == recs[0].first.id);
        CHECK(recs[0].second.size() == 16 && recs[0].second[0] == 1);
        CHECK(recs[1].second.size() == 16 && recs[1].second[0] == 9);
        CHECK(recs[1].first.w == 2 && recs[1].first.fmt == G2TEX_BGRA8);
    }
}

// Session 1C-4: the game's texture cache rewrites textures with the same pixels as it cycles them; every rewrite
// (an unlock) resent 256 KB, ~500 per 600 frames, and g2render fell behind for good. Identical pixels are not resent.
static void test_texture_unlock_same_pixels_not_resent() {
    alignas(4) uint8_t tex[0x100] = {};
    FakeSurf s = {{1, 2, 3, 4}};
    FakePolyWorld::put<void*>(tex, 0xD4, &s);
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    TextureFeedReset();
    TextureFeedSetReader(&FakeReader);
    TextureFeedTrack((uintptr_t)tex);
    TextureFeedFlushTo(region.data());
    CHECK(ReadRing(region.data()).size() == 1);
    TextureFeedDirty(&s);                 // rewritten with the same pixels
    TextureFeedFlushTo(region.data());
    CHECK(ReadRing(region.data()).size() == 0);
    s.px[3] = 7;                          // a real change still goes
    TextureFeedDirty(&s);
    TextureFeedFlushTo(region.data());
    CHECK(ReadRing(region.data()).size() == 1);
}

// Phase 4A review: in Vanilla g2render gets no frames and empties no ring
static void test_vanilla_sends_no_textures_and_forgets_no_change() {
    alignas(4) uint8_t tex[0x100] = {}, bare[0x100] = {};
    FakeSurf s = {{1, 2, 3, 4}};
    FakePolyWorld::put<void*>(tex, 0xD4, &s);
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    TextureFeedReset();
    TextureFeedSetReader(&FakeReader);
    static int s_loads;
    s_loads = 0;
    TextureFeedSetLoader([](uintptr_t) { ++s_loads; });
    TextureFeedTrack((uintptr_t)tex);
    TextureFeedTrack((uintptr_t)bare);
    TextureFeedFlushTo(region.data());
    CHECK(ReadRing(region.data()).size() == 1);
    WorldFrameSetVanilla(true);
    s.px[0] = 9;
    TextureFeedDirty(&s);
    for (int i = 0; i < 200; ++i) { TextureFeedFlushTo(region.data()); TextureFeedLoadWanted(); }
    CHECK(ReadRing(region.data()).empty() && s_loads == 0);
    WorldFrameSetVanilla(false);
    TextureFeedFlushTo(region.data());
    CHECK(ReadRing(region.data()).size() == 1);           // the change made meanwhile
    TextureFeedSetLoader(nullptr);
    TextureFeedReset();
}
static void test_texture_ring_full_defers() {
    alignas(4) uint8_t tex[0x100] = {};
    FakeSurf s = {{5, 6, 7, 8}};
    FakePolyWorld::put<void*>(tex, 0xD4, &s);
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 160);   // room for one 112-byte record
    G2TexRingInit(region.data(), region.size());
    TextureFeedReset();
    TextureFeedSetReader(&FakeReader);
    TextureFeedTrack((uintptr_t)tex);
    TextureFeedFlushTo(region.data());
    s.px[0] = 50;
    TextureFeedDirty(&s);
    TextureFeedFlushTo(region.data());   // ring full: stays pending
    CHECK(ReadRing(region.data()).size() == 1);
    TextureFeedFlushTo(region.data());   // consumer caught up: the pending record goes now
    CHECK(ReadRing(region.data()).size() == 1);
}

// Session DM-3: g2render drew some textured world polygons white (blue at night); the log names textures that
// were tracked but never sent, and why.
static bool FailReader(void*, TexRecord*, std::vector<uint8_t>*) { TextureFeedNoteReadFailure("level 1 has no pixels"); return false; }
static void test_texture_feed_reports_unsent() {
    alignas(4) uint8_t noSurf[0x100] = {}, bad[0x100] = {};
    FakeSurf s = {{1, 2, 3, 4}};
    FakePolyWorld::put<void*>(bad, 0xD4, &s);
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    TextureFeedReset();
    TextureFeedSetReader(&FailReader);
    TextureFeedTrack((uintptr_t)noSurf);
    TextureFeedTrack((uintptr_t)bad);
    for (int i = 0; i < 5; ++i) TextureFeedFlushTo(region.data());
    TexFeedUnsent u = TextureFeedUnsent(5);
    CHECK(u.noSurface == 1 && u.unreadable == 1);
    CHECK(u.n == 2);
    bool sawBad = false;
    for (int i = 0; i < u.n; ++i)
        if (u.id[i] == (uint32_t)(uintptr_t)bad) sawBad = u.why[i] && strcmp(u.why[i], "level 1 has no pixels") == 0;
    CHECK(sawBad);
    CHECK(TextureFeedUnsent(6).n == 0);   // not waiting that long yet
    TextureFeedSetReader(&FakeReader);
    TextureFeedFlushTo(region.data());
    u = TextureFeedUnsent(1);
    CHECK(u.unreadable == 0 && u.noSurface == 1);   // sent now
}
static std::vector<uintptr_t> g_loadAsked;
static void test_texture_feed_asks_for_unloaded_textures() {   // rooms seen through a far doorway were white
    TextureFeedReset();
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    TextureFeedSetReader(&FakeReader);
    g_loadAsked.clear();
    TextureFeedSetLoader([](uintptr_t id) { g_loadAsked.push_back(id); });
    alignas(4) static uint8_t t[3][0x100];
    memset(t, 0, sizeof(t));
    for (auto& x : t) TextureFeedTrack((uintptr_t)x);
    for (int i = 0; i < 60; ++i) TextureFeedFlushTo(region.data());
    CHECK(g_loadAsked.empty());                       // the game gets a second to load them by itself
    TextureFeedFlushTo(region.data());
    CHECK(g_loadAsked.empty());                       // never while flushing (inside Flip): the engine would hang
    TextureFeedLoadWanted();
    TextureFeedLoadWanted();
    CHECK(g_loadAsked.size() == 1);                   // one a frame
    auto frames = [&](int n) { for (int i = 0; i < n; ++i) { TextureFeedFlushTo(region.data()); TextureFeedLoadWanted(); } };
    frames(2);
    CHECK(g_loadAsked.size() == 3);                   // each once
    frames(300);
    CHECK(g_loadAsked.size() == 3);
    frames(400);
    CHECK(g_loadAsked.size() == 6);                   // still not there: asked again later
    TextureFeedSetLoader(nullptr);
    TextureFeedReset();
}
static void test_texture_request_kept_until_loaded() {   // menus flush without ever rendering a level
    TextureFeedReset();
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    TextureFeedSetReader(&FakeReader);
    g_loadAsked.clear();
    TextureFeedSetLoader([](uintptr_t id) { g_loadAsked.push_back(id); });
    alignas(4) static uint8_t t[2][0x100];
    memset(t, 0, sizeof(t));
    for (auto& x : t) TextureFeedTrack((uintptr_t)x);
    for (int i = 0; i < 70; ++i) TextureFeedFlushTo(region.data());   // nothing takes the request
    TextureFeedLoadWanted();
    TextureFeedFlushTo(region.data());
    TextureFeedLoadWanted();
    CHECK(g_loadAsked.size() == 2);
    CHECK(g_loadAsked.size() == 2 && g_loadAsked[0] == (uintptr_t)t[0] && g_loadAsked[1] == (uintptr_t)t[1]);
    TextureFeedSetLoader(nullptr);
    TextureFeedReset();
}
static void test_view_from_camera_vob() {
    alignas(4) uint8_t vob[0x120] = {};
    alignas(4) uint8_t cam[0x930] = {};
    float trafo[16] = {1, 0, 0, 1,
                       0, 1, 0, 2,
                       0, 0, 1, 3,
                       0, 0, 0, 1};   // zMAT4: row-major, position in column 3
    memcpy(vob + 0x3C, trafo, sizeof(trafo));
    FakePolyWorld::put<void*>(cam, 0x920, vob);
    float view[16];
    CHECK(WorldViewFromCamera(cam, view));
    CHECK(view[12] == -1.0f && view[13] == -2.0f && view[14] == -3.0f && view[15] == 1.0f);   // D3D: translation in row 3
    CHECK(view[0] == 1.0f && view[5] == 1.0f && view[10] == 1.0f && view[3] == 0.0f);
    // rotated 90 degrees about y (right = -z, at = +x): a point straight ahead maps to view z > 0
    float rot[16] = {0, 0, 1, 0,
                     0, 1, 0, 0,
                     -1, 0, 0, 0,
                     0, 0, 0, 1};
    memcpy(vob + 0x3C, rot, sizeof(rot));
    CHECK(WorldViewFromCamera(cam, view));
    const float ahead[4] = {5, 0, 0, 1};   // world +x = the camera's at
    float vz = 0;
    for (int k = 0; k < 4; ++k) vz += ahead[k] * view[k * 4 + 2];
    CHECK(vz == 5.0f);
    FakePolyWorld::put<void*>(cam, 0x920, nullptr);
    CHECK(!WorldViewFromCamera(cam, view));
}

static int Chan(uint32_t c, int sh) { return (c >> sh) & 255; }

static void test_light_learner_tracks_min_and_rises_slowly() {
    LightReset();
    CHECK(LightLut(0)[0x40] == 0);                         // nothing learned: passthrough (alpha 0)
    LightLearn(0, 0x40, 0xFF806040);
    LightFrameEnd();
    CHECK(LightLut(0)[0x40] == 0xFF806040);
    LightLearn(0, 0x40, 0xFF403020);                       // darker (night falls): follows at once
    LightFrameEnd();
    CHECK(LightLut(0)[0x40] == 0xFF403020);
    LightLearn(0, 0x40, 0xFFFFFFFF);                       // a torch-lit sample: rises only a little
    LightFrameEnd();
    CHECK(Chan(LightLut(0)[0x40], 16) < 0x50);
    CHECK(LightLut(1)[0x40] == 0);                         // the lightmapped table is separate
}

// Session 1C-2 (dusk): the engine draws vertex-lit world colour = lightStat x the sky's light colour. Levels not seen
// since daytime kept their day colour (64 -> 403F3B next to 128 -> 141E64), so patches of ground stayed lit at night.
// Levels must follow the sky together.
static void test_light_unseen_levels_follow_the_sky() {
    LightReset();
    LightLearn(0, 0x40, 0xFF403F3B);                       // day
    LightLearn(0, 0x80, 0xFF807D75);
    LightFrameEnd();
    for (int f = 0; f < 4; ++f) {                          // night: only level 0x80 is on screen
        LightLearn(0, 0x80, 0xFF141E64);
        LightFrameEnd();
    }
    const uint32_t c = LightLut(0)[0x40];
    printf("  lut[0x40] %08X\n", c);
    CHECK(Chan(c, 16) <= 0x0B && Chan(c, 8) <= 0x10 && Chan(c, 0) >= 0x30 && Chan(c, 0) <= 0x33);
}

// Session 1C-3: a few vertices draw far below the sky colour (pure black, or stale per-frame light: 2C drawn as 08).
// The darkest estimate made those the sky - the whole world went black or dark. The scale must ignore them.
static void test_light_scale_ignores_outlier_samples() {
    LightReset();
    LightLearn(0, 0x40, 0xFF403F3B);
    LightLearn(0, 0x60, 0xFF605E58);
    LightLearn(0, 0x80, 0xFF807D75);
    LightLearn(0, 0x50, 0xFF000000);                       // black
    LightLearn(0, 0x2C, 0xFF080808);                       // stale
    LightFrameEnd();
    const uint32_t c = LightLut(0)[0x80];
    printf("  lut[0x80] %08X\n", c);
    CHECK(Chan(c, 16) >= 0x7E && Chan(c, 8) >= 0x7B && Chan(c, 0) >= 0x73);
}

// Session 1C-3 (interior): lightmapped surfaces draw their static light unless a torch is near; torch-lit samples
// (22 drawn as 703E22) taught the table orange. The lightmapped set uses the vertex's own light (passthrough).
static void test_lightmapped_uses_static_light() {
    LightReset();
    LightLearn(1, 0x22, 0xFF703E22);
    LightFrameEnd();
    CHECK(LightLut(1)[0x22] == 0);
    CHECK(LightLut(1)[0x80] == 0);
}

static void test_light_learner_fills_gaps() {
    LightReset();
    LightLearn(0, 0x20, 0xFF200000);
    LightLearn(0, 0x60, 0xFF600000);
    LightFrameEnd();
    const uint32_t* lut = LightLut(0);
    CHECK(Chan(lut[0x40], 16) >= 0x3F && Chan(lut[0x40], 16) <= 0x41);   // between two learned entries: linear
    CHECK(lut[0x40] >> 24 == 0xFF);
    CHECK(Chan(lut[0x10], 16) >= 0x0F && Chan(lut[0x10], 16) <= 0x11);  // below the lowest: proportional
    CHECK(Chan(lut[0xC0], 16) == 0xC0 || Chan(lut[0xC0], 16) == 0xBF);   // above the highest: proportional
}

static void test_light_samples_match_world_positions() {
    LightReset();
    // pick positions the sampler keeps (it keeps a fixed 1/64 of all positions)
    std::vector<std::array<float, 3>> kept;
    for (int i = 0; kept.size() < 3 && i < 100000; ++i) {
        float p[3] = {(float)i, 7.0f, -3.5f};
        if (LightKeepsPosition(p)) kept.push_back({p[0], p[1], p[2]});
    }
    CHECK(kept.size() == 3);
    for (auto& k : kept) LightAddWorldVertex(k.data(), 0xFF303030, false);
    struct V { float p[3]; uint32_t dif; } vb[4] = {
        {{kept[0][0], kept[0][1], kept[0][2]}, 0xFF102030},
        {{12345.5f, 1, 1}, 0xFFFFFFFF},                     // not a world vertex (clipped / unknown): ignored
        {{kept[1][0], kept[1][1], kept[1][2]}, 0xFF102030},
        {{kept[2][0], kept[2][1], kept[2][2]}, 0xFF102030},
    };
    CHECK(LightSampleStream((const uint8_t*)vb, sizeof(V), 4, 12, false) == 3);
    LightFrameEnd();
    CHECK(LightLut(0)[0x30] == 0xFF102030);
}

// Two polygons sharing a corner position with different lightStat (a crease): a stream sample at that position cannot
// say whose level it belongs to, so it must teach nothing. Session 5 (cave wall): such samples pulled the lightmapped
// table to ~0.55x while every unambiguous sample showed stream diffuse == lightStat.
static void test_light_ignores_positions_shared_by_different_levels() {
    LightReset();
    std::vector<std::array<float, 3>> kept;
    for (int i = 0; kept.size() < 2 && i < 100000; ++i) {
        float p[3] = {(float)i, 9.0f, 2.5f};
        if (LightKeepsPosition(p)) kept.push_back({p[0], p[1], p[2]});
    }
    CHECK(kept.size() == 2);
    LightAddWorldVertex(kept[0].data(), 0xFF202020, true);   // crease: two polygons, levels 0x20 and 0x80
    LightAddWorldVertex(kept[0].data(), 0xFF808080, true);
    LightAddWorldVertex(kept[1].data(), 0xFF808080, true);   // a clean position at level 0x80
    struct V { float p[3]; uint32_t dif; } vb[3] = {
        {{kept[0][0], kept[0][1], kept[0][2]}, 0xFF202020},   // the 0x20 polygon's corner
        {{kept[0][0], kept[0][1], kept[0][2]}, 0xFF808080},   // the 0x80 polygon's corner
        {{kept[1][0], kept[1][1], kept[1][2]}, 0xFF808080},
    };
    CHECK(LightSampleStream((const uint8_t*)vb, sizeof(V), 3, 12, true) == 1);
    LightFrameEnd();
    CHECK(LightLut(1)[0x80] == 0);   // lightmapped: passthrough (session 1C-3)
}

// Snapshot diagnostics: the frame after LightDumpNextFrame writes one CSV row per matched stream vertex with the
// stream's diffuse, the lightStat read at extraction, and the feature's lightStat / lightDyn as they are now.
static void test_light_dump_writes_stream_and_feature_values() {
    LightReset();
    float p[3] = {0, 11.0f, -4.0f};
    for (int i = 0; i < 100000 && !LightKeepsPosition(p); ++i) p[0] = (float)i;
    CHECK(LightKeepsPosition(p));
    uint8_t feat[0x1C] = {};   // zCVertFeature: lightStat at 0x0C, lightDyn at 0x10
    const uint32_t statNow = 0xFF101010, dyn = 0xFF0C0B0A;
    LightAddWorldVertex(p, 0xFF606060, false, nullptr, nullptr, feat);
    memcpy(feat + 0x0C, &statNow, 4);   // the engine changed it after extraction
    memcpy(feat + 0x10, &dyn, 4);
    char path[MAX_PATH];
    GetTempPathA(MAX_PATH, path);
    strcat_s(path, "g2hook_light_dump.csv");
    DeleteFileA(path);
    wchar_t wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    LightDumpNextFrame(wpath);
    struct V { float p[3]; uint32_t dif; } vb[1] = {{{p[0], p[1], p[2]}, 0xFF0C0B0A}};
    CHECK(LightSampleStream((const uint8_t*)vb, sizeof(V), 1, 12, false) == 1);
    LightFrameEnd();
    FILE* f = nullptr;
    fopen_s(&f, path, "r");
    CHECK(f != nullptr);
    char text[1024] = {};
    if (f) { fread(text, 1, sizeof(text) - 1, f); fclose(f); }
    CHECK(strstr(text, "FF0C0B0A,FF606060,FF101010,FF0C0B0A") != nullptr);
    printf("  %s", text);
    // the dump covers one frame only
    CHECK(LightSampleStream((const uint8_t*)vb, sizeof(V), 1, 12, false) == 1);
    LightFrameEnd();
    fopen_s(&f, path, "r");
    char again[1024] = {};
    if (f) { fread(again, 1, sizeof(again) - 1, f); fclose(f); }
    CHECK(strcmp(text, again) == 0);
}

// The dump frame also notes each world-format draw's state and how many of its vertices are world positions, so a
// blended stream draw of polygons g2render already drew shows up.
static void test_light_dump_notes_draws_with_world_vertex_count() {
    LightReset();
    float p[3] = {0, 13.0f, -6.0f};
    for (int i = 0; i < 100000 && !LightKeepsPosition(p); ++i) p[0] = (float)i;
    LightAddWorldVertex(p, 0xFF404040, false);
    char path[MAX_PATH];
    GetTempPathA(MAX_PATH, path);
    strcat_s(path, "g2hook_light_dump2.csv");
    DeleteFileA(path);
    wchar_t wpath[MAX_PATH];
    MultiByteToWideChar(CP_ACP, 0, path, -1, wpath, MAX_PATH);
    CHECK(!LightDumpActive());
    LightDumpNextFrame(wpath);
    CHECK(LightDumpActive());
    struct V { float p[3]; uint32_t dif; } vb[2] = {{{p[0], p[1], p[2]}, 0xFF404040}, {{12345.5f, 1, 1}, 0xFF404040}};
    LightDumpDraw((const uint8_t*)vb, sizeof(V), 2, "blend 1 5 6");
    LightFrameEnd();
    CHECK(!LightDumpActive());
    FILE* f = nullptr;
    fopen_s(&f, path, "r");
    char text[1024] = {};
    if (f) { fread(text, 1, sizeof(text) - 1, f); fclose(f); }
    CHECK(strstr(text, "#draw,2,1,blend 1 5 6") != nullptr);
    printf("  %s", text);
}

// ---- Phase 1C Task 1
static void test_visual_marker_nests() {
    VisualMarkerReset();
    int vobA, visA, vobB, visB;
    CHECK(CurrentStaticVisual() == nullptr);
    VisualMarkerPush(&vobA, &visA);
    VisualMarkerPush(&vobB, &visB);
    CHECK(CurrentStaticVisual() == &visB && CurrentStaticVob() == &vobB);
    VisualMarkerPop();
    CHECK(CurrentStaticVisual() == &visA && CurrentStaticVob() == &vobA);
    VisualMarkerPop();
    CHECK(CurrentStaticVisual() == nullptr);
    VisualMarkerPop();   // unbalanced pop: stays empty
    CHECK(CurrentStaticVisual() == nullptr);
}

struct FakeProgMesh {   // zCProgMeshProto with one submesh: a quad of 4 positions, 2 triangles, 4 wedges
    alignas(4) uint8_t proto[0x100] = {};
    alignas(4) uint8_t sub[pm::Sub_Size] = {};
    float pos[4][3] = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}};
    float nrm[4][3] = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
    uint16_t tri[6] = {0, 1, 2, 0, 2, 3};
    alignas(4) uint8_t wedge[4][pm::Wedge_Size] = {};
    FakeProgMesh() {
        auto put = [](uint8_t* b, size_t off, uint32_t v) { memcpy(b + off, &v, 4); };
        put(proto, pm::Proto_Positions, (uint32_t)(uintptr_t)pos); put(proto, pm::Proto_NumPositions, 4);
        put(proto, pm::Proto_Normals, (uint32_t)(uintptr_t)nrm); put(proto, pm::Proto_NumNormals, 4);
        put(proto, pm::Proto_Submeshes, (uint32_t)(uintptr_t)sub); put(proto, pm::Proto_NumSubmeshes, 1);
        put(sub, pm::Sub_Material, 0x5150);
        put(sub, pm::Sub_Tris, (uint32_t)(uintptr_t)tri); put(sub, pm::Sub_NumTris, 2);
        put(sub, pm::Sub_Wedges, (uint32_t)(uintptr_t)wedge); put(sub, pm::Sub_NumWedges, 4);
        for (int i = 0; i < 4; ++i) {
            const float uv[2] = {(float)(i == 1 || i == 2), (float)(i >= 2)};
            memcpy(wedge[i] + pm::Wedge_Normal, nrm[i], 12);
            memcpy(wedge[i] + pm::Wedge_Uv, uv, 8);
            const uint16_t p = (uint16_t)(3 - i);   // wedge i uses position 3-i
            memcpy(wedge[i] + pm::Wedge_Pos, &p, 2);
        }
    }
};

static void test_progmesh_reads_fake_mesh() {
    FakeProgMesh m;
    ProgMeshView v;
    CHECK(ReadProgMesh(m.proto, &v));
    CHECK(v.numPos == 4 && v.numSub == 1);
    CHECK(v.pos[3 * 2 + 0] == 100.0f && v.pos[3 * 2 + 1] == 100.0f);
    CHECK(v.sub[0].material == 0x5150 && v.sub[0].numTri == 2 && v.sub[0].numWedge == 4);
    CHECK(v.sub[0].tri[5] == 3);
    uint16_t p;
    memcpy(&p, v.sub[0].wedge + 1 * pm::Wedge_Size + pm::Wedge_Pos, 2);
    CHECK(p == 2);
    float uv[2];
    memcpy(uv, v.sub[0].wedge + 2 * pm::Wedge_Size + pm::Wedge_Uv, 8);
    CHECK(uv[0] == 1.0f && uv[1] == 1.0f);
    m.tri[4] = 9;                                   // wedge 9 of 4
    CHECK(!ReadProgMesh(m.proto, &v));
    m.tri[4] = 2;
    const uint16_t bad = 7;                         // position 7 of 4
    memcpy(m.wedge[0] + pm::Wedge_Pos, &bad, 2);
    CHECK(!ReadProgMesh(m.proto, &v));
    CHECK(!ReadProgMesh(nullptr, &v));
}

static void test_vtable_rtti_name() {
    // MSVC RTTI: vtable[-1] = complete object locator {sig 0, offset, cdOffset, type descriptor*};
    // type descriptor = {vftable*, spare, ".?AV<class>@@"}
    alignas(4) static uint8_t td[32] = {};
    memcpy(td + 8, ".?AVzCProgMeshProto@@", 22);
    alignas(4) static uint32_t col[5] = {0, 0, 0, 0, 0};
    col[3] = (uint32_t)(uintptr_t)td;
    alignas(4) static uint32_t mem[4] = {0, 0x11111111, 0x22222222, 0};
    mem[0] = (uint32_t)(uintptr_t)col;
    const void* vt = &mem[1];
    char name[64];
    CHECK(VtableRttiName(vt, name, sizeof(name)) && strcmp(name, ".?AVzCProgMeshProto@@") == 0);
    col[0] = 1;                                     // not a locator signature
    CHECK(!VtableRttiName(vt, name, sizeof(name)));
    col[0] = 0;
    CHECK(!VtableRttiName(nullptr, name, sizeof(name)));
}

// ---- Phase 1C Task 2: mesh records and the mesh ring
static void SetSubMaterial(FakeProgMesh& m, const void* mat) {
    const uint32_t p = (uint32_t)(uintptr_t)mat;
    memcpy(m.sub + pm::Sub_Material, &p, 4);
}
static std::vector<MeshRecord> RingRecords(uint8_t* region) {   // every record between readPos and writePos
    std::vector<MeshRecord> out;
    const TexRingHeader* h = (const TexRingHeader*)region;
    const uint8_t* data = region + sizeof(TexRingHeader);
    for (uint64_t pos = h->readPos; pos < h->writePos;) {
        MeshRecord rec;
        memcpy(&rec, data + pos % h->cap, sizeof(rec));
        if (rec.meshId == 0) { pos += h->cap - pos % h->cap; continue; }
        out.push_back(rec);
        pos += G2MeshRecordSize(rec.bytes);
    }
    return out;
}

static void test_mesh_record_from_fake_progmesh() {
    FakeProgMesh m;
    FakeMat mat("ROCK", 0, 0);
    SetSubMaterial(m, mat.m);
    MeshRecord r;
    std::vector<uint8_t> pay;
    std::vector<uint32_t> tex;
    CHECK(BuildMeshRecord(m.proto, 7, &r, &pay, &tex));
    CHECK(r.meshId == (uint32_t)(uintptr_t)m.proto && r.worldSeq == 7);
    CHECK(r.vtxCount == 4 && r.idxCount == 6 && r.subCount == 1);
    CHECK(r.bytes == 4 * sizeof(MeshVertex) + 6 * 4 + sizeof(MeshSub) && pay.size() == r.bytes);
    const MeshVertex* v = (const MeshVertex*)pay.data();
    CHECK(v[1].pos[0] == 100.0f && v[1].pos[1] == 100.0f);   // wedge 1 uses position 2 (100, 100, 0)
    CHECK(v[2].uv[0] == 1.0f && v[2].uv[1] == 1.0f && v[2].nrm[2] == 1.0f);
    const uint32_t* ix = (const uint32_t*)(pay.data() + 4 * sizeof(MeshVertex));
    CHECK(ix[3] == 0 && ix[4] == 2 && ix[5] == 3);
    MeshSub sub;
    memcpy(&sub, pay.data() + 4 * sizeof(MeshVertex) + 24, sizeof(sub));
    CHECK(sub.texId == (uint32_t)(uintptr_t)mat.tex && sub.alphaMode == WORLD_OPAQUE && sub.firstIndex == 0 && sub.indexCount == 6);
    CHECK(tex.size() == 1 && tex[0] == sub.texId);
    FakeMat cut("LEAVES", 0, 1);                             // texture with alpha: alpha-tested
    SetSubMaterial(m, cut.m);
    CHECK(BuildMeshRecord(m.proto, 7, &r, &pay, &tex));
    memcpy(&sub, pay.data() + 4 * sizeof(MeshVertex) + 24, sizeof(sub));
    CHECK(sub.alphaMode == WORLD_ALPHA_TEST);
    FakeMat glass("GLASS", 2, 0);                            // blended: sent with its material's opacity
    FakePolyWorld::put<uint32_t>(glass.m, 0x38, 0x33FFFFFF);
    SetSubMaterial(m, glass.m);
    CHECK(BuildMeshRecord(m.proto, 7, &r, &pay, &tex));
    memcpy(&sub, pay.data() + 4 * sizeof(MeshVertex) + 24, sizeof(sub));
    CHECK(sub.alphaMode == WORLD_BLEND && fabsf(sub.opacity - 0.2f) < 0.001f && tex.size() == 1);
    std::vector<MeshVertex> mv; std::vector<uint32_t> mi; std::vector<MeshSub> ms;
    CHECK(!BuildMeshVerts(m.proto, &mv, &mi, &ms, &tex));    // a character's morph mesh: blended parts stay with the game
    FakeMat bottle("BOTTLE", 0, 0);                          // default function, colour not opaque: the engine blends it
    FakePolyWorld::put<uint32_t>(bottle.m, 0x38, 0x17FFFFFF);
    SetSubMaterial(m, bottle.m);
    CHECK(BuildMeshRecord(m.proto, 7, &r, &pay, &tex));
    memcpy(&sub, pay.data() + 4 * sizeof(MeshVertex) + 24, sizeof(sub));
    CHECK(sub.alphaMode == WORLD_BLEND && fabsf(sub.opacity - 23 / 255.0f) < 0.001f);
    FakeMat shiny("SHINY", 0, 0);                            // environment mapping: its strength goes along
    FakePolyWorld::put<uint32_t>(shiny.m, 0x70, 0x141);
    FakePolyWorld::put<float>(shiny.m, 0x6C, 0.3f);
    SetSubMaterial(m, shiny.m);
    CHECK(BuildMeshRecord(m.proto, 7, &r, &pay, &tex));
    memcpy(&sub, pay.data() + 4 * sizeof(MeshVertex) + 24, sizeof(sub));
    CHECK(sub.alphaMode == WORLD_OPAQUE && sub.shine == 0.3f);
    FakePolyWorld::put<uint32_t>(shiny.m, 0x70, 0x101);      // not switched on
    CHECK(BuildMeshRecord(m.proto, 7, &r, &pay, &tex));
    memcpy(&sub, pay.data() + 4 * sizeof(MeshVertex) + 24, sizeof(sub));
    CHECK(sub.shine == 0);
    FakeMat glow("GLOW", 3, 0);                              // additive: stays on the stream
    SetSubMaterial(m, glow.m);
    CHECK(!BuildMeshRecord(m.proto, 7, &r, &pay, &tex));
}


// ---- Phase 1D Task 2: skinned mesh records
struct FakeSkin : FakeProgMesh {   // the quad as a zCMeshSoftSkin: weight stream at +0xFC
    std::vector<uint8_t> ws;
    void Put(std::initializer_list<std::array<float, 5>> entries) {   // one position: {weight, x, y, z, node}
        const int32_t n = (int32_t)entries.size();
        ws.insert(ws.end(), (const uint8_t*)&n, (const uint8_t*)&n + 4);
        for (const auto& e : entries) {
            ws.insert(ws.end(), (const uint8_t*)&e[0], (const uint8_t*)&e[0] + 16);
            ws.push_back((uint8_t)e[4]);
        }
    }
    void Seal() { const uint32_t p = (uint32_t)(uintptr_t)ws.data(); memcpy(proto + 0xFC, &p, 4); }
};

static void test_skin_mesh_from_fake_softskin() {
    FakeSkin s;
    FakeMat mat("BODY", 0, 0);
    SetSubMaterial(s, mat.m);
    s.Put({{1, 1, 2, 3, 0}});                                          // position 0
    s.Put({{0.5f, 4, 5, 6, 0}, {0.5f, 7, 8, 9, 1}});                   // position 1
    s.Put({{0.2f, 10, 0, 0, 0}, {0.3f, 20, 0, 0, 1}, {0.5f, 30, 0, 0, 2}});   // position 2
    s.Put({{1, 0, 0, 0, 2}});                                          // position 3
    s.Seal();
    std::vector<SkinVertex> v;
    std::vector<uint32_t> idx;
    std::vector<MeshSub> subs;
    CHECK(BuildSkinMesh(s.proto, &v, &idx, &subs));
    CHECK(v.size() == 4 && idx.size() == 6 && subs.size() == 1);
    CHECK(subs[0].texId == (uint32_t)(uintptr_t)mat.tex && subs[0].indexCount == 6);
    // wedge i uses position 3 - i
    CHECK(v[3].weight[0] == 1.0f && v[3].node[0] == 0 && v[3].local[0][0] == 1 && v[3].local[0][2] == 3);
    CHECK(v[3].weight[1] == 0.0f);
    CHECK(v[2].weight[0] == 0.5f && v[2].weight[1] == 0.5f && v[2].local[1][0] == 7 && v[2].node[1] == 1);
    CHECK(v[1].node[0] == 2 && v[1].weight[0] == 0.5f && v[1].local[0][0] == 30);   // largest weight first
    CHECK(v[1].node[2] == 0 && fabsf(v[1].weight[2] - 0.2f) < 1e-6f);
    CHECK(v[0].node[0] == 2 && v[0].uv[0] == 0.0f);
    CHECK(idx[4] == 2 && idx[5] == 3);
    s.ws.clear();                                                      // no stream: nothing to build
    s.Seal();
    memset(s.proto + 0xFC, 0, 4);
    CHECK(!BuildSkinMesh(s.proto, &v, &idx, &subs));
}

static void test_skin_weights_over_four_renormalised() {
    FakeSkin s;
    FakeMat mat("BODY", 0, 0);
    SetSubMaterial(s, mat.m);
    for (int p = 0; p < 3; ++p) s.Put({{1, 0, 0, 0, 0}});
    s.Put({{0.05f, 0, 0, 0, 1}, {0.3f, 0, 0, 0, 2}, {0.1f, 0, 0, 0, 3}, {0.25f, 0, 0, 0, 4}, {0.2f, 0, 0, 0, 5}, {0.1f, 0, 0, 0, 6}});
    s.Seal();
    std::vector<SkinVertex> v;
    std::vector<uint32_t> idx;
    std::vector<MeshSub> subs;
    CHECK(BuildSkinMesh(s.proto, &v, &idx, &subs));
    const SkinVertex& x = v[0];                                        // wedge 0 = position 3
    CHECK(x.node[0] == 2 && x.node[1] == 4 && x.node[2] == 5);
    CHECK(x.node[3] == 3 || x.node[3] == 6);
    CHECK(fabsf(x.weight[0] + x.weight[1] + x.weight[2] + x.weight[3] - 1.0f) < 1e-5f);
    CHECK(fabsf(x.weight[0] - 0.3f / 0.85f) < 1e-5f);
}

static void test_skin_normals_follow_solved_bind() {
    // one node, bind = rotate 90 degrees about z then translate: local (x,y,z) -> bind (-y, x, z) + (5,0,0).
    // A bind normal (1,0,0) is then (0,-1,0) in node space.
    FakeSkin s;
    FakeMat mat("BODY", 0, 0);
    SetSubMaterial(s, mat.m);
    const float loc[4][3] = {{0, 0, 0}, {0, -100, 0}, {100, -100, 0}, {0, 0, 50}};
    for (int p = 0; p < 4; ++p) {
        s.pos[p][0] = -loc[p][1] + 5; s.pos[p][1] = loc[p][0]; s.pos[p][2] = loc[p][2];
        s.Put({{1, loc[p][0], loc[p][1], loc[p][2], 0}});
    }
    s.Seal();
    const float n[3] = {1, 0, 0};
    for (int w = 0; w < 4; ++w) memcpy(s.wedge[w] + pm::Wedge_Normal, n, 12);
    std::vector<SkinVertex> v;
    std::vector<uint32_t> idx;
    std::vector<MeshSub> subs;
    CHECK(BuildSkinMesh(s.proto, &v, &idx, &subs));
    CHECK(fabsf(v[0].localNrm[0][0]) < 1e-4f && fabsf(v[0].localNrm[0][1] + 1.0f) < 1e-4f && fabsf(v[0].localNrm[0][2]) < 1e-4f);
}


// ---- Phase 1D Task 3: model mesh feed
struct FakeRtti {   // a vtable whose RTTI names a class: vtable = &mem[1]
    alignas(4) uint8_t td[48] = {};
    alignas(4) uint32_t col[5] = {};
    alignas(4) uint32_t mem[4] = {};
    explicit FakeRtti(const char* name) {
        memcpy(td + 8, name, strlen(name) + 1);
        col[3] = (uint32_t)(uintptr_t)td;
        mem[0] = (uint32_t)(uintptr_t)col;
    }
    uint32_t vt() const { return (uint32_t)(uintptr_t)&mem[1]; }
};
struct FakeModel {   // zCModel with 2 nodes (node 1 holds a rigid ProgMesh) and 1 soft skin
    FakeRtti pmRtti{".?AVzCProgMeshProto@@"};
    FakeMat mat{"BODY", 0, 0};
    FakeSkin skin;
    FakeProgMesh rigid;
    alignas(4) uint8_t model[0x200] = {}, vob[0x100] = {};
    alignas(4) uint8_t node[2][0x100] = {};
    void* nodes[2] = {node[0], node[1]};
    void* skins[1] = {skin.proto};
    FakeModel() {
        SetSubMaterial(skin, mat.m);
        SetSubMaterial(rigid, mat.m);
        for (int p = 0; p < 4; ++p) skin.Put({{1, 0, 0, 0, 0}});
        skin.Seal();
        const uint32_t vt = pmRtti.vt();
        memcpy(rigid.proto, &vt, 4);
        FakePolyWorld::put<void*>(node[1], 0x08, rigid.proto);
        FakePolyWorld::put<void*>(node[1], 0x00, node[0]);
        FakePolyWorld::put<void*>(model, 0x60, vob);
        FakePolyWorld::put<void*>(model, 0x70, nodes); FakePolyWorld::put<int>(model, 0x78, 2);
        FakePolyWorld::put<void*>(model, 0x7C, skins); FakePolyWorld::put<int>(model, 0x84, 1);
        FakePolyWorld::put<float>(model, 0x12C, 1.0f);
    }
};

struct FakeHead {   // a zCMorphMesh: RTTI-named vtable, its current ProgMesh at +0x38 (findings c)
    FakeRtti rtti{".?AVzCMorphMesh@@"};
    FakeMat mat{"HEAD", 0, 0};
    FakeProgMesh mesh;
    alignas(4) uint8_t obj[0x100] = {};
    FakeHead() {
        SetSubMaterial(mesh, mat.m);
        const uint32_t vt = rtti.vt();
        memcpy(obj, &vt, 4);
        FakePolyWorld::put<void*>(obj, 0x38, mesh.proto);
    }
};

static void test_morph_base_from_fake_morph_mesh() {
    FakeHead h;
    std::vector<MeshVertex> v;
    std::vector<uint32_t> idx;
    std::vector<MeshSub> subs;
    CHECK(BuildMorphBase(h.obj, &v, &idx, &subs));
    CHECK(v.size() == 4 && idx.size() == 6 && subs.size() == 1);
    CHECK(v[1].uv[0] == 1.0f && v[1].uv[1] == 0.0f);
    CHECK(v[0].pos[0] == 0.0f && v[0].pos[1] == 100.0f);       // wedge 0 uses position 3
    for (uint32_t i = 0; i < 6; ++i) CHECK(idx[i] == h.mesh.tri[i]);
    std::vector<float> pos;
    h.mesh.pos[3][2] = 7.0f;                                     // the engine morphed position 3 this frame
    CHECK(MeshVertexPositions(h.mesh.proto, &pos));
    CHECK(pos.size() == 12 && pos[2] == 7.0f && pos[3 * 3 + 0] == 0.0f && pos[3 * 1 + 0] == 100.0f);
    uint8_t notMorph[0x40] = {};
    CHECK(!BuildMorphBase(notMorph, &v, &idx, &subs));
}

static void test_ensure_finds_the_head() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 16384);
    G2TexRingInit(region.data(), region.size());
    FakeModel m;
    FakeHead head;
    FakePolyWorld::put<void*>(m.node[0], 0x08, head.obj);
    MeshFeedReset(5);
    ModelMeshSet set;
    ModelFeedEnsure(m.model, 5, &set);
    MeshFeedFlushTo(region.data());
    CHECK(ModelFeedEnsure(m.model, 5, &set));
    CHECK(set.morph == (uint32_t)(uintptr_t)head.mesh.proto && set.morphNode == 0 && set.morphMesh == head.obj);
    int morphs = 0;
    for (const auto& r : RingRecords(region.data())) morphs += r.kind == MESH_MORPH_BASE;
    CHECK(morphs == 1);
}

// Phase 1E: a second zCMorphMesh on another node (the skull of a staff on the back) is drawn by g2render too
static void test_ensure_collects_extra_morphs() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 32768);
    G2TexRingInit(region.data(), region.size());
    FakeModel m;
    FakeHead head, skull;
    FakePolyWorld::put<void*>(m.node[0], 0x08, head.obj);
    FakePolyWorld::put<void*>(m.node[1], 0x08, skull.obj);
    MeshFeedReset(5);
    ModelMeshSet set;
    ModelFeedEnsure(m.model, 5, &set);
    MeshFeedFlushTo(region.data());
    CHECK(ModelFeedEnsure(m.model, 5, &set));
    CHECK(set.morph == (uint32_t)(uintptr_t)head.mesh.proto && set.morphNode == 0);
    CHECK(set.extraMorphCount == 1 && set.extraMorph[0] == (uint32_t)(uintptr_t)skull.mesh.proto);
    CHECK(set.extraMorphNode[0] == 1 && set.extraMorphMesh[0] == skull.obj);
}

// Phase 1E: a morph mesh's positions are used only while they still line up with the vertices g2render got for it;
// a layout change after sending (a part now skipped or included) would put every later vertex in the wrong place
static void test_morph_positions_only_when_layout_matches_sent_mesh() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 16384);
    G2TexRingInit(region.data(), region.size());
    FakeHead skull;
    MeshFeedReset(5);
    std::vector<float> pos;
    CHECK(!MeshFeedMorphPositions(skull.mesh.proto, &pos));          // not sent yet
    MeshFeedRequestMorph(skull.mesh.proto);
    MeshFeedFlushTo(region.data());
    CHECK(MeshFeedRequestMorph(skull.mesh.proto) != 0);
    CHECK(MeshFeedMorphPositions(skull.mesh.proto, &pos) && pos.size() == 12);
    uint32_t three = 3;
    memcpy(skull.mesh.sub + pm::Sub_NumWedges, &three, 4);            // the layout changed since it was sent
    CHECK(!MeshFeedMorphPositions(skull.mesh.proto, &pos));
}

// 4E9: an object that is itself a morph mesh (a fish, a flag, a water plant): one still node that carries it
static void test_free_morph_object_recorded_as_a_model() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 16384);
    G2TexRingInit(region.data(), region.size());
    FakeHead fish, other;
    alignas(4) uint8_t vob[0x200] = {};
    const float trafo[16] = {0, 0, 1, 500, 0, 1, 0, -900, -1, 0, 0, 70, 0, 0, 0, 1};   // turned; column vectors, as the engine
    memcpy(vob + 0x3C, trafo, 64);
    FakePolyWorld::put<void*>(vob, 0xC8, fish.obj);
    MeshFeedReset(5);
    ModelMeshSet set;
    CHECK(!FreeMorphSet(vob, fish.obj, 5, &set));                    // its mesh is not sent yet
    MeshFeedFlushTo(region.data());
    CHECK(FreeMorphSet(vob, fish.obj, 5, &set));
    CHECK(set.morph == (uint32_t)(uintptr_t)fish.mesh.proto && set.morphNode == 0 && set.morphMesh == fish.obj && set.skinCount == 0 && set.rigidCount == 0);
    CHECK(!FreeMorphSet(vob, fish.obj, 6, &set));                    // another level
    CHECK(!FreeMorphSet(vob, other.obj, 5, &set));                   // a character's head: its object shows something else
    CHECK(!FreeMorphSet(nullptr, fish.obj, 5, &set));
    float world[16];
    std::vector<float> nodes;
    CHECK(FreeMorphPose(vob, world, &nodes) && nodes.size() == 12);
    CHECK(world[12] == 500 && world[13] == -900 && world[14] == 70 && world[8] == 1 && world[2] == -1);
    const float still[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    CHECK(nodes.size() == 12 && memcmp(nodes.data(), still, sizeof(still)) == 0);
    FakePolyWorld::put<uint32_t>(vob, 0x104, 4); FakePolyWorld::put<float>(vob, 0xCC, 0.5f);   // fading: the game draws it
    CHECK(!FreeMorphSet(vob, fish.obj, 5, &set) && !FreeMorphPose(vob, world, &nodes));
    FakePolyWorld::put<uint32_t>(vob, 0x104, 0);
    FakePolyWorld::put<void*>(vob, 0xC8, vob);                       // the object shows something else now
    CHECK(!FreeMorphPose(vob, world, &nodes));
    CHECK(!FreeMorphPose((const void*)16, world, &nodes));           // gone
}

static uint32_t g_swapFrom = 0, g_swapTo = 0;
static uint32_t SwapOne(uint32_t t) { return t == g_swapFrom ? g_swapTo : t; }
static void test_head_texture_variant_swapped() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 16384);
    G2TexRingInit(region.data(), region.size());
    FakeModel m;
    FakeHead head;
    FakePolyWorld::put<void*>(m.node[0], 0x08, head.obj);
    MeshFeedReset(5);
    ModelMeshSet set;
    ModelFeedEnsure(m.model, 5, &set);
    MeshFeedFlushTo(region.data());
    CHECK(ModelFeedEnsure(m.model, 5, &set));
    std::vector<uint32_t> bases;
    ModelSwapBases(set, &bases);
    const uint32_t headTex = (uint32_t)(uintptr_t)head.mat.tex;
    CHECK(std::find(bases.begin(), bases.end(), headTex) != bases.end());
    g_swapFrom = headTex; g_swapTo = 0xB0B0;
    CHECK(ModelTextureSwaps(bases, &SwapOne, &set) == 1);
    CHECK(set.texRemap[0][0] == headTex && set.texRemap[0][1] == 0xB0B0);
}

static void test_ensure_sends_each_mesh_once() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 8192);
    G2TexRingInit(region.data(), region.size());
    FakeModel m;
    MeshFeedReset(5);
    ModelMeshSet set;
    CHECK(!ModelFeedEnsure(m.model, 5, &set));                  // queued, not in the ring yet
    MeshFeedFlushTo(region.data());
    CHECK(ModelFeedEnsure(m.model, 5, &set));
    CHECK(set.skinCount == 1 && set.skin[0] == (uint32_t)(uintptr_t)m.skin.proto);
    CHECK(set.rigidCount == 1 && set.rigid[0].meshId == (uint32_t)(uintptr_t)m.rigid.proto && set.rigid[0].node == 1);
    CHECK(ModelFeedEnsure(m.model, 5, &set));
    MeshFeedFlushTo(region.data());
    auto recs = RingRecords(region.data());
    CHECK(recs.size() == 2);
    int skinned = 0;
    for (const auto& r : recs) skinned += r.kind == MESH_SKINNED;
    CHECK(skinned == 1);
}

static void test_changed_softskin_list_resends() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 16384);
    G2TexRingInit(region.data(), region.size());
    FakeModel m;
    MeshFeedReset(5);
    ModelMeshSet set;
    ModelFeedEnsure(m.model, 5, &set);
    MeshFeedFlushTo(region.data());
    CHECK(ModelFeedEnsure(m.model, 5, &set));
    FakeSkin armour;                                            // armour changed: another soft skin
    SetSubMaterial(armour, m.mat.m);
    for (int p = 0; p < 4; ++p) armour.Put({{1, 0, 0, 0, 1}});
    armour.Seal();
    m.skins[0] = armour.proto;
    CHECK(!ModelFeedEnsure(m.model, 5, &set));                  // the new mesh is queued first
    MeshFeedFlushTo(region.data());
    CHECK(ModelFeedEnsure(m.model, 5, &set) && set.skin[0] == (uint32_t)(uintptr_t)armour.proto);
    auto recs = RingRecords(region.data());
    CHECK(recs.size() == 3 && recs.back().meshId == (uint32_t)(uintptr_t)armour.proto);
}

static void test_model_meshes_dropped_with_world() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 16384);
    G2TexRingInit(region.data(), region.size());
    FakeModel m;
    MeshFeedReset(5);
    ModelMeshSet set;
    ModelFeedEnsure(m.model, 5, &set);
    MeshFeedFlushTo(region.data());
    CHECK(ModelFeedEnsure(m.model, 5, &set));
    MeshFeedReset(6);                                           // another world
    CHECK(!ModelFeedEnsure(m.model, 6, &set));
    MeshFeedFlushTo(region.data());
    CHECK(ModelFeedEnsure(m.model, 6, &set));
    auto recs = RingRecords(region.data());
    CHECK(recs.size() == 4 && recs[2].worldSeq == 6 && recs[3].worldSeq == 6);
    CHECK(!ModelFeedEnsure(m.model, 5, &set));                  // asked for a world that is not the current one
}


// ---- Phase 1D Task 4: per-frame model instances
static ModelMeshSet OneSkin(uint32_t id) { ModelMeshSet s = {}; s.skin[0] = id; s.skinCount = 1; return s; }
static std::vector<float> NodeMats(uint32_t n, float base) {   // node k: identity with translation (base + k, 0, 0)
    std::vector<float> m(12 * n, 0.0f);
    for (uint32_t k = 0; k < n; ++k) { m[12 * k + 0] = m[12 * k + 5] = m[12 * k + 10] = 1; m[12 * k + 3] = base + k; }
    return m;
}
static void At(float w[16], float x, float y, float z) {
    memset(w, 0, 64); w[0] = w[5] = w[10] = w[15] = 1; w[12] = x; w[13] = y; w[14] = z;
}
struct ModelSlot {
    std::vector<ModelInstance> inst = std::vector<ModelInstance>(kG2MaxModels);
    std::vector<float> nodes = std::vector<float>(12 * (size_t)kG2MaxNodes), morph = std::vector<float>(3 * (size_t)kG2MaxMorphVerts);
    uint32_t Commit() { return ModelFrameCommit(inst.data(), nodes.data(), morph.data()); }
};
static void ModelFrameFresh() {
    ModelFrameReset();
    ModelFrameEnable(true);
    ModelFrameSetPoseReader(nullptr);
    float view[16];
    At(view, 0, 0, 0);
    ModelFrameSetView(view);
}

static void test_model_budget_overflow_leaves_rest_to_stream() {
    ModelFrameFresh();
    static uint8_t models[300];
    const auto mats = NodeMats(3, 0);
    float w[16];
    At(w, 100, 0, 0);
    for (int i = 0; i < 300; ++i) CHECK(ModelFrameRecord(&models[i], OneSkin(1000 + i), w, mats.data(), 3, 0, 1));
    ModelFrameEndFrame(0);
    ModelSlot s;
    CHECK(s.Commit() == kG2MaxModels);
    CHECK(ModelFrameCovered(&models[0]) && ModelFrameCovered(&models[255]));
    CHECK(!ModelFrameCovered(&models[256]) && !ModelFrameCovered(&models[299]));
    ModelFrameUncover();
    CHECK(!ModelFrameCovered(&models[0]));
}

static void test_model_texture_swaps_reach_the_instance() {   // the NPC's body variant replaces the prototype's texture
    ModelFrameFresh();
    static uint8_t a;
    const auto ma = NodeMats(2, 0);
    float w[16];
    At(w, 1, 2, 3);
    ModelMeshSet set = OneSkin(7);
    set.texRemap[0][0] = 0x1000; set.texRemap[0][1] = 0x2000;
    set.texRemap[1][0] = 0x1100; set.texRemap[1][1] = 0x2100;
    set.texRemapCount = 2;
    CHECK(ModelFrameRecord(&a, set, w, ma.data(), 2, 0, 1));
    ModelFrameEndFrame(0);
    ModelSlot s;
    CHECK(s.Commit() == 1);
    CHECK(s.inst[0].texRemapCount == 2);
    CHECK(s.inst[0].texRemap[0][0] == 0x1000 && s.inst[0].texRemap[0][1] == 0x2000);
    CHECK(s.inst[0].texRemap[1][0] == 0x1100 && s.inst[0].texRemap[1][1] == 0x2100);
}

static uint32_t ResolveSwap(uint32_t t) { return t == 10 ? 20 : t == 11 ? 11 : t == 12 ? 22 : t; }
static void test_model_texture_swaps_from_resolver() {
    ModelMeshSet set = {};
    const std::vector<uint32_t> bases = {10, 11, 12, 10, 0};   // repeated and empty ids collapse
    CHECK(ModelTextureSwaps(bases, &ResolveSwap, &set) == 2);
    CHECK(set.texRemapCount == 2);
    CHECK(set.texRemap[0][0] == 10 && set.texRemap[0][1] == 20);
    CHECK(set.texRemap[1][0] == 12 && set.texRemap[1][1] == 22);
    std::vector<uint32_t> many;
    for (uint32_t i = 0; i < 20; ++i) many.push_back(12);
    for (uint32_t i = 100; i < 120; ++i) many.push_back(i);
    CHECK(ModelTextureSwaps(many, [](uint32_t t) { return t + 1000; }, &set) == 8);   // capped at kG2MaxModelTexRemap
}

static void test_hidden_model_is_kept_for_its_shadow() {   // first person: the hero is in the packet, not in the picture
    ModelFrameFresh();
    static uint8_t a, b;
    const auto m = NodeMats(3, 10);
    float w[16];
    At(w, 1, 2, 3);
    for (const void* hide : {(const void*)&a, (const void*)nullptr}) {
        CHECK(ModelFrameRecord(&a, OneSkin(1), w, m.data(), 3, 0, 1) && ModelFrameRecord(&b, OneSkin(2), w, m.data(), 3, 0, 1));
        ModelFrameEndFrame(0);
        ModelFrameHide(hide);
        ModelSlot s;
        CHECK(s.Commit() == 2);
        for (int i = 0; i < 2; ++i) CHECK(((s.inst[i].flags & MODEL_DRAWN) != 0) == (s.inst[i].modelId != (uint32_t)(uintptr_t)hide));
        CHECK(ModelFrameDrawn(&a));                    // ours all the same: the game's own draws of it stay out
    }
}
static void test_node_matrices_packed_per_model() {
    ModelFrameFresh();
    static uint8_t a, b;
    const auto ma = NodeMats(3, 10), mb = NodeMats(5, 20);
    float w[16];
    At(w, 1, 2, 3);
    CHECK(ModelFrameRecord(&a, OneSkin(1), w, ma.data(), 3, 0.25f, 1.5f));
    CHECK(ModelFrameRecord(&b, OneSkin(2), w, mb.data(), 5, 0, 1));
    ModelFrameEndFrame(0);
    ModelSlot s;
    CHECK(s.Commit() == 2);
    CHECK(s.inst[0].firstNode == 0 && s.inst[0].nodeCount == 3 && s.inst[1].firstNode == 3 && s.inst[1].nodeCount == 5);
    CHECK(s.nodes[12 * 2 + 3] == 12 && s.nodes[12 * 3 + 3] == 20 && s.nodes[12 * 7 + 3] == 24);
    CHECK(s.inst[0].skin[0] == 1 && s.inst[0].skinCount == 1 && s.inst[0].world[13] == 2);
    CHECK(s.inst[0].fatness == 0.25f && s.inst[0].scale == 1.5f && (s.inst[0].flags & MODEL_DRAWN));
    CHECK(s.inst[0].modelId == (uint32_t)(uintptr_t)&a);
}

static void test_models_kept_known_off_screen() {
    ModelFrameFresh();
    static uint8_t near_, far_;
    const auto m = NodeMats(2, 0);
    float wn[16], wf[16];
    At(wn, 1000, 0, 0);                                        // 10 m from the camera
    At(wf, 5000, 0, 0);                                        // 50 m
    ModelFrameRecord(&near_, OneSkin(1), wn, m.data(), 2, 0, 1);
    ModelFrameRecord(&far_, OneSkin(2), wf, m.data(), 2, 0, 1);
    ModelFrameEndFrame(0);
    ModelSlot s;
    CHECK(s.Commit() == 2);
    ModelFrameEndFrame(1000);                                  // neither rendered: behind the camera
    CHECK(s.Commit() == 1);
    CHECK(s.inst[0].modelId == (uint32_t)(uintptr_t)&near_ && !(s.inst[0].flags & MODEL_DRAWN));
    CHECK(!ModelFrameCovered(&near_));                         // known, not drawn: the stream draws nothing anyway
    ModelFrameEndFrame(1900);
    CHECK(s.Commit() == 1);
    ModelFrameEndFrame(2100);                                  // more than 2 s since it was last rendered
    CHECK(s.Commit() == 0);
}

static void test_models_behind_the_camera_keep_their_shadow() {
    ModelFrameFresh();
    static uint8_t a, b;
    const auto m = NodeMats(2, 0);
    float w[16];
    At(w, 1000, 0, 0);
    ModelFrameKeepNear(true);
    ModelFrameRecord(&a, OneSkin(1), w, m.data(), 2, 0, 1);
    ModelFrameRecord(&b, OneSkin(2), w, m.data(), 2, 0, 1);
    ModelFrameEndFrame(0);
    ModelSlot s;
    ModelFrameEndFrame(60000);
    CHECK(s.Commit() == 2);
    ModelFrameForget(&a);
    CHECK(s.Commit() == 1 && s.inst[0].modelId == (uint32_t)(uintptr_t)&b);
    ModelFrameKeepNear(false);
    ModelFrameEndFrame(60001);
    CHECK(s.Commit() == 0);
}
static void test_model_pose_read_at_commit() {
    ModelFrameFresh();
    static uint8_t a;
    const auto m = NodeMats(2, 0);
    float w[16];
    At(w, 0, 0, 0);
    ModelFrameRecord(&a, OneSkin(1), w, m.data(), 2, 0, 1);
    ModelFrameEndFrame(0);
    ModelFrameSetPoseReader([](const void*, float world[16], std::vector<float>* nodes) {
        At(world, 7, 0, 0);
        *nodes = NodeMats(2, 40);
        return true;
    });
    ModelSlot s;
    CHECK(s.Commit() == 1 && s.inst[0].world[12] == 7 && s.nodes[3] == 40 && s.nodes[15] == 41);
    ModelFrameSetPoseReader([](const void*, float*, std::vector<float>*) { return false; });   // gone: left out
    CHECK(s.Commit() == 0);
    ModelFrameSetPoseReader(nullptr);
}

static void test_node_matrices_composed_from_parents() {
    alignas(4) uint8_t node[3][0x100] = {};
    void* nodes[3] = {node[0], node[1], node[2]};
    auto trafo = [&](int i, float tx, float ty) {   // engine 4x4 at +0x0C, column-vector: translation in column 3
        float m[16] = {1, 0, 0, tx, 0, 1, 0, ty, 0, 0, 1, 0, 0, 0, 0, 1};
        memcpy(node[i] + 0x0C, m, 64);
    };
    trafo(0, 1, 0); trafo(1, 10, 0); trafo(2, 0, 100);
    FakePolyWorld::put<void*>(node[1], 0x00, node[0]);
    FakePolyWorld::put<void*>(node[2], 0x00, node[1]);
    alignas(4) uint8_t model[0x200] = {};
    FakePolyWorld::put<void*>(model, 0x70, nodes); FakePolyWorld::put<int>(model, 0x78, 3);
    std::vector<float> out;
    CHECK(ReadModelNodes(model, &out) && out.size() == 36);
    CHECK(out[3] == 1 && out[12 + 3] == 11 && out[24 + 3] == 11 && out[24 + 7] == 100);
    alignas(4) uint8_t vob[0x100] = {};
    const float vt[16] = {0, 0, 1, 5, 0, 1, 0, 6, -1, 0, 0, 7, 0, 0, 0, 1};
    memcpy(vob + 0x3C, vt, 64);
    float w[16];
    CHECK(ReadVobWorld(vob, w));
    CHECK(w[12] == 5 && w[13] == 6 && w[14] == 7 && w[2] == -1 && w[8] == 1);   // transposed
}

static void test_mesh_sent_once_per_world() {
    TextureFeedReset();   // textures tracked by earlier tests point at their (gone) stack surfaces
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    FakeProgMesh m;
    FakeMat mat("ROCK", 0, 0);
    SetSubMaterial(m, mat.m);
    MeshFeedReset(3);
    CHECK(MeshFeedRequest(m.proto) == 0);                    // queued, not in the ring yet
    CHECK(!MeshFeedCovers(m.proto, (uint32_t)(uintptr_t)mat.tex));
    MeshFeedFlushTo(region.data());
    CHECK(MeshFeedRequest(m.proto) == (uint32_t)(uintptr_t)m.proto);
    FakeSurf surf = {{1, 2, 3, 4}};                          // and its texture delivered
    FakePolyWorld::put<void*>(mat.tex, 0xD4, &surf);
    std::vector<uint8_t> texRing(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(texRing.data(), texRing.size());
    TextureFeedSetReader(&FakeReader);
    TextureFeedFlushTo(texRing.data());
    CHECK(MeshFeedCovers(m.proto, (uint32_t)(uintptr_t)mat.tex));
    CHECK(!MeshFeedCovers(m.proto, 0x1234));                 // another texture of the same vob: not covered
    MeshFeedFlushTo(region.data());
    auto recs = RingRecords(region.data());
    CHECK(recs.size() == 1 && recs[0].worldSeq == 3);
}

// Phase 4B: g2render finds detailed files by these names
static void PutName(uint8_t* object, const char* name) {   // zCObject::objectName at +0x10: text at +8, length at +12
    FakePolyWorld::put<const char*>(object, 0x18, name);
    FakePolyWorld::put<uint32_t>(object, 0x1C, (uint32_t)strlen(name));
}
static void test_mesh_record_has_name() {
    FakeProgMesh m;
    FakeMat mat("ROCK", 0, 0);
    SetSubMaterial(m, mat.m);
    PutName(m.proto, "nw_nature_tanne_100p.3DS");
    MeshRecord r;
    std::vector<uint8_t> pay;
    std::vector<uint32_t> tex;
    CHECK(BuildMeshRecord(m.proto, 1, &r, &pay, &tex) && !strcmp(r.name, "NW_NATURE_TANNE_100P"));
    {   // a bow: its mesh has no name, the file it was made from has (+0x34, a zSTRING at +0x0C)
        FakeHead bow;
        alignas(4) uint8_t proto[0x40] = {};
        PutName(proto - 4, "Itrw_Bow_M_01.MMS");
        FakePolyWorld::put<void*>(bow.obj, 0x34, proto);
        std::vector<uint8_t> region(sizeof(TexRingHeader) + 16384);
        G2TexRingInit(region.data(), region.size());
        MeshFeedReset(5);
        MeshFeedRequestMorph(bow.mesh.proto, bow.obj);
        MeshFeedFlushTo(region.data());
        const auto recs = RingRecords(region.data());
        CHECK(recs.size() == 1 && recs[0].kind == MESH_MORPH_BASE && !strcmp(recs[0].name, "ITRW_BOW_M_01"));
        MeshFeedReset(5);
    }
}
// A bow on the ground or in the inventory: the object's visual is the morph mesh itself, at rest
static void test_still_morph_mesh_is_an_object() {
    FakeHead bow;
    alignas(4) uint8_t proto[0x40] = {};
    PutName(proto - 4, "ItRw_Bow_L_01.MMS");
    FakePolyWorld::put<void*>(bow.obj, 0x34, proto);
    CHECK(MorphIsStill(bow.obj));
    FakePolyWorld::put<uint32_t>(bow.obj, 0x6C + 8, 1);      // a movement is playing
    CHECK(!MorphIsStill(bow.obj));
    CHECK(!MorphIsStill(nullptr) && !MorphIsStill((const void*)8));
    MeshFeedReset(6);                                        // the first one asked about has no mesh yet: nothing to send, and the next is known all the same
    FakePolyWorld::put<void*>(bow.obj, 0x38, nullptr);
    CHECK(MeshFeedRequest(bow.obj) == 0 && !MeshIsMorph(bow.obj));
    FakePolyWorld::put<void*>(bow.obj, 0x38, bow.mesh.proto);
    CHECK(MeshIsMorph(bow.obj));
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 16384);
    G2TexRingInit(region.data(), region.size());
    MeshFeedReset(6);
    CHECK(MeshFeedRequest(bow.obj) == 0);
    MeshFeedFlushTo(region.data());
    const auto recs = RingRecords(region.data());
    CHECK(recs.size() == 1 && recs[0].kind == MESH_STATIC && recs[0].meshId == (uint32_t)(uintptr_t)bow.obj && !strcmp(recs[0].name, "ITRW_BOW_L_01"));
    CHECK(MeshFeedRequest(bow.obj) == (uint32_t)(uintptr_t)bow.obj);
    MeshFeedReset(6);
}
// The game puts such a mesh's corners in place itself and leaves WORLD empty: the place is found from what it draws
static void test_still_morph_mesh_place() {
    FakeHead bow;
    MeshFeedReset(6);
    bow.mesh.pos[0][2] = 60;                                 // not flat
    std::vector<MeshVertex> v;
    std::vector<uint32_t> idx;
    std::vector<MeshSub> subs;
    CHECK(BuildMorphBase(bow.obj, &v, &idx, &subs) && v.size() == 4);
    const float place[16] = {0, 2, 0, 0, -2, 0, 0, 0, 0, 0, 2, 0, 5, -7, 300, 1};
    struct Drawn { float p[3], n[3], uv[2]; } d[4];
    for (int i = 0; i < 4; ++i)
        for (int c = 0; c < 3; ++c) d[i].p[c] = v[i].pos[0] * place[c] + v[i].pos[1] * place[4 + c] + v[i].pos[2] * place[8 + c] + place[12 + c];
    float m[16] = {};
    CHECK(MorphPlace(bow.obj, d, sizeof(Drawn), 4, m));
    for (int i = 0; i < 16; ++i) CHECK(fabsf(m[i] - place[i]) < 1e-2f);
    CHECK(!MorphPlace(bow.obj, d, sizeof(Drawn), 3, m));     // other corners than the mesh has
    CHECK(!MorphPlace(nullptr, d, sizeof(Drawn), 4, m) && !MorphPlace(bow.mesh.proto, d, sizeof(Drawn), 4, m));
    bow.mesh.pos[0][2] = 0;                                  // flat: no telling
    CHECK(!MorphPlace(bow.obj, d, sizeof(Drawn), 4, m));
    float pos[6][3] = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}, {0, 0, 60}, {100, 100, 60}};   // more corners than a place alone can explain
    alignas(4) uint8_t wedge[6][pm::Wedge_Size] = {};
    for (uint16_t i = 0; i < 6; ++i) memcpy(wedge[i] + pm::Wedge_Pos, &i, 2);
    FakePolyWorld::put<const void*>(bow.mesh.proto, pm::Proto_Positions, pos);
    FakePolyWorld::put<uint32_t>(bow.mesh.proto, pm::Proto_NumPositions, 6);
    FakePolyWorld::put<uint32_t>(bow.mesh.proto, pm::Proto_NumNormals, 0);
    FakePolyWorld::put<const void*>(bow.mesh.sub, pm::Sub_Wedges, wedge);
    FakePolyWorld::put<uint32_t>(bow.mesh.sub, pm::Sub_NumWedges, 6);
    Drawn e[6] = {};
    for (int i = 0; i < 6; ++i) for (int c = 0; c < 3; ++c) e[i].p[c] = pos[i][0] * place[c] + pos[i][1] * place[4 + c] + pos[i][2] * place[8 + c] + place[12 + c];
    CHECK(MorphPlace(bow.obj, e, sizeof(Drawn), 6, m));
    e[5].p[0] += 40;                                         // it was bent as well
    CHECK(!MorphPlace(bow.obj, e, sizeof(Drawn), 6, m));
    MeshFeedReset(6);
}
static void test_long_name_is_cut() {
    alignas(4) uint8_t object[0x40] = {};
    const std::string s(80, 'a');
    PutName(object, s.c_str());
    char out[64];
    ReadObjectName(object, out);
    CHECK(strlen(out) == 63 && out[0] == 'A');
    ReadObjectName(nullptr, out);
    CHECK(!out[0]);
}
static void test_texture_record_has_name() {
    alignas(4) uint8_t tex[0x100] = {};
    FakeSurf s = {{1, 2, 3, 4}};
    FakePolyWorld::put<void*>(tex, 0xD4, &s);
    PutName(tex, "NW_NATURE_BARK_02.TGA");
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    TextureFeedReset();
    TextureFeedSetReader(&FakeReader);
    TextureFeedTrack((uintptr_t)tex);
    TextureFeedFlushTo(region.data());
    auto recs = ReadRing(region.data());
    CHECK(recs.size() == 1 && !strcmp(recs[0].first.name, "NW_NATURE_BARK_02"));
    TextureFeedReset();
}

static void test_mesh_id_reused_after_world_change_resends() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    FakeProgMesh m;
    FakeMat mat("ROCK", 0, 0);
    SetSubMaterial(m, mat.m);
    MeshFeedReset(3);
    MeshFeedRequest(m.proto);
    MeshFeedFlushTo(region.data());
    MeshFeedReset(4);                                        // new world: the same pointer may be another mesh now
    CHECK(MeshFeedRequest(m.proto) == 0);
    CHECK(!MeshFeedCovers(m.proto, (uint32_t)(uintptr_t)mat.tex));
    MeshFeedFlushTo(region.data());
    auto recs = RingRecords(region.data());
    CHECK(recs.size() == 2 && recs[1].worldSeq == 4);
}

static void test_vanilla_collects_no_meshes() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 4096);
    G2TexRingInit(region.data(), region.size());
    FakeProgMesh a, b;
    FakeMat mat("ROCK", 0, 0);
    SetSubMaterial(a, mat.m);
    SetSubMaterial(b, mat.m);
    MeshFeedReset(3);
    MeshFeedRequest(a.proto);
    MeshFeedFlushTo(region.data());
    WorldFrameSetVanilla(true);
    const size_t had = MeshFeedCount();
    CHECK(MeshFeedRequest(b.proto) == 0 && MeshFeedCount() == had);
    CHECK(MeshFeedRequest(a.proto) != 0);                 // g2render has this one
    WorldFrameSetVanilla(false);
    MeshFeedRequest(b.proto);
    MeshFeedFlushTo(region.data());
    CHECK(MeshFeedRequest(b.proto) != 0);
    MeshFeedReset(0);
    TextureFeedReset();
}
static void test_mesh_waits_for_ring_room() {
    std::vector<uint8_t> region(sizeof(TexRingHeader) + 320);   // room for one 96+184-byte record
    G2TexRingInit(region.data(), region.size());
    FakeProgMesh a, b;
    FakeMat mat("ROCK", 0, 0);
    SetSubMaterial(a, mat.m);
    SetSubMaterial(b, mat.m);
    MeshFeedReset(5);
    MeshFeedRequest(a.proto);
    MeshFeedRequest(b.proto);
    MeshFeedFlushTo(region.data());
    CHECK(MeshFeedRequest(a.proto) != 0 && MeshFeedRequest(b.proto) == 0);   // b waits
    ((TexRingHeader*)region.data())->readPos = ((TexRingHeader*)region.data())->writePos;   // g2render consumed a
    MeshFeedFlushTo(region.data());
    CHECK(MeshFeedRequest(b.proto) != 0);
}

// ---- Phase 1C Task 3: instances per frame
static void Ident4(float* m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1; }
static void Mul4(const float* a, const float* b, float* o) {   // o = a * b (row-major)
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) { float t = 0; for (int k = 0; k < 4; ++k) t += a[4 * i + k] * b[4 * k + j]; o[4 * i + j] = t; }
}
static void Xform(const float* v, float w, const float* m, float* o) {   // o = (v, w) * m
    for (int j = 0; j < 3; ++j) o[j] = v[0] * m[j] + v[1] * m[4 + j] + v[2] * m[8 + j] + w * m[12 + j];
}
static bool Close(float a, float b) { return fabsf(a - b) < 1e-3f; }
// The camera at (10, 20, 30) turned 90 degrees about z: view = T(-10,-20,-30) * Rz(90).
static void TestView(float* view) {
    float t[16], rz[16];
    Ident4(t); t[12] = -10; t[13] = -20; t[14] = -30;
    Ident4(rz); rz[0] = 0; rz[1] = 1; rz[4] = -1; rz[5] = 0;
    Mul4(t, rz, view);
}
struct SentMesh {   // a FakeProgMesh whose record is in a ring, for world 9 (its texture sent too, unless asked)
    FakeProgMesh m;
    FakeMat mat{"ROCK", 0, 0};
    FakeSurf surf = {{1, 2, 3, 4}};
    std::vector<uint8_t> ring = std::vector<uint8_t>(sizeof(TexRingHeader) + 8192);
    std::vector<uint8_t> texRing = std::vector<uint8_t>(sizeof(TexRingHeader) + 4096);
    explicit SentMesh(bool sendTexture = true) {
        G2TexRingInit(ring.data(), ring.size());
        G2TexRingInit(texRing.data(), texRing.size());
        FakePolyWorld::put<void*>(mat.tex, 0xD4, &surf);
        SetSubMaterial(m, mat.m);
        TextureFeedReset();
        TextureFeedSetReader(&FakeReader);
        MeshFeedReset(9);
        MeshFeedRequest(m.proto);
        MeshFeedFlushTo(ring.data());
        if (sendTexture) SendTexture();
    }
    void SendTexture() { TextureFeedFlushTo(texRing.data()); }
    uint32_t tex() const { return (uint32_t)(uintptr_t)mat.tex; }
};
struct FakeVobBuf { alignas(4) uint8_t b[0x120] = {}; };   // a zCVob: its own visual at +0xC8
static VobDraw DrawOf(FakeVobBuf* vob, const void* visual, const float* objToWorld, const float* view) {
    const uint32_t v = (uint32_t)(uintptr_t)visual;
    memcpy(vob->b + kVobVisualOffset, &v, 4);
    VobDraw d = {};
    d.vob = vob; d.visual = visual; d.worldPass = true;
    Mul4(objToWorld, view, d.world);
    d.ambient = 0x00303030;
    return d;
}

static void test_one_instance_per_vob_per_frame() {
    SentMesh sm;
    float view[16], obj[16];
    TestView(view);
    Ident4(obj);
    FakeVobBuf vob;
    VobFrameReset();
    VobFrameSetView(view);
    for (int i = 0; i < 3; ++i) VobFrameNote(DrawOf(&vob, sm.m.proto, obj, view));   // three submesh draws
    VobFrameEndFrame();
    VobInstance slot[4];
    CHECK(VobFrameCommit(slot, 4) == 1);
    CHECK(slot[0].meshId == (uint32_t)(uintptr_t)sm.m.proto && slot[0].ambient == 0x00303030);
    CHECK(slot[0].key == (uint32_t)(uintptr_t)&vob);              // Phase 2: the same object next frame
    CHECK(VobFrameCommit(slot, 4) == 0);                     // committed once; nothing noted since
    VobDraw held = DrawOf(&vob, sm.m.proto, obj, view);      // the mesh rendered for a vob whose visual is a model
    const uint32_t model = 0x12345678;
    memcpy(vob.b + kVobVisualOffset, &model, 4);
    VobFrameSetView(view);
    VobFrameNote(held);
    VobFrameEndFrame();
    CHECK(VobFrameCommit(slot, 4) == 0);
}

// Phase 1E Task 3: a wind vob's draw (WORLD = identity, the engine bent it) becomes an instance with the vob's own
// object -> world (zCVob +0x3C, column-vector) and its wind strength (+0xD8, mode +0xD4).
static void PutVobTrafo(FakeVobBuf& vob, float tx, float ty, float tz) {
    float m[16] = {1, 0, 0, tx, 0, 1, 0, ty, 0, 0, 1, tz, 0, 0, 0, 1};
    memcpy(vob.b + 0x3C, m, 64);
}
static VobDraw IdentityDrawOf(FakeVobBuf* vob, const void* visual, uint32_t mode, float strength) {
    const uint32_t v = (uint32_t)(uintptr_t)visual;
    memcpy(vob->b + kVobVisualOffset, &v, 4);
    memcpy(vob->b + 0xD4, &mode, 4);
    memcpy(vob->b + 0xD8, &strength, 4);
    VobDraw d = {};
    d.vob = vob; d.visual = visual; d.worldPass = true;
    Ident4(d.world);
    return d;
}
static void test_identity_draw_becomes_wind_instance() {
    SentMesh sm;
    float view[16];
    TestView(view);
    FakeVobBuf vob;
    PutVobTrafo(vob, 100, 0, 50);
    VobFrameReset();
    VobFrameEnableVegetation(true);
    VobFrameSetView(view);
    VobFrameNote(IdentityDrawOf(&vob, sm.m.proto, 1, 0.5f));
    VobFrameEndFrame();
    VobInstance slot[4];
    CHECK(VobFrameCommit(slot, 4) == 1);
    CHECK(slot[0].world[12] == 100.0f && slot[0].world[13] == 0.0f && slot[0].world[14] == 50.0f && slot[0].world[15] == 1.0f);
    CHECK(slot[0].world[0] == 1.0f && slot[0].world[5] == 1.0f && fabsf(slot[0].wind - sqrtf(0.5f)) < 1e-6f);   // ruling b
    VobFrameSetWindScale(2.0f);                              // [Wind] Amplitude
    VobFrameSetView(view);
    VobFrameNote(IdentityDrawOf(&vob, sm.m.proto, 1, 0.25f));
    VobFrameEndFrame();
    CHECK(VobFrameCommit(slot, 4) == 1 && fabsf(slot[0].wind - 1.0f) < 1e-6f);
    VobFrameSetWindScale(1.0f);
    CHECK(VobFrameCovered(&vob, sm.m.proto, sm.tex()));
    VobFrameSetView(view);                                   // an ordinary vob draw carries no wind
    VobFrameNote(DrawOf(&vob, sm.m.proto, view, view));
    VobFrameEndFrame();
    CHECK(VobFrameCommit(slot, 4) == 1 && slot[0].wind == 0.0f);
    VobFrameEnableVegetation(false);
}
static void test_identity_draw_without_vob_world_left_to_stream() {
    SentMesh sm;
    float view[16];
    TestView(view);
    FakeVobBuf vob;                                          // its trafo is all zero: not an object -> world
    VobFrameReset();
    VobFrameEnableVegetation(true);
    VobFrameSetView(view);
    VobFrameNote(IdentityDrawOf(&vob, sm.m.proto, 1, 0.5f));
    VobFrameEndFrame();
    VobInstance slot[4];
    CHECK(VobFrameCommit(slot, 4) == 0);
    CHECK(!VobFrameCovered(&vob, sm.m.proto, sm.tex()));
    VobFrameEnableVegetation(false);
}
static bool FakeClass(const void* visual, char* name, size_t cap) {   // the first byte tells
    strcpy_s(name, cap, *(const uint8_t*)visual == 0xF1 ? ".?AVzCParticleFX@@" : ".?AVzCProgMeshProto@@");
    return true;
}
static void PutVisual(FakeVobBuf& vob, const void* visual) {
    const uint32_t v = (uint32_t)(uintptr_t)visual, shown = 1;
    memcpy(vob.b + kVobVisualOffset, &v, 4); memcpy(vob.b + g2::Vob_Flags, &shown, 4);
}
static void test_windows_are_listed() {
    SentMesh sm;
    static const char kName[] = "NW_CITY_WINDOW_WOOD_IN_02.3DS";
    const uint32_t s = (uint32_t)(uintptr_t)kName, len = sizeof(kName) - 1;
    FakeVobBuf window, hidden, chair;
    FakeProgMesh other;
    memcpy(sm.m.proto + 0x10 + 8, &s, 4); memcpy(sm.m.proto + 0x10 + 12, &len, 4);
    PutVobTrafo(window, 100, 20, 50); PutVobTrafo(hidden, 1, 2, 3); PutVobTrafo(chair, 0, 0, 0);
    PutVisual(window, sm.m.proto); PutVisual(hidden, sm.m.proto); PutVisual(chair, other.proto);
    memset(hidden.b + g2::Vob_Flags, 0, 4);
    for (FakeVobBuf* v : {&window, &hidden, &chair}) RayVobAdded(kW1, v->b);
    WorldWindow w[4] = {};
    CHECK(RayVobWindows(w, 4) == 1);
    CHECK(w[0].kind == WINDOW_IN_2 && w[0].id == (uint32_t)(uintptr_t)window.b && w[0].world[9] == 100 && w[0].world[10] == 20 && w[0].world[11] == 50 && w[0].world[0] == 1 && w[0].world[4] == 1 && w[0].world[8] == 1);
    MeshFeedReset(MeshFeedWorldSeq() + 1);
    const size_t meshes = MeshFeedCount();
    RayVobWindowModels();                                              // its model goes out though nothing of it was seen
    CHECK(MeshFeedCount() > meshes);
    CHECK(RayVobWindows(w, 0) == 0);
    RayVobWorldGone(kW1);
    CHECK(RayVobWindows(w, 4) == 0);
}
static WorldWindow WindowAt(uint32_t id, float x, float z, float into) {   // into: +1: the wall lies towards +z
    WorldWindow w = {WINDOW_IN_2, id, {into, 0, 0, 0, 1, 0, 0, 0, into, x, 100, z}};
    return w;
}
// Doors of cupboards and of the stove: the one looked at, by itself; not from behind, from afar or with something else in the way
static void test_doors_open_singly() {
    DoorsReset();
    DoorsHave(~0u);
    CHECK(DoorsKind("NW_CITY_CUPBOARD_RICH_01.3DS") >= 0 && DoorsKind("nw_city_cupboard_poor_02.3ds") >= 0 && DoorsKind("STOVE_NW_CITY_01") >= 0);
    CHECK(DoorsKind("NW_CITY_CUPBOARD_RICH_011.3DS") < 0 && DoorsKind("NW_CITY_CHEST") < 0 && DoorsKind("") < 0);
    const int high = DoorsKind("NW_CITY_CUPBOARD_RICH_01.3DS"), stove = DoorsKind("STOVE_NW_CITY_01");
    float world[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1000, 105, 2000, 1};   // its front looks to -z
    auto eye = [&](float x, float y, float z, float tx, float ty, float tz, bool on = true) {   // the camera there, looking at that
        float l[3] = {tx - x, ty - y, tz - z}, v[16] = {};
        const float n = sqrtf(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
        for (float& a : l) a /= n;
        const float r = sqrtf(l[0] * l[0] + l[2] * l[2]), right[3] = {l[2] / r, 0, -l[0] / r};
        const float up[3] = {l[1] * right[2] - l[2] * right[1], l[2] * right[0] - l[0] * right[2], l[0] * right[1] - l[1] * right[0]};
        for (int k = 0; k < 3; ++k) { v[4 * k] = right[k]; v[4 * k + 1] = up[k]; v[4 * k + 2] = l[k]; }
        v[12] = -(x * right[0] + y * right[1] + z * right[2]); v[13] = -(x * up[0] + y * up[1] + z * up[2]); v[14] = -(x * l[0] + y * l[1] + z * l[2]); v[15] = 1;
        DoorsFrame(v, on);
    };
    auto shown = [&] { return DoorsSeen(high, world, &high); };
    auto wait = [&](double s, bool busy = false) { for (double t = 0; t < s; t += 0.02) { shown(); DoorsStep(0.02, busy); } };
    WindowHand hand = {{1000, 105, 1880}, {0, 0, 1}, true};
    const float cx = 1000, cy = 260, cz = 1550;                          // behind the player, over the shoulder
    CHECK(shown() == 0);
    wait(0.1);
    const float door[4][2] = {{-23, -62}, {23, -62}, {-23, 48}, {23, 48}};
    uint32_t want = 0;
    for (int d = 0; d < 4; ++d) {
        eye(cx, cy, cz, 1000 + door[d][0], 105 + door[d][1], 1965);
        CHECK(DoorsTake(hand, nullptr));
        wait(0.3);
        const uint32_t half = shown() >> (8 * d) & 255;
        CHECK(half > 5 && half < 250);
        wait(2);
        want |= 255u << (8 * d);
        CHECK(shown() == want);
    }
    float again[16]; memcpy(again, world, sizeof(again));                // a savegame of the same level; and places come through the camera
    again[12] += 1.5f;
    CHECK(DoorsSeen(high, again, &want) == want);
    eye(cx, cy, cz, 1000 - 23, 105 - 62, 1965);
    CHECK(DoorsTake(hand, nullptr));
    wait(2);
    CHECK(shown() == (want & ~255u));
    // not these
    WindowHand h = hand; h.at[2] = 1700; CHECK(!DoorsTake(h, nullptr));    // too far
    h = hand; h.ahead[2] = -1; CHECK(!DoorsTake(h, nullptr));             // turned away
    h = hand; h.at[2] = 2120; h.ahead[2] = -1; CHECK(!DoorsTake(h, nullptr));   // behind it
    h = hand; h.at[1] += 400; CHECK(!DoorsTake(h, nullptr));              // on the floor above
    CHECK(!DoorsTake(hand, &hand));                                       // the game has something else in focus
    eye(cx, cy, cz, 1000, 105, 1965, false); CHECK(!DoorsTake(hand, nullptr));   // the simple models have no doors
    CHECK(shown() == (want & ~255u));                                     // but the detailed ones are still fading out
    eye(cx, cy, cz, 1000, 105, 1965);
    DoorsHave(~(1u << high)); CHECK(!DoorsTake(hand, nullptr));            // no such model in the pack
    DoorsHave(~0u);
    const WorldWindow beside = WindowAt(77, 1090, 2010, 1);                // a window next to it: whichever is nearer to the middle of the picture
    auto look = [&](float x) { eye(cx, cy, cz, x, 105, 1985); hand.ahead[0] = (x - 1000) / 300; };
    WindowsSet(&beside, 1);                                                // (shuts the doors)
    shown();
    look(1090); CHECK(!DoorsTake(hand, nullptr));
    look(980); CHECK(DoorsTake(hand, nullptr));
    WindowsSet(nullptr, 0);
    hand.ahead[0] = 0;
    shown();
    eye(cx, cy, cz, 1000, 105, 1965);
    for (int i = 0; i < 9; ++i) DoorsStep(0.02, false);                   // out of sight
    CHECK(!DoorsTake(hand, nullptr));
    // the stove, which the game acts on too
    int pan = 0;
    float at[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5000, 0, 0, 1};    // its front looks to +z
    auto stoved = [&](double s, bool busy) { for (double t = 0; t < s; t += 0.02) { DoorsSeen(stove, at, &pan); DoorsStep(0.02, busy); } return DoorsSeen(stove, at, &pan); };
    stoved(0.1, false);
    WindowHand cook = {{5000, 90, 150}, {0, 0, -1}, true};
    eye(5000, 200, 450, 5000, 60, 50);
    CHECK(!DoorsTake(cook, &hand) && DoorsTake(cook, &pan));
    CHECK(stoved(3, true) == 0);                                          // they cook
    CHECK(DoorsTake(cook, &pan) && stoved(3, false) == 255);              // nothing to cook: the door
    CHECK(DoorsTake(cook, nullptr) && stoved(3, false) == 0);
    eye(5000, 200, 450, 5400, 60, 450);                                   // while they cook the key is free: at once, wherever the camera looks
    cook.busy = true;
    CHECK(!DoorsTake(cook, &hand) && DoorsTake(cook, &pan) && stoved(3, true) == 255);
    CHECK(DoorsTake(cook, &pan) && stoved(3, true) == 0);
    CHECK(!DoorsTake(cook, nullptr));                                     // busy with something that shows nothing
    cook.busy = false;
    eye(5000, 200, 450, 5000, 60, 50);
    // a jointed thing's part hangs on a node: turned half round and 40 higher here, twice the size
    ModelInstance in = {};
    memcpy(in.world, at, sizeof(at));
    in.scale = 2; in.nodeCount = 2; in.firstNode = 1; in.rigidCount = 1; in.rigid[0][1] = 1;
    float nodes[36] = {}, part[16];
    const float turned[12] = {-1, 0, 0, 0, 0, 1, 0, 40, 0, 0, -1, 5};
    memcpy(nodes + 24, turned, sizeof(turned));
    CHECK(DoorsPartAt(in, nodes, part));
    CHECK(part[0] == -2 && part[5] == 2 && part[10] == -2 && part[12] == 5000 && part[13] == 80 && part[14] == 10);
    in.rigid[0][1] = 2; CHECK(!DoorsPartAt(in, nodes, part));               // no such node
    DoorsReset();
    CHECK(shown() == 0);
    VobInstance none[1] = {};
    none[0].meshId = kG2PaintedMesh;                                      // not an object of the game's
    DoorsDress(none, 1);
    CHECK(none[0].doors == 0);
}
static void test_windows_open_and_close() {
    const WorldWindow w[2] = {WindowAt(11, 0, 0, 1), WindowAt(12, 5000, 0, 1)};
    const float noon = 0, night = 0.5f, evening = 7 / 24.0f, nine = 9 / 24.0f;
    WindowsSet(w, 2);
    WindowsStep(night, 0.016, nullptr);
    CHECK(WindowClosed(11) == 1 && WindowClosed(12) == 1 && WindowClosed(99) == 0);   // at once: nobody saw it open
    WindowsStep(noon, 0.016, nullptr);
    CHECK(WindowClosed(11) == 0);                                       // the player slept
    WindowsStep(evening, 0.016, nullptr);
    int first[2] = {-1, -1}, n = 0;
    bool between = false;
    for (float h = evening; h < nine; h += 0.0002f, ++n) {              // time goes by: they close, one before the other
        WindowsStep(h, 0.016, nullptr);
        for (int k = 0; k < 2; ++k) { const float c = WindowClosed(11 + k); if (c > 0 && first[k] < 0) first[k] = n; between = between || (c > 0.3f && c < 0.7f); }
    }
    printf("  closing after %d and %d steps\n", first[0], first[1]);
    CHECK(WindowClosed(11) == 1 && WindowClosed(12) == 1);
    CHECK(between && first[0] > 0 && first[1] > 0 && first[0] != first[1]);
    // by hand: from the room, looking at it; not from behind the wall, not looking away, not from afar
    WindowsStep(noon, 0.016, nullptr);
    auto press = [&](float x, float z, float az) { WindowHand a = {{x, 90, z}, {0, 0, az}, true}; WindowsStep(noon, 0.016, &a); a.pressed = false; for (int i = 0; i < 120; ++i) WindowsStep(noon, 0.016, &a); return WindowClosed(11); };
    CHECK(press(0, 150, -1) == 0);
    const uint8_t both[kG2MaxWindows / 8] = {1};                        // the first has another one there: then it is reached from there too
    WindowsBoth(both);
    CHECK(press(0, 150, -1) == 1);
    uint8_t poses[4] = {7, 7, 7, 7};
    WindowsPoses(poses, 4);
    CHECK(poses[0] == 255 && poses[1] == 0 && poses[2] == 0 && poses[3] == 0);
    CHECK(press(0, 150, -1) == 0);
    WindowsBoth(std::vector<uint8_t>(kG2MaxWindows / 8).data());
    CHECK(press(0, 150, -1) == 0);
    CHECK(press(0, -150, -1) == 0);
    CHECK(press(0, -400, 1) == 0);
    CHECK(press(30, -150, 1) == 1 && WindowClosed(12) == 0);
    CHECK(press(30, -150, 1) == 0);
    CHECK(press(30, -150, 1) == 1);
    WindowsStep(night, 0.016, nullptr); WindowsStep(noon, 0.016, nullptr);
    CHECK(WindowClosed(11) == 0);                                       // the next morning counts again
    press(30, -150, 1);
    VobInstance in[2] = {};
    in[0].key = 912; in[1].key = 911; in[1].flags = VOB_RAYS_ONLY;      // another savegame: the same windows are other objects now
    in[0].world[12] = 5000.4f; in[0].world[13] = 100; in[1].world[12] = -0.6f; in[1].world[13] = 100.3f; in[1].world[14] = 0.2f;
    WindowsDress(in, 2);
    CHECK(in[0].flags == 0 && in[1].flags == (VOB_RAYS_ONLY | 255u << 8) && G2VobClosed(in[1].flags) == 1);
    in[0].world[12] = 30;                                               // something else beside it
    WindowsDress(in, 1);
    CHECK(in[0].flags == 0);
    WindowsSet(nullptr, 0);
}
static void test_painted_windows_are_found() {   // a wall of 2 x 1 pictures, 240 cm each, facing -z; half a picture more; and a wall behind the first
    CHECK(PaintedKindOf("nw_city_rich_window_01.tga") == WINDOW_PAINTED_RICH && PaintedKindOf("NW_CITY_WINDOW_03") == WINDOW_PAINTED_SHUT);
    CHECK(!PaintedKindOf("NW_CITY_WINDOW_031.TGA") && !PaintedKindOf("NW_CITY_RICH_WALL_01.TGA") && !PaintedKindOf(""));
    std::vector<WorldVertex> v;
    std::vector<uint32_t> idx;
    auto quad = [&](float x0, float x1, float z, float u0, float u1) {
        const uint32_t at = (uint32_t)v.size();
        for (int k = 0; k < 4; ++k) {
            WorldVertex w = {};
            const bool right = k == 2 || k == 3, up = k == 1 || k == 2;
            w.pos[0] = right ? x1 : x0; w.pos[1] = up ? 240.0f : 0; w.pos[2] = z; w.nrm[2] = -1; w.uv[0] = right ? u1 : u0; w.uv[1] = up ? 0.0f : 1; w.color = 0xFF505050;
            v.push_back(w);
        }
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(at + i);
    };
    quad(0, 480, 0, 0, 2);
    quad(480, 600, 0, 0, 0.5f);
    quad(0, 240, 50, 0, 1);
    const PaintedGroup g[2] = {{WINDOW_PAINTED_RICH, 0, 12}, {0, 12, 6}};
    WorldWindow w[8] = {};
    const uint32_t n = PaintedFind(v.data(), idx.data(), g, 2, w, 8);
    CHECK(n == 2);
    const WorldWindow &a = w[0].world[9] < w[1].world[9] ? w[0] : w[1], &b = w[0].world[9] < w[1].world[9] ? w[1] : w[0];
    printf("  at %.1f %.1f, %.2f x %.2f of the model, kinds %u and %u\n", a.world[9], a.world[10], a.world[0], a.world[4], a.kind, b.kind);
    CHECK(a.kind == WINDOW_PAINTED_RICH && b.kind == (WINDOW_PAINTED_RICH | WINDOW_ROOM));
    CHECK(fabsf(a.world[9] - 252.5f / 512 * 240) < 0.1f && fabsf(a.world[10] - (1 - 208.5f / 512) * 240) < 0.1f && fabsf(b.world[9] - a.world[9] - 240) < 0.1f);
    CHECK(fabsf(a.world[0] * 27 - 135 / 1024.0f * 240) < 0.1f && fabsf(a.world[4] * 49 - 193 / 1024.0f * 240) < 0.1f && fabsf(a.world[8] - 1) < 1e-3f);
    CHECK((a.id & 1) && a.id != b.id && a.light == 0x50);
    CHECK(fabsf(b.world[8] - 1) < 1e-3f);
    const size_t vs = v.size();
    quad(300, 340, 85, 0, 0.1f);                                           // an inner wall behind one side of the second: its small room would show in it
    const PaintedGroup g3[2] = {{WINDOW_PAINTED_RICH, 0, 12}, {0, 12, 12}};
    CHECK(PaintedFind(v.data(), idx.data(), g3, 2, w, 8) == 2);
    const WorldWindow& c = w[0].world[9] < w[1].world[9] ? w[1] : w[0];
    printf("  the room is %.1f cm deep\n", 87 * c.world[8]);
    CHECK((c.kind & WINDOW_ROOM) && 87 * c.world[8] < 84 && 87 * c.world[8] > 78);
    v.resize(vs); idx.resize(18);
    for (WorldVertex& x : v) x.uv[1] = 1 - x.uv[1];                       // upside down: a painter's mistake, not a window
    CHECK(PaintedFind(v.data(), idx.data(), g, 2, w, 8) == 0);
}
static void test_out_of_view_objects_cast_shadows() {
    SentMesh sm;
    float view[16], obj[16];
    TestView(view);
    Ident4(obj);
    const float cam[3] = {};
    FakeVobBuf behind, far_, hidden, drawn;
    PutVobTrafo(behind, 100, 0, 50); PutVobTrafo(far_, kRayVobReach + 100, 0, 0); PutVobTrafo(hidden, 100, 0, 0); PutVobTrafo(drawn, 0, 0, 0);
    for (FakeVobBuf* v : {&behind, &far_, &hidden, &drawn}) PutVisual(*v, sm.m.proto);
    memset(hidden.b + g2::Vob_Flags, 0, 4);
    RayVobsSetClassReader(FakeClass);
    for (FakeVobBuf* v : {&behind, &far_, &hidden, &drawn}) RayVobAdded(kW1, v->b);
    VobFrameReset();
    VobFrameSetView(view);
    VobFrameNote(DrawOf(&drawn, sm.m.proto, obj, view));
    VobFrameEndFrame();
    VobInstance slot[8];
    const uint32_t n = VobFrameCommit(slot, 8);
    CHECK(n == 1);
    uint32_t extra = 0;
    for (int i = 0; i < 20; ++i) extra = RayVobsCommit(slot + n, 8 - n, cam);   // the level is looked through in parts
    CHECK(extra == 1);
    CHECK(slot[1].flags == VOB_RAYS_ONLY && slot[1].world[12] == 100 && slot[1].world[14] == 50 && slot[1].world[15] == 1);
    CHECK(slot[1].meshId == (uint32_t)(uintptr_t)sm.m.proto);
    PutVobTrafo(behind, 200, 0, 50);                                            // it moves: seen at once
    CHECK(RayVobsCommit(slot + n, 8 - n, cam) == 1 && slot[1].world[12] == 200);
    CHECK(RayVobsCommit(slot + n, 0, cam) == 0);
    RayVobRemoved(kW1, behind.b);
    CHECK(RayVobsCommit(slot + n, 8 - n, cam) == 0);
    RayVobWorldGone(kW1);
    RayVobsSetClassReader(nullptr);
}
static void test_tree_names() {
    for (const char* n : {"NW_NATURE_TANNE_75P.3DS", "OW_LOB_DEADTREE_04.3DS", "OW_NATURE_OLDTREE_02.3DS", "NW_NATURE_BAUM_01.3DS", "ADDON_PLANTS_PALM_BEND_01_199P.3DS", "ow_lob_tree_v11.3ds"}) CHECK(IsTreeName(n));
    for (const char* n : {"NW_NATURE_BAUMSTUMPF_02_115P.3DS", "NW_NATURE_BAUMSTAMM_01_30P.3DS", "OW_LOB_TREE_ROOT_V2.3DS", "NW_CITY_STREETLAMP.3DS", "NW_MISC_FIREPLACE_01.3DS", "OC_FIREWOOD_V2.3DS", ""}) CHECK(!IsTreeName(n));
    CHECK(!IsTreeName(nullptr));
}
static void PutTree(FakeVobBuf& b, const void* visual, float x, float z, uint32_t light) {
    PutVobTrafo(b, x, 0, z); PutVisual(b, visual);
    memcpy(b.b + 0xE4, &light, 4);
    const float dir[3] = {0, -1, 0};
    memcpy(b.b + 0xEC, dir, 12);
}
static void test_trees_stay_solid_far_away() {
    SentMesh sm;
    PutName(sm.m.proto, "NW_NATURE_TANNE_75P.3DS");
    float view[16], proj[16] = {1, 0, 0, 0, 0, 1.7f, 0, 0, 0, 0, 1, 1, 0, 0, -1, 0}, obj[16];
    Ident4(view); Ident4(obj);
    FakeVobBuf game, edge, mid, beyond, behind, side, hidden;
    PutTree(game, sm.m.proto, 0, 7000, 0xFFC8C8C8); PutTree(mid, sm.m.proto, 0, 20000, 0xFFC8C8C8); PutTree(edge, sm.m.proto, 0, 28000, 0xFFC8C8C8);
    PutTree(beyond, sm.m.proto, 0, 30100, 0xFFC8C8C8); PutTree(behind, sm.m.proto, 0, -20000, 0xFFC8C8C8); PutTree(side, sm.m.proto, 25000, 9000, 0xFFC8C8C8);
    PutTree(hidden, sm.m.proto, 0, 20000, 0xFFC8C8C8);
    memset(hidden.b + g2::Vob_Flags, 0, 4);
    RayVobsSetClassReader(FakeClass);
    for (FakeVobBuf* v : {&game, &edge, &mid, &beyond, &behind, &side, &hidden}) RayVobAdded(kW1, v->b);
    VobFrameReset();
    VobFrameSetView(view);
    VobDraw d = DrawOf(&game, sm.m.proto, obj, view);
    d.world[14] = 7000; d.blended = true; d.transparency = 0.6f;           // the game has it half gone
    VobFrameNote(d);
    VobFrameEndFrame();
    static VobInstance slot[16], first;
    const uint32_t n = VobFrameCommit(slot, 16);
    CHECK(n == 1 && slot[0].transparency == 0.6f);
    first = slot[0];
    uint32_t lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = 0xFF000000u | i << 16 | (i / 2) << 8 | i / 4;   // a reddish day
    const FarView v = {{0, 0, 0}, view, proj, lut};
    uint32_t far_ = 0;
    for (int i = 0; i < 20; ++i) { slot[0] = first; far_ = RayVobFar(slot, n, n, 16, 30000, v); }
    CHECK(slot[0].transparency == 0);                                      // now it is solid
    CHECK(far_ == 2);                                                      // mid and edge; not twice what the game draws
    const VobInstance &a = slot[1].world[14] < slot[2].world[14] ? slot[1] : slot[2], &b = &a == &slot[1] ? slot[2] : slot[1];
    printf("  at %.0f gone %.2f, at %.0f gone %.2f; ambient %08X, light %.3f %.3f %.3f\n", a.world[14], a.transparency, b.world[14], b.transparency, a.ambient, a.lights[0].color[0], a.lights[0].color[1], a.lights[0].color[2]);
    CHECK(a.world[14] == 20000 && a.transparency == 0 && b.world[14] == 28000 && b.transparency > 0.4f && b.transparency < 0.7f);
    CHECK((a.flags & VOB_FAR) && !(a.flags & VOB_RAYS_ONLY) && a.key == (uint32_t)(uintptr_t)mid.b && a.meshId == (uint32_t)(uintptr_t)sm.m.proto);
    CHECK((a.ambient >> 16 & 255) == 60 && (a.ambient >> 8 & 255) == 30 && (a.ambient & 255) == 15);   // 0.3 x C8 x the day
    CHECK(a.numLights == 1 && a.lights[0].type == 3 && a.lights[0].dir[1] == -1);
    CHECK(fabsf(a.lights[0].color[0] - 0.544f) < 0.01f && fabsf(a.lights[0].color[1] - 0.272f) < 0.01f);   // 0.885 x (C8 / FF)^2 x the day
    CHECK(RayVobsCommit(slot + 3, 13, v.cam) == 0);                        // nothing of these twice
    memset(mid.b + 0xE4, 0, 4); memset(mid.b + 0xEC, 0, 12);               // the game never drew it, so it has no light yet
    RayVobFar(slot, n, n, 16, 30000, v);
    const VobInstance& un = slot[1].world[14] < slot[2].world[14] ? slot[1] : slot[2];
    CHECK((un.ambient >> 16 & 255) == 50 && un.numLights == 1 && un.lights[0].dir[1] < -0.3f && fabsf(un.lights[0].color[0] - 0.371f) < 0.01f);
    CHECK(RayVobFarBehind(slot + 3, 13, 30000, v) == 2 && (slot[3].flags & VOB_RAYS_ONLY) && (slot[4].flags & VOB_RAYS_ONLY));   // behind and beside
    slot[0] = first;
    CHECK(RayVobFar(slot, n, n, 16, kTreesAsTheGame, v) == 0 && slot[0].transparency == 0.6f);   // as the game does it
    CHECK(RayVobFar(slot, n, n, 2, 30000, v) == 1);                      // no more than there is room for
    RayVobRemoved(kW1, mid.b);
    CHECK(RayVobFar(slot, n, n, 16, 30000, v) == 1);
    RayVobWorldGone(kW1);
    CHECK(RayVobFar(slot, n, n, 16, 30000, v) == 0);
    RayVobsSetClassReader(nullptr);
}
static void PutBox(FakeVobBuf& b, float x, float z, float half) {   // its box in the world: a cube around where it stands
    const float box[6] = {x - half, -half, z - half, x + half, half, z + half};
    memcpy(b.b + 0x7C, box, sizeof(box));
}
static bool FakeClassOrModel(const void* visual, char* name, size_t cap) {
    if (*(const uint8_t*)visual != 0xF2) return FakeClass(visual, name, cap);
    strcpy_s(name, cap, ".?AVzCModel@@");
    return true;
}
// Carts, fences: seen as far as they are more than a few pixels tall, solid until shortly before
static void test_objects_stay_far_away() {
    SentMesh sm;
    PutName(sm.m.proto, "NW_HARBOUR_CART_01.3DS");
    float view[16], proj[16] = {1, 0, 0, 0, 0, 1.7f, 0, 0, 0, 0, 1, 1, 0, 0, -1, 0};
    Ident4(view);
    FakeVobBuf big, little, last, close_, tiny;                  // a radius of 86.6 (half 50) is seen 173 m far
    PutTree(big, sm.m.proto, 0, 28000, 0xFFC8C8C8);    PutBox(big, 0, 28000, 200);
    PutTree(little, sm.m.proto, 0, 20000, 0xFFC8C8C8);  PutBox(little, 0, 20000, 50);
    PutTree(last, sm.m.proto, 0, 16500, 0xFFC8C8C8);   PutBox(last, 0, 16500, 50);
    PutTree(close_, sm.m.proto, 0, 4000, 0xFFC8C8C8);   PutBox(close_, 0, 4000, 200);   // the game leaves it out for a reason of its own
    PutTree(tiny, sm.m.proto, 0, 9000, 0xFFC8C8C8);    PutBox(tiny, 0, 9000, 20);
    RayVobsSetClassReader(FakeClass);
    for (FakeVobBuf* v : {&big, &little, &last, &close_, &tiny}) RayVobAdded(kW1, v->b);
    static VobInstance slot[16];
    const FarView v = {{0, 0, 0}, view, proj, nullptr};
    uint32_t n = 0;
    for (int i = 0; i < 20; ++i) n = RayVobFar(slot, 0, 0, 16, 30000, v);
    CHECK(n == 2);
    const VobInstance &a = slot[0].world[14] < slot[1].world[14] ? slot[0] : slot[1], &b = &a == &slot[0] ? slot[1] : slot[0];
    CHECK(a.key == (uint32_t)(uintptr_t)last.b && a.transparency > 0.5f && a.transparency < 0.9f && (a.flags & VOB_FAR));   // by its own size
    CHECK(b.key == (uint32_t)(uintptr_t)big.b && b.transparency > 0.4f && b.transparency < 0.7f);                          // by the slider
    PutBox(last, 0, 16500, 200);
    for (int i = 0; i < 20; ++i) n = RayVobFar(slot, 0, 0, 1, 30000, v);
    CHECK(n == 1 && slot[0].key == (uint32_t)(uintptr_t)last.b);           // no room for all: the nearer one
    CHECK(RayVobFarBehind(slot, 16, 30000, v) == 0);                       // only trees throw shadows from there
    CHECK(RayVobFar(slot, 0, 0, 16, kTreesAsTheGame, v) == 0);
    memset(slot, 0, sizeof(slot));                                         // one the game has half gone: solid, unless something else makes it see-through
    memcpy(slot[0].world, view, 64); slot[0].world[14] = 7000; slot[0].key = (uint32_t)(uintptr_t)big.b; slot[0].transparency = 0.6f;
    RayVobFar(slot, 1, 1, 1, 30000, v);
    CHECK(slot[0].transparency == 0 && (slot[0].flags & VOB_FAR));
    slot[0].transparency = 0.6f; slot[0].flags = 0;
    const uint32_t alphaOn = 1 | 4; const float half = 0.5f;
    memcpy(big.b + g2::Vob_Flags, &alphaOn, 4); memcpy(big.b + 0xCC, &half, 4);
    RayVobFar(slot, 1, 1, 1, 30000, v);
    CHECK(slot[0].transparency == 0.6f);
    CHECK(RayVobFar(slot, 0, 0, 16, 30000, v) == 1 && slot[0].key == (uint32_t)(uintptr_t)last.b);   // nor is it shown see-through where the game ends it
    // what the game does not draw at 50 m either dissolves until there; one with a shorter distance of its own takes over where that ends
    auto at = [&](float z) { PutVobTrafo(last, 0, 0, z); PutBox(last, 0, z, 200); uint32_t k = 0; for (int i = 0; i < 20; ++i) k = RayVobFar(slot, 0, 0, 16, 30000, v); return k; };
    CHECK(at(6100) == 1 && slot[0].transparency == 0);
    CHECK(at(5200) == 1 && slot[0].transparency > 0.7f && slot[0].transparency < 0.9f);
    CHECK(at(4900) == 0);
    const float share = 0.5f;
    memcpy(last.b + 0xD0, &share, 4);
    CHECK(at(3700) == 1 && slot[0].transparency == 0);
    CHECK(at(2900) == 0);
    // the hand-over: what the game draws is not added, and what is added does not come again for the rays
    CHECK(at(7000) == 1 && RayVobsCommit(slot + 1, 15, v.cam) == 2);   // close_ and tiny; the others are too far
    float obj[16]; Ident4(obj);
    VobFrameReset(); VobFrameSetView(view);
    VobDraw d = DrawOf(&last, sm.m.proto, obj, view);
    d.world[14] = 7000;
    VobFrameNote(d); VobFrameEndFrame();
    CHECK(VobFrameCommit(slot, 16) == 1);
    CHECK(RayVobFar(slot, 1, 1, 16, 30000, v) == 0);
    VobFrameReset();
    RayVobWorldGone(kW1);
    RayVobsSetClassReader(nullptr);
}
// A room's furniture seen through its window: the game lists it only while the room's door is in view
static void test_objects_of_unseen_rooms_are_drawn() {
    SentMesh sm;
    PutName(sm.m.proto, "NW_CITY_TABLE_01.3DS");
    float view[16], proj[16] = {1, 0, 0, 0, 0, 1.7f, 0, 0, 0, 0, 1, 1, 0, 0, -1, 0}, obj[16];
    Ident4(view); Ident4(obj);
    FakeVobBuf table, cup, last, behind, hidden;
    PutTree(table, sm.m.proto, 0, 600, 0xFFC8C8C8);    PutBox(table, 0, 600, 80);
    PutTree(cup, sm.m.proto, 100, 700, 0xFFC8C8C8);    PutBox(cup, 100, 700, 5);
    PutTree(last, sm.m.proto, 0, 4700, 0xFFC8C8C8);    PutBox(last, 0, 4700, 5);      // small: goes where the game would end it
    PutTree(behind, sm.m.proto, 0, -900, 0xFFC8C8C8);  PutBox(behind, 0, -900, 80);
    PutTree(hidden, sm.m.proto, 0, 500, 0xFFC8C8C8);   PutBox(hidden, 0, 500, 80);
    memset(hidden.b + g2::Vob_Flags, 0, 4);
    RayVobsSetClassReader(FakeClass);
    for (FakeVobBuf* v : {&table, &cup, &last, &behind, &hidden}) RayVobAdded(kW1, v->b);
    VobFrameReset();
    static VobInstance slot[16];
    FarView v = {{0, 0, 0}, view, proj, nullptr};
    v.rooms = true;
    auto of = [&](const FakeVobBuf& b, uint32_t n) { for (uint32_t i = 0; i < n; ++i) if (slot[i].key == (uint32_t)(uintptr_t)b.b) return (const VobInstance*)&slot[i]; return (const VobInstance*)nullptr; };
    for (float reach : {30000.0f, kTreesAsTheGame, 0.0f}) {                              // 0: under water
        uint32_t n = 0;
        for (int i = 0; i < 20; ++i) n = RayVobFar(slot, 0, 0, 16, reach, v);
        CHECK(n == 3 && of(table, n) && of(cup, n) && of(last, n));
        if (n == 3) CHECK(of(table, n)->transparency == 0 && of(cup, n)->transparency == 0 && of(last, n)->transparency > 0.3f && of(last, n)->transparency < 0.9f);
        CHECK(RayVobsCommit(slot + n, 16 - n, v.cam) == 1);                             // the one behind, for its shadow
    }
    VobFrameSetView(view);
    VobDraw d = DrawOf(&table, sm.m.proto, obj, view);                                   // the game draws it: not twice
    d.world[14] = 600;
    VobFrameNote(d); VobFrameEndFrame();
    CHECK(VobFrameCommit(slot, 16) == 1);
    CHECK(RayVobFar(slot, 1, 1, 16, 30000, v) == 2);
    v.rooms = false;
    VobFrameReset();
    for (int i = 0; i < 20; ++i) CHECK(RayVobFar(slot, 0, 0, 16, 30000, v) == 0);
    RayVobWorldGone(kW1);
    RayVobsSetClassReader(nullptr);
}
// Its mesh is there, its picture not yet: rather later than white
static void test_far_objects_wait_for_their_textures() {
    SentMesh sm(false);
    PutName(sm.m.proto, "NW_HARBOUR_CART_01.3DS");
    float view[16], proj[16] = {1, 0, 0, 0, 0, 1.7f, 0, 0, 0, 0, 1, 1, 0, 0, -1, 0};
    Ident4(view);
    FakeVobBuf cart;
    PutTree(cart, sm.m.proto, 0, 12000, 0xFFC8C8C8); PutBox(cart, 0, 12000, 200);
    RayVobsSetClassReader(FakeClass);
    RayVobAdded(kW1, cart.b);
    static VobInstance slot[4];
    const FarView v = {{0, 0, 0}, view, proj, nullptr};
    uint32_t n = 0;
    for (int i = 0; i < 20; ++i) n = RayVobFar(slot, 0, 0, 4, 30000, v);
    CHECK(MeshFeedRequest(sm.m.proto) != 0 && !MeshFeedTexturesSent(sm.m.proto) && n == 0);
    RayVobWorldGone(kW1);
    RayVobsSetClassReader(nullptr);
}
// Chests and doors: their rigid parts, each where its node is
static void test_jointed_objects_stay_far_away() {
    SentMesh sm;
    FakeRtti pmRtti{".?AVzCProgMeshProto@@"};
    const uint32_t vt = pmRtti.vt();
    memcpy(sm.m.proto, &vt, 4);
    alignas(4) static uint8_t model[0x200], node[2][0x100];
    memset(model, 0, sizeof(model)); memset(node, 0, sizeof(node));
    void* nodes[2] = {node[0], node[1]};
    FakeVobBuf chest;
    PutTree(chest, model, 1000, 15000, 0xFFC8C8C8); PutBox(chest, 1000, 15000, 200);
    const float lid[16] = {0, 0, 1, 0, 0, 1, 0, 100, -1, 0, 0, 30, 0, 0, 0, 1}, base[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    memcpy(node[0] + 0x0C, base, 64); memcpy(node[1] + 0x0C, lid, 64);
    for (auto& k : node) FakePolyWorld::put<void*>(k, 0x08, sm.m.proto);
    FakePolyWorld::put<void*>(node[1], 0x00, node[0]);
    FakePolyWorld::put<void*>(model, 0x60, chest.b);
    FakePolyWorld::put<void*>(model, 0x70, nodes); FakePolyWorld::put<int>(model, 0x78, 2);
    FakePolyWorld::put<float>(model, 0x12C, 1.0f);
    model[0] = 0xF2;
    RayVobsSetClassReader(FakeClassOrModel);
    RayVobAdded(kW1, chest.b);
    float view[16], proj[16] = {1, 0, 0, 0, 0, 1.7f, 0, 0, 0, 0, 1, 1, 0, 0, -1, 0};
    Ident4(view);
    static VobInstance slot[8];
    const FarView v = {{0, 0, 0}, view, proj, nullptr};
    uint32_t n = 0;
    for (int i = 0; i < 20; ++i) n = RayVobFar(slot, 0, 0, 8, 30000, v);
    CHECK(n == 2);
    if (n == 2) {
        const VobInstance& l = slot[0].world[13] > slot[1].world[13] ? slot[0] : slot[1];
        CHECK(l.world[12] == 1000 && l.world[13] == 100 && l.world[14] == 15030);
        CHECK(l.world[2] == -1 && l.world[8] == 1 && l.world[5] == 1);     // turned as the node is
        CHECK(slot[0].key != slot[1].key && l.meshId == (uint32_t)(uintptr_t)sm.m.proto && (l.flags & VOB_FAR) && l.numLights == 1);
    }
    CHECK(RayVobFar(slot, 0, 0, 1, 30000, v) == 0);                        // a chest without its lid is worse than none
    ModelMeshSet set = {};                                                 // the game draws it: not twice
    float world[16], pose[24] = {};
    CHECK(ReadVobWorld(chest.b, world));
    ModelFrameReset(); ModelFrameEnable(true); ModelFrameSetView(view);
    CHECK(ModelFrameRecord(model, set, world, pose, 2, 0, 1));
    ModelFrameEndFrame(1000);
    CHECK(RayVobFar(slot, 0, 0, 8, 30000, v) == 0);
    ModelFrameEndFrame(1016);
    CHECK(RayVobFar(slot, 0, 0, 8, 30000, v) == 2);
    ModelFrameReset();
    PutVisual(chest, sm.m.proto);                                          // it becomes something else, and then another chest of one part
    for (int i = 0; i < 20; ++i) n = RayVobFar(slot, 0, 0, 8, 30000, v);
    CHECK(n == 1);
    FakePolyWorld::put<void*>(node[1], 0x08, nullptr);
    PutVisual(chest, model);
    for (int i = 0; i < 20; ++i) n = RayVobFar(slot, 0, 0, 8, 30000, v);
    CHECK(n == 1 && slot[0].key == (uint32_t)(uintptr_t)chest.b + 1);
    FakeHead head;                                                         // one with a part that changes its shape is left to the game, whether that part was sent or not
    FakePolyWorld::put<void*>(node[1], 0x08, head.obj);
    PutVisual(chest, sm.m.proto);
    for (int i = 0; i < 20; ++i) RayVobFar(slot, 0, 0, 8, 30000, v);
    PutVisual(chest, model);
    for (int i = 0; i < 20; ++i) n = RayVobFar(slot, 0, 0, 8, 30000, v);
    CHECK(n == 0);
    RayVobWorldGone(kW1);
    RayVobsSetClassReader(nullptr);
}
// A creature the game leaves out because it is far away: with this frame's pose, dissolving at the end of its reach
static int g_farRead;
static bool FakeModelFar(const void* model, ModelFar* o) {
    ++g_farRead;
    o->model = model; o->set = OneSkin(77); o->nodes = NodeMats(2, 5);
    At(o->world, 1000, 0, 6000);
    o->fatness = 0; o->scale = 1;
    return true;
}
static void test_creatures_stay_far_away() {
    ModelFrameFresh();
    alignas(4) static uint8_t model[0x200];
    memset(model, 0, sizeof(model)); model[0] = 0xF2;
    FakeVobBuf wolf;
    PutTree(wolf, model, 1000, 6000, 0xFFC8C8C8); PutBox(wolf, 1000, 6000, 60);
    FakePolyWorld::put<uint32_t>(wolf.b, 0, (uint32_t)g2::oCNpc_vtable);
    RayVobsSetClassReader(FakeClassOrModel); RayVobsSetModelReader(FakeModelFar);
    RayVobAdded(kW1, wolf.b);
    float view[16], proj[16] = {1, 0, 0, 0, 0, 1.7f, 0, 0, 0, 0, 1, 1, 0, 0, -1, 0};
    Ident4(view);
    static VobInstance slot[8];
    FarView v = {{0, 0, 0}, view, proj, nullptr};
    ModelSlot s;
    auto frame = [&](float reach) { CHECK(RayVobFar(slot, 0, 0, 8, 30000, v) == 0); const uint32_t n = RayVobCreatures(reach, v); CHECK(s.Commit() == n); ModelFrameEndFrame(0); return n; };
    auto settle = [&](float reach) { uint32_t n = 0; for (int i = 0; i < 4; ++i) n = frame(reach); return n; };
    CHECK(settle(4500) == 0);                                  // farther than it can be
    CHECK(settle(10000) == 1);
    CHECK((s.inst[0].flags & MODEL_DRAWN) && s.inst[0].skin[0] == 77 && s.inst[0].gone == 0 && s.inst[0].numLights == 1 && s.inst[0].ambient);
    CHECK(s.inst[0].nodeCount == 2 && s.inst[0].world[14] == 6000 && s.nodes[3] == 5);
    FakePolyWorld ground;                                      // lit as what it stands on: the game keeps its light only while it draws it
    FakePolyWorld::put<void*>(wolf.b, g2::Vob_GroundPoly, ground.poly[0]);
    CHECK(settle(10000) == 1 && (s.inst[0].ambient & 255) == 53 && s.inst[0].numLights == 1);
    FakePolyWorld::put<void*>(wolf.b, g2::Vob_GroundPoly, ground.poly[1]);   // a room's floor: no sun
    CHECK(settle(10000) == 1 && (s.inst[0].ambient & 255) == 54 && s.inst[0].numLights == 0);
    FakePolyWorld::put<void*>(wolf.b, g2::Vob_GroundPoly, nullptr);
    CHECK(settle(6500) == 1 && s.inst[0].gone > 0.3f && s.inst[0].gone < 0.9f);
    CHECK(settle(0) == 0);
    PutTree(wolf, model, 1000, -6000, 0xFFC8C8C8);             // behind
    CHECK(settle(10000) == 0);
    PutTree(wolf, model, 1000, 6000, 0xFFC8C8C8);
    const uint32_t hidden = 0; uint32_t was;
    memcpy(&was, wolf.b + g2::Vob_Flags, 4); memcpy(wolf.b + g2::Vob_Flags, &hidden, 4);
    CHECK(settle(10000) == 0);
    memcpy(wolf.b + g2::Vob_Flags, &was, 4);
    PutTree(wolf, model, 100, 1300, 0xFFC8C8C8);               // where the game's view is short, in mist, it stops here already
    CHECK(settle(10000) == 1);
    PutTree(wolf, model, 100, 900, 0xFFC8C8C8);                // near: the game has a reason
    CHECK(settle(10000) == 0);
    v.rooms = true;                                            // that reason is a room whose door is not in view
    CHECK(settle(10000) == 1);
    v.hero = wolf.b;                                           // or it is the player, seen through whose eyes one looks
    CHECK(settle(10000) == 0);
    v.rooms = false; v.hero = nullptr;
    PutTree(wolf, model, 1000, 6000, 0xFFC8C8C8);
    float w[16]; At(w, 1000, 0, 6000);
    CHECK(settle(10000) == 1);
    const auto pose = NodeMats(2, 9);                          // the game draws it: its own, and not twice
    CHECK(ModelFrameRecord(model, OneSkin(78), w, pose.data(), 2, 0, 1));
    ModelFrameEndFrame(0);
    CHECK(RayVobFar(slot, 0, 0, 8, 30000, v) == 0 && RayVobCreatures(10000, v) == 0);
    CHECK(s.Commit() == 1 && s.inst[0].skin[0] == 78 && s.inst[0].gone == 0);
    ModelFrameEndFrame(16);
    CHECK(frame(10000) == 1 && s.inst[0].skin[0] == 77);       // and from the next frame on it is ours again
    g_farRead = 0;
    CHECK(frame(10000) == 1 && g_farRead == 1);
    ModelFrameSetPoseReader([](const void*, float*, std::vector<float>*) { return false; });   // it has its pose already
    CHECK(frame(10000) == 1);
    ModelFrameFresh();
    static uint8_t who[2];
    for (uint8_t& k : who) {                                   // no room left for the second one's face: nobody without a head
        ModelFar f = {};
        f.model = &k; f.set = OneSkin(5); f.set.morph = 6; f.nodes = NodeMats(2, 0); f.scale = 1;
        At(f.world, 0, 0, 5000);
        f.morph.assign(3 * (kG2MaxMorphVerts * 2 / 3), 0.0f);
        ModelFrameAddFar(std::move(f));
    }
    CHECK(s.Commit() == 1 && s.inst[0].morph == 6);
    ModelFrameReset();
    RayVobWorldGone(kW1);
    RayVobsSetClassReader(nullptr); RayVobsSetModelReader(nullptr);
}
struct FakeFlame {                                          // vob -> effect -> emitter -> texture -> name
    FakeVobBuf vob;
    alignas(4) uint8_t fx[0x60] = {0xF1}, emitter[0x360] = {}, texture[0x30] = {};
    char name[32];
    FakeFlame(const char* n, float x) {
        strcpy_s(name, n);
        const uint32_t e = (uint32_t)(uintptr_t)emitter, t = (uint32_t)(uintptr_t)texture, c = (uint32_t)(uintptr_t)name, len = (uint32_t)strlen(name);
        memcpy(fx + 0x54, &e, 4); memcpy(emitter + 0x318, &t, 4);
        memcpy(texture + 0x10 + 8, &c, 4); memcpy(texture + 0x10 + 12, &len, 4);   // zSTRING: vtable, allocator, ptr, length
        PutVobTrafo(vob, x, 0, 0);
        PutVisual(vob, fx);
    }
};
static void test_flame_without_light_gets_one() {
    const float cam[3] = {};
    RayVobsSetClassReader(FakeClass);
    FakeFlame alone("FIREFLARE_A0.TGA", 1000), lit("FLAME.TGA", 3000), smoke("SMOKE.TGA", 100);
    for (FakeFlame* f : {&alone, &lit, &smoke}) RayVobAdded(kW1, f->vob.b);
    FakeObj lamp(g2::ClassDef_zCVobLight);
    SetLight(lamp, 3100, 400, 0xFFFFFFFFu, 0x2A);
    ProbeOnVobAdded(kW1, lamp.ptr());
    WorldLight flames[8], out[8];
    uint32_t n = 0;
    VobInstance none[1];
    for (int i = 0; i < 20; ++i) { RayVobsCommit(none, 1, cam); n = RayFlames(flames, 8, cam); }
    CHECK(n == 2);
    DynLightsFlames(flames, n);
    CHECK(DynLightsCommit(out, 8, cam) == 2);
    CHECK(out[0].pos[0] == 1000 && out[0].range > 200 && out[0].color[0] > out[0].color[1] && out[0].color[1] > out[0].color[2]);
    CHECK(out[1].pos[0] == 3100 && out[1].range == 400);
    DynLightsFlames(nullptr, 0);
    CHECK(DynLightsCommit(out, 8, cam) == 1);
    RayVobWorldGone(kW1);
    ProbeOnDispose(kW1);
    RayVobsSetClassReader(nullptr);
}
// The game's own fires are pictures named HUMANBURN; their smoke (FIRESMOKE) gives no light. A camp fire (dimension 20 and more) shines
// farther than a torch, and only warm light beside it counts as its own.
static void test_real_fires_shine() {
    const float cam[3] = {};
    RayVobsSetClassReader(FakeClass);
    FakeFlame camp("HUMANBURN.TGA", 1000), torch("HUMANBURN.TGA", 3000), smoke("FIRESMOKE.TGA", 5000), smoke2("SMK_FIRE.TGA", 5500);
    static const char wide[] = "40", narrow[] = "7";
    for (auto s : {std::make_pair(&camp, wide), std::make_pair(&torch, narrow)}) {
        const uint32_t at = (uint32_t)(uintptr_t)s.second, len = (uint32_t)strlen(s.second);
        memcpy(s.first->emitter + 148 + 8, &at, 4); memcpy(s.first->emitter + 148 + 12, &len, 4);
    }
    for (FakeFlame* f : {&camp, &torch, &smoke, &smoke2}) RayVobAdded(kW1, f->vob.b);
    FakeObj blue(g2::ClassDef_zCVobLight), red(g2::ClassDef_zCVobLight);
    SetLight(blue, 1100, 400, 0xFF384154u, 0x2A);
    SetLight(red, 3100, 200, 0xFF603020u, 0x2A);
    ProbeOnVobAdded(kW1, blue.ptr()); ProbeOnVobAdded(kW1, red.ptr());
    WorldLight flames[8], out[8];
    uint32_t n = 0;
    VobInstance none[1];
    for (int i = 0; i < 20; ++i) { RayVobsCommit(none, 1, cam); n = RayFlames(flames, 8, cam); }
    CHECK(n == 2);
    DynLightsFlames(flames, n);
    n = DynLightsCommit(out, 8, cam);
    CHECK(n == 4);
    if (n == 4) {
        CHECK(out[0].pos[0] == 1000 && out[0].range >= 700 && out[0].color[0] > 1);        // the blue light takes nothing from it
        CHECK(out[2].pos[0] == 3000 && out[2].range == 500 && out[2].color[0] > 0.6f && out[2].color[0] < 0.95f);   // the weak red one a little
    }
    DynLightsFlames(nullptr, 0);
    RayVobWorldGone(kW1);
    ProbeOnDispose(kW1);
    RayVobsSetClassReader(nullptr);
}
// A warm light that is carried past a fire takes over little by little
static void test_fire_does_not_switch_off_beside_a_light() {
    const float cam[3] = {};
    FakeObj spell(g2::ClassDef_zCVobLight);
    SetLight(spell, 1000, 1000, 0xFFFFF0E0u, 0x2A);
    ProbeOnVobAdded(kW1, spell.ptr());
    const WorldLight fire = {{1000, 0, 0}, 800, {1.3f, 0.8f, 0.4f}, 7};
    float was = -1, most = 0, first = -1, last = 0;
    for (int d = 0; d <= 400; d += 10) {
        SetLight(spell, 1000.0f + d, 1000, 0xFFFFF0E0u, 0x2A);
        DynLightsFlames(&fire, 1);
        WorldLight out[4];
        const uint32_t n = DynLightsCommit(out, 4, cam);
        float now = 0;
        for (uint32_t i = 0; i < n; ++i) if (out[i].id == 7) now = out[i].color[0];
        if (was >= 0) most = fmaxf(most, fabsf(now - was)); else first = now;
        was = last = now;
    }
    CHECK(first == 0 && last > 1.29f && most < 0.2f);
    DynLightsFlames(nullptr, 0);
    ProbeOnDispose(kW1);
}
static void test_flame_fades_with_distance() {
    const float cam[3] = {};
    RayVobsSetClassReader(FakeClass);
    FakeFlame edge("FIRE.TGA", 9900), mid("FIRE.TGA", 8300), near0("FIRE.TGA", 5000);
    for (FakeFlame* f : {&edge, &mid, &near0}) RayVobAdded(kW1, f->vob.b);
    VobInstance none[1];
    WorldLight l[8];
    uint32_t n = 0;
    for (int i = 0; i < 20; ++i) { RayVobsCommit(none, 1, cam); n = RayFlames(l, 8, cam); }
    CHECK(n == 3 && l[0].pos[0] == 5000 && l[0].color[0] == 1);           // the nearest first
    CHECK(l[1].color[0] > 0.3f && l[1].color[0] < 0.7f && l[2].color[0] < 0.02f);
    n = RayFlames(l, 2, cam);                        // too many: the last one taken is on its way out
    CHECK(n == 2 && l[0].color[0] == 1 && l[1].pos[0] == 8300 && l[1].color[0] < 0.5f);
    RayVobWorldGone(kW1);
    RayVobsSetClassReader(nullptr);
}
static void test_vegetation_stream_switch() {
    SentMesh sm;
    float view[16];
    TestView(view);
    FakeVobBuf vob;
    PutVobTrafo(vob, 100, 0, 50);
    VobFrameReset();
    VobFrameEnableVegetation(false);                         // [Vegetation] Source=stream
    VobFrameSetView(view);
    VobFrameNote(IdentityDrawOf(&vob, sm.m.proto, 1, 0.5f));
    VobFrameEndFrame();
    VobInstance slot[4];
    CHECK(VobFrameCommit(slot, 4) == 0);
}

static void test_instance_world_matrix_from_draw() {
    SentMesh sm;
    float view[16], obj[16];
    TestView(view);
    Ident4(obj); obj[12] = 100; obj[13] = 5;                 // object at (100, 5, 0)
    FakeVobBuf vob;
    VobFrameReset();
    VobFrameSetView(view);
    VobDraw d = DrawOf(&vob, sm.m.proto, obj, view);
    d.numLights = 2;
    const float lp[3] = {5, 6, 7}, ld[3] = {1, 0, 0};
    d.lights[0].type = VOBLIGHT_POINT; d.lights[0].range = 200; Xform(lp, 1, view, d.lights[0].pos);
    d.lights[1].type = VOBLIGHT_DIRECTIONAL; Xform(ld, 0, view, d.lights[1].dir);
    VobFrameNote(d);
    VobFrameEndFrame();
    VobInstance slot[2];
    CHECK(VobFrameCommit(slot, 2) == 1);
    for (int i = 0; i < 16; ++i) CHECK(Close(slot[0].world[i], obj[i]));
    CHECK(slot[0].numLights == 2);
    CHECK(Close(slot[0].lights[0].pos[0], 5) && Close(slot[0].lights[0].pos[1], 6) && Close(slot[0].lights[0].pos[2], 7));
    CHECK(Close(slot[0].lights[0].range, 200));
    CHECK(Close(slot[0].lights[1].dir[0], 1) && Close(slot[0].lights[1].dir[1], 0) && Close(slot[0].lights[1].dir[2], 0));
}

// Session 1C-1: the engine draws some meshes (wind-animated trees) with vertices it transformed itself and WORLD =
// identity; WORLD x inverse(view) then put the mesh at the camera. Such draws stay on the stream.
static void test_pretransformed_draw_not_instanced() {
    SentMesh sm;
    float view[16], ident[16];
    TestView(view);
    Ident4(ident);
    FakeVobBuf vob;
    VobFrameReset();
    VobFrameSetView(view);
    VobDraw d = DrawOf(&vob, sm.m.proto, ident, view);
    memcpy(d.world, ident, sizeof(d.world));                 // the draw's WORLD is identity
    VobFrameNote(d);
    VobFrameEndFrame();
    VobInstance slot[2];
    CHECK(VobFrameCommit(slot, 2) == 0);
    CHECK(!VobFrameCovered(&vob, sm.m.proto, sm.tex()));
}

// Session 1C-2: inventory and chest previews render item meshes outside the world pass, with WORLD = item -> preview
// camera; instanced, they appeared in the world right behind the player. Only world-pass draws are instanced.
static void test_inventory_preview_not_instanced() {
    SentMesh sm;
    float view[16], obj[16];
    TestView(view);
    Ident4(obj); obj[12] = 100; obj[13] = 20; obj[14] = 300;
    FakeVobBuf vob;
    VobFrameReset();
    VobFrameSetView(view);
    VobDraw d = DrawOf(&vob, sm.m.proto, obj, view);
    d.worldPass = false;
    VobFrameNote(d);
    VobFrameEndFrame();
    VobInstance slot[2];
    CHECK(VobFrameCommit(slot, 2) == 0);
    CHECK(!VobFrameCovered(&vob, sm.m.proto, sm.tex()));
}

static void test_instance_overflow_falls_back() {
    SentMesh sm;
    float view[16], obj[16];
    TestView(view);
    Ident4(obj);
    FakeVobBuf vobs[3];
    VobFrameReset();
    VobFrameSetView(view);
    for (FakeVobBuf& v : vobs) VobFrameNote(DrawOf(&v, sm.m.proto, obj, view));
    VobFrameEndFrame();
    VobInstance slot[2];
    CHECK(VobFrameCommit(slot, 2) == UINT32_MAX);
    for (FakeVobBuf& v : vobs) CHECK(!VobFrameCovered(&v, sm.m.proto, sm.tex()));   // the stream keeps every vob
}

static void test_instances_only_for_current_world_meshes() {
    SentMesh sm;
    float view[16], obj[16];
    TestView(view);
    Ident4(obj);
    FakeVobBuf vob;
    VobFrameReset();
    VobFrameSetView(view);
    VobFrameNote(DrawOf(&vob, sm.m.proto, obj, view));
    VobFrameEndFrame();
    MeshFeedReset(10);                                       // a new world between the frame and its commit
    VobInstance slot[2];
    CHECK(VobFrameCommit(slot, 2) == 0);
    CHECK(!VobFrameCovered(&vob, sm.m.proto, sm.tex()));
    VobFrameSetView(view);
    VobFrameNote(DrawOf(&vob, sm.m.proto, obj, view));       // mesh not in the new world's ring yet: no instance
    VobFrameEndFrame();
    CHECK(VobFrameCommit(slot, 2) == 0);
}

static void test_covered_follows_commit() {
    SentMesh sm;
    float view[16], obj[16];
    TestView(view);
    Ident4(obj);
    FakeVobBuf vob, other;
    VobFrameReset();
    VobFrameSetView(view);
    VobFrameNote(DrawOf(&vob, sm.m.proto, obj, view));
    CHECK(!VobFrameCovered(&vob, sm.m.proto, sm.tex()));     // noted, not committed yet
    VobFrameEndFrame();
    VobInstance slot[2];
    CHECK(VobFrameCommit(slot, 2) == 1);
    CHECK(VobFrameCovered(&vob, sm.m.proto, sm.tex()));
    CHECK(!VobFrameCovered(&vob, sm.m.proto, 0x4444));       // a submesh texture g2render does not draw
    CHECK(!VobFrameCovered(&other, sm.m.proto, sm.tex()));   // a vob that was not in the previous frame
    VobFrameUncover();
    CHECK(!VobFrameCovered(&vob, sm.m.proto, sm.tex()));
}

static void test_covered_only_once_texture_delivered() {
    SentMesh sm(false);                      // mesh in the ring, its texture not yet (texture ring was full)
    float view[16], obj[16];
    TestView(view);
    Ident4(obj);
    FakeVobBuf vob;
    VobFrameReset();
    VobFrameSetView(view);
    VobFrameNote(DrawOf(&vob, sm.m.proto, obj, view));
    VobFrameEndFrame();
    VobInstance slot[2];
    CHECK(VobFrameCommit(slot, 2) == 1);
    CHECK(!VobFrameCovered(&vob, sm.m.proto, sm.tex()));          // g2render would draw it white: keep the stream
    CHECK(!VobFrameCoveredSurface(&vob, sm.m.proto, &sm.surf));
    sm.SendTexture();
    CHECK(VobFrameCovered(&vob, sm.m.proto, sm.tex()));
    CHECK(VobFrameCoveredSurface(&vob, sm.m.proto, &sm.surf));
}

static void test_mesh_resent_when_visual_changes() {
    SentMesh sm;
    CHECK(MeshFeedRequest(sm.m.proto) != 0);
    static float other[4][3] = {{0, 0, 0}, {50, 0, 0}, {50, 50, 0}, {0, 50, 0}};
    const uint32_t p = (uint32_t)(uintptr_t)other;           // the address now holds another mesh
    memcpy(sm.m.proto + pm::Proto_Positions, &p, 4);
    CHECK(MeshFeedRequest(sm.m.proto) == 0);                 // queued again
    MeshFeedFlushTo(sm.ring.data());
    CHECK(MeshFeedRequest(sm.m.proto) != 0);
    CHECK(RingRecords(sm.ring.data()).size() == 2);
}

// Phase 2: the settings screen
static std::string FileText(const std::wstring& path) {
    std::string s;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) { char b[4096]; for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) s.append(b, n); fclose(f); }
    return s;
}
static const std::wstring& TestIni() { static std::wstring p = std::wstring(ModuleDir()) + L"gothic_d3d12.ini"; return p; }
struct IniFile {   // the test's own ini beside the test program, gone afterwards
    explicit IniFile(const char* text) { FILE* f = _wfopen(TestIni().c_str(), L"wb"); if (f) { fputs(text, f); fclose(f); } }
    ~IniFile() { DeleteFileW(TestIni().c_str()); }
};
static void Press(DWORD k) { SettingsScreenKey(k, 0x80); SettingsScreenKey(k, 0); }

static void test_every_setting_is_in_the_readme() {
    const std::string readme = FileText(std::wstring(ModuleDir()) + L"..\\README.md");
    CHECK(readme.size() > 1000);
    for (int i = 0; i < SettingCount(); ++i) {
        const Setting& s = SettingAt(i);
        bool found = false;                          // a table row with both `[Section]` and `Key`
        for (size_t at = 0; at < readme.size() && !found;) {
            const size_t end = readme.find('\n', at) == std::string::npos ? readme.size() : readme.find('\n', at);
            const std::string line = readme.substr(at, end - at);
            found = line.size() && line[0] == '|' && line.find("[" + std::string(s.section) + "]") != std::string::npos && line.find(s.key) != std::string::npos;
            at = end + 1;
        }
        if (!found) printf("  not in the README: [%s] %s\n", s.section, s.key);
        CHECK(found);
    }
}
static void test_settings_read_and_step() {
    IniFile ini("[Graphics]\r\nMode=enhanced\r\n[Clutter]\r\nRadius=150\r\n[Upscale]\r\nMode=nonsense\r\nQuality=balanced\r\n");
    SettingsLoad({true, true});
    const int dist = SettingFind("Clutter", "Radius"), mode = SettingFind("Upscale", "Mode"), q = SettingFind("Upscale", "Quality");
    CHECK(!strcmp(SettingText(dist), "150 m"));
    CHECK(!strcmp(SettingValue(mode), "auto"));      // not one of the choices: the default
    CHECK(!strcmp(SettingText(q), "Balanced"));
    for (int i = 0; i < 40; ++i) SettingStep(dist, 1);
    CHECK(!strcmp(SettingValue(dist), "200"));       // a slider stops at its end
    CHECK(SettingPosition(dist) == 1);
    SettingSetPosition(dist, 0.5f);
    CHECK(!strcmp(SettingValue(dist), "110") || !strcmp(SettingValue(dist), "100"));
    SettingStep(q, 1); SettingStep(q, 1); SettingStep(q, 1);
    CHECK(!strcmp(SettingValue(q), "native"));       // a choice goes round
    SettingStep(q, -1);
    CHECK(!strcmp(SettingValue(q), "ultra"));
    SettingSet(SettingFind("Clutter", "Enable"), "0");
    CHECK(SettingBlocked(dist) != nullptr);
}
// Phase 4A: the graphics mode. A g2render that has said what the card can do:
static ControlBlock g_modeBlock;
static uint8_t g_modePacket[sizeof(FramePacket)];
static bool ModeAlive() { return true; }
static ControlBlock* ModeControl() { return &g_modeBlock; }
static FramePacket* ModePacket() { return (FramePacket*)g_modePacket; }
static void ModeSend() {}
static bool ModeWait(DWORD) { return false; }
static const WorldLinkOps kModeOps = {ModeAlive, ModeControl, ModePacket, ModeSend, ModeWait};
struct ModeLink {
    explicit ModeLink(uint32_t abilities) { g_modeBlock = {}; g_modeBlock.upscalers = abilities; WorldFrameInstall(&kModeOps, 20); }
    ~ModeLink() { WorldFrameSetVanilla(false); WorldFrameInstall(nullptr, 0); }
};
constexpr uint32_t kKnown = 32, kCanTrace = 16;
static int Row(const char* section, const char* key) { const int i = SettingFind(section, key); CHECK(i >= 0); return i < 0 ? 0 : i; }

static void test_graphics_mode_row() {
    IniFile ini("[Upscale]\r\nMode=dlss\r\n");
    ModeLink link(kKnown | kCanTrace);
    SettingsLoad({true, true});
    const int m = Row("Graphics", "Mode");
    CHECK(m == 0 && !strcmp(SettingText(m), "RTX") && !SettingNote(m) && !SettingBlocked(m));
    CHECK(SettingsMode() == GraphicsMode::Rtx && WorldFrameRayQuality() == RAYS_MEDIUM && !WorldFrameVanilla());
    SettingStep(m, 1);
    CHECK(!strcmp(SettingText(m), "Vanilla") && SettingsMode() == GraphicsMode::Vanilla && WorldFrameVanilla());
    SettingStep(m, 1);
    CHECK(!strcmp(SettingText(m), "Enhanced") && SettingsMode() == GraphicsMode::Enhanced && !WorldFrameVanilla() && WorldFrameRayQuality() == RAYS_OFF);
    CHECK(SettingsSave() && FileText(TestIni()).find("[Graphics]\r\nMode=enhanced\r\n") != std::string::npos);
    CHECK(SettingFind("RayTracing", "Enable") < 0);
}
static void test_old_ray_tracing_key_means_enhanced() {
    ModeLink link(kKnown | kCanTrace);
    {
        IniFile ini("[RayTracing]\r\nEnable=0\r\n");
        SettingsLoad({true, true});
        CHECK(SettingsMode() == GraphicsMode::Enhanced);
        CHECK(!SettingsSave());                      // the file is the player's
        SettingSet(Row("Graphics", "Mode"), "rtx");
        SettingsSave();
        SettingsLoad({true, true});
        CHECK(SettingsMode() == GraphicsMode::Rtx);  // the new key wins
    }
    IniFile ini("[Graphics]\r\nMode=pretty\r\n");
    SettingsLoad({true, true});
    CHECK(SettingsMode() == GraphicsMode::Rtx);
}
static void test_rtx_takes_the_players_values() {
    IniFile ini("[Graphics]\r\nMode=rtx\r\n[Clutter]\r\nDensity=20\r\nRadius=200\r\n[Effects]\r\nGlow=0.5\r\n[Wind]\r\nAmplitude=3\r\n[Look]\r\nTonemap=off\r\n[Water]\r\nSource=stream\r\n");
    ModeLink link(kKnown | kCanTrace);
    SettingsLoad({true, true});
    CHECK(SettingsMode() == GraphicsMode::Rtx);
    CHECK(WorldFrameClutter() == 20 && WorldFrameClutterRadius() == 200 && WorldFrameGlow() == 0.5f && WorldFrameTreeWind() == 3 && !WorldFrameFilmic() && !WorldFrameWater());
    SettingSet(Row("Water", "Source"), "engine");
    CHECK(WorldFrameWater());
    for (int i = 0; i < SettingCount(); ++i) CHECK(!SettingBlocked(i) || i == Row("Upscale", "Quality") || i == Row("Upscale", "Model") || !strcmp(SettingAt(i).section, "Gameplay"));   // no upscaler here
    SettingStep(Row("Clutter", "Density"), -1);
    CHECK(WorldFrameClutter() == 19);
    SettingSet(Row("Clutter", "Enable"), "0");
    CHECK(WorldFrameClutter() == 0 && SettingBlocked(Row("Clutter", "Density")));
    SettingSet(Row("Graphics", "Mode"), "enhanced");
    CHECK(WorldFrameClutter() == 0 && WorldFrameGlow() == 0.5f);
}
static void test_original_water_ends_the_far_view() {   // the game's water ends where its own view does
    IniFile ini("[Graphics]\r\nMode=rtx\r\n[Creatures]\r\nDistance=100\r\n");
    ModeLink link(kKnown | kCanTrace);
    float insert = 4500, remove = 5000;
    CreatureRangeInit(&insert, &remove);
    SettingsLoad({true, true});
    const int water = Row("Water", "Source"), trees = Row("Vegetation", "Distance"), creatures = Row("Creatures", "Distance");
    CHECK(insert == 10000 && !SettingBlocked(trees) && !SettingBlocked(creatures) && !SettingBlocked(water));
    SettingSet(water, "stream");
    CHECK(!WorldFrameWater() && insert == 4500);     // nobody acts out there unseen
    CHECK(SettingBlocked(trees) && strstr(SettingBlocked(trees), "water") && SettingBlocked(creatures) && strstr(SettingBlocked(creatures), "water"));
    SettingSet(water, "engine");
    CHECK(insert == 10000 && !SettingBlocked(trees) && !SettingBlocked(creatures) && !strcmp(SettingValue(creatures), "100"));
    SettingSetPosition(trees, 0);                    // 75 m: beyond it nobody would be seen
    CHECK(insert == 7500 && SettingNote(creatures) && strstr(SettingNote(creatures), "Tree Distance"));
    SettingSetPosition(trees, 1);
    CHECK(insert == 10000 && !SettingNote(creatures));
    SettingsLoad({true, true, true, false});         // the game draws objects or characters
    CHECK(insert == 4500 && SettingBlocked(trees) && SettingBlocked(creatures) && !SettingBlocked(water));
    SettingsLoad({true, true, false, true});
    CHECK(insert == 4500 && SettingBlocked(trees) && SettingBlocked(Row("Effects", "Glow")));
    SettingsLoad({true, false});
    CHECK(insert == 4500 && SettingBlocked(trees) && strstr(SettingBlocked(trees), "sky") && SettingBlocked(creatures));
    CreatureRangeInit(nullptr, nullptr);
}
namespace loot {   // a body as the game's functions see it
struct Body { int human, dead, down; void* armor; };
std::vector<void*> shown;
int asked = 0, bread = 0;
Body* Of(void* n) { return (Body*)n; }
void __fastcall Create(void*, void*) { ++asked; shown.push_back(&bread); }
int __fastcall Human(void* n, void*) { return Of(n)->human; }
int __fastcall Dead(void* n, void*) { return Of(n)->dead; }
int __fastcall Down(void* n, void*) { return Of(n)->down; }
void* __fastcall Armor(void* n, void*) { return Of(n)->armor; }
void* __fastcall Insert(void*, void*, void* item) { shown.push_back(item); return item; }
const LootEngine kGame = {Create, Human, Dead, Down, Armor, Insert};
size_t Open(Body* b) {
    alignas(4) uint8_t list[0xA4] = {};
    *(Body**)(list + kLootListOwner) = b;
    shown.clear(); asked = 0;
    LootCreateList(kGame, list);
    CHECK(asked == 1 && shown.size() >= 1 && shown[0] == &bread);   // the game's own list always comes first
    return shown.size();
}
}  // namespace loot
static void test_worn_armor_can_be_looted() {
    int armor = 0;
    loot::Body dead = {1, 1, 0, &armor}, down = {1, 0, 1, &armor}, bare = {1, 1, 0, nullptr}, orc = {0, 1, 0, &armor}, up = {1, 0, 0, &armor};
    LootArmorEnable(true);
    CHECK(loot::Open(&dead) == 2 && loot::shown[1] == &armor);
    CHECK(loot::Open(&down) == 2 && loot::shown[1] == &armor);
    CHECK(loot::Open(&bare) == 1);
    CHECK(loot::Open(&orc) == 1);
    CHECK(loot::Open(&up) == 1);          // nobody is undressed on their feet
    CHECK(loot::Open(nullptr) == 1);
    LootArmorEnable(false);
    CHECK(loot::Open(&dead) == 1);
    LootArmorEnable(true);
}
namespace pots {   // a pot on its tripod over logs, turned a quarter round, as at Khorinis; what else is there
PotThing Thing(PotRole role, float x, float y, float z, bool on = true) {
    static uint8_t vobs[64]; static int n = 0;
    PotThing t = {&vobs[n++ % 64], role, {0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, x, y, z, 1}, on};
    return t;
}
std::vector<std::pair<void*, bool>> set;
std::vector<std::array<float, 3>> kindled;
const PotEngine kGame = {[](const PotThing& t, bool on) { set.push_back({t.vob, on}); }, [](void*, const float at[3]) { kindled.push_back({at[0], at[1], at[2]}); }};
void Use(const std::vector<PotThing>& all) {
    std::vector<Pot> found;
    PotsFind(all, &found);
    set.clear(); kindled.clear();
    if (!found.empty()) PotSwitch(found[0], all, kGame);
}
bool Was(const PotThing& t, bool on) { return std::count(set.begin(), set.end(), std::make_pair(t.vob, on)) == 1; }
}  // namespace pots
static void test_pot_knows_its_hearth_and_fire() {
    using namespace pots;
    std::vector<Pot> p;
    std::vector<PotThing> all = {Thing(PotRole::HangingPot, 1000, 500, 0), Thing(PotRole::Hearth, 1010, 350, 5)};
    PotsFind(all, &p);
    CHECK(p.size() == 1 && p[0].logs && !p[0].burns && p[0].broth[1] > 440 && p[0].broth[1] < 470 && p[0].hearth[1] == 350 && p[0].radius > 25);
    all.push_back(Thing(PotRole::Flame, 1000, 340, 10));
    PotsFind(all, &p);
    CHECK(p.size() == 1 && p[0].burns);
    all.back().on = false;
    PotsFind(all, &p);
    CHECK(p.size() == 1 && !p[0].burns);
    all.back() = Thing(PotRole::Flame, 1000, 340, 300);          // another fire, 3 m away
    PotsFind(all, &p);
    CHECK(p.size() == 1 && !p[0].burns);
    all.back() = Thing(PotRole::Flame, 1000, 700, 0);            // a lamp above it
    PotsFind(all, &p);
    CHECK(p.size() == 1 && !p[0].burns);
    all = {Thing(PotRole::HangingPot, 0, 0, 0)};                 // over bare ground
    PotsFind(all, &p);
    CHECK(p.size() == 1 && !p[0].logs && !p[0].burns);
    all = {Thing(PotRole::StandingPot, 0, 0, 0), Thing(PotRole::Hearth, 65, 0, 0), Thing(PotRole::MobFire, 65, 0, 0)};   // its middle is 71 cm before its place: here towards x
    PotsFind(all, &p);
    CHECK(p.size() == 1 && p[0].burns && fabsf(p[0].broth[0] - 71) < 2 && fabsf(p[0].broth[2]) < 2 && p[0].broth[1] > 60);
}
static void test_pot_in_reach_is_taken() {
    using namespace pots;
    std::vector<Pot> p;
    std::vector<PotThing> all = {Thing(PotRole::HangingPot, 0, 190, 0), Thing(PotRole::Hearth, 0, 20, 0), Thing(PotRole::HangingPot, 0, 190, 600)};
    PotsFind(all, &p);
    CHECK(p.size() == 2);
    auto at = [&](float x, float z, float az, float y = 90) { const WindowHand h = {{x, y, z}, {0, 0, az}, true}; return PotAtHand(p, h); };
    CHECK(at(0, -150, 1) && at(0, -150, 1)->vob == all[0].vob);
    CHECK(!at(0, -150, -1));                                     // their back to it
    CHECK(!at(0, -400, 1));
    CHECK(!at(0, -150, 1, 600));                                 // a floor above
    CHECK(!at(0, 450, 1));                                       // nothing to burn under that one
}
static void test_using_a_pot_switches_its_fire() {
    using namespace pots;
    PotThing pot = Thing(PotRole::HangingPot, 0, 190, 0), hearth = Thing(PotRole::Hearth, 0, 20, 0), flame = Thing(PotRole::Flame, 5, 15, 0), smoke = Thing(PotRole::Effect, 0, 100, 0),
             light = Thing(PotRole::Light, 40, 60, 0), glow = Thing(PotRole::Glow, 60, 70, 0), sound = Thing(PotRole::Sound, 0, 200, 0),
             lamp = Thing(PotRole::Light, 160, 190, 0), other = Thing(PotRole::Flame, 0, 15, 400), high = Thing(PotRole::Glow, 100, 380, 0);
    std::vector<PotThing> all = {pot, hearth, flame, smoke, light, glow, sound, lamp, other, high};
    Use(all);
    CHECK(set.size() == 5 && kindled.empty());
    for (const PotThing& t : {flame, smoke, light, glow, sound}) CHECK(Was(t, false));
    for (PotThing& t : all) t.on = t.vob == lamp.vob || t.vob == other.vob || t.vob == high.vob;
    Use(all);                                                    // the same ones again, and no second fire
    CHECK(set.size() == 5 && kindled.empty());
    for (const PotThing& t : {flame, smoke, light, glow, sound}) CHECK(Was(t, true));
    const PotThing candle = Thing(PotRole::Flame, 150, 60, 150), its = Thing(PotRole::Glow, 145, 70, 140);
    all = {pot, hearth, flame, light, glow, candle, its};        // a candle beside it, with a glow of its own
    Use(all);
    CHECK(set.size() == 3 && Was(glow, false) && !Was(its, false));
    all = {pot, hearth, lamp};                                   // there never was one
    Use(all);
    CHECK(set.empty() && kindled.size() == 1 && kindled[0][0] == 0 && kindled[0][1] > -20 && kindled[0][1] < 20);
    PotThing mob = Thing(PotRole::MobFire, 0, 20, 0);            // the game's own hearth: it takes its flames with it, so it comes last, and lights itself
    all = {pot, hearth, mob, flame};
    Use(all);
    CHECK(set.size() == 2 && set.back().first == mob.vob && !set.back().second);
    all = {pot, hearth, mob};
    all[2].on = false;
    Use(all);
    CHECK(Was(mob, true) && kindled.empty());
    all = {pot};
    Use(all);
    CHECK(set.empty() && kindled.empty());                       // bare ground
}
// After loading a save the game has every light at its full range again, whether its fire burns or not
static void test_light_of_a_dead_fire_stays_out() {
    using namespace pots;
    PotThing flame = Thing(PotRole::Flame, 5, 15, 0);
    const PotThing pot = Thing(PotRole::HangingPot, 0, 190, 0), hearth = Thing(PotRole::Hearth, 0, 20, 0), light = Thing(PotRole::Light, 40, 60, 0), glow = Thing(PotRole::Glow, 60, 70, 0),
                   sound = Thing(PotRole::Sound, 0, 200, 0), candle = Thing(PotRole::Flame, 150, 60, 150), its = Thing(PotRole::Glow, 145, 70, 140);
    auto keep = [&](const std::vector<PotThing>& all) { std::vector<Pot> p; PotsFind(all, &p); set.clear(); kindled.clear(); PotsKeepDark(p, all, kGame); };
    keep({pot, hearth, flame, light, glow, sound, candle, its});
    CHECK(set.empty());                                          // it burns
    flame.on = false;
    keep({pot, hearth, flame, light, glow, sound, candle, its});
    CHECK(set.size() == 2 && Was(light, false) && Was(glow, false) && kindled.empty());
    PotThing out = light;
    out.on = false;
    keep({pot, hearth, flame, out});
    CHECK(set.empty());
    keep({pot, hearth, light, glow});                            // no fire was ever there: the light is something else's
    CHECK(set.empty());
}
static void test_broth_steams_while_it_burns() {
    using namespace pots;
    std::vector<uint8_t> slot((size_t)G2EffectSlotBytes());
    std::vector<Pot> p;
    std::vector<PotThing> all = {Thing(PotRole::HangingPot, 0, 190, 0), Thing(PotRole::Hearth, 0, 20, 0), Thing(PotRole::Flame, 0, 15, 0)};
    const float view[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 300, 1};
    auto most = [&](uint32_t* draws) {                           // the strongest puff
        uint32_t verts = 6, a = 0;
        *draws = SteamPut(slot.data(), 1, &verts, view, 100);
        const EffectVertex* v = (const EffectVertex*)(slot.data() + kG2MaxEffectDraws * sizeof(EffectDraw));
        for (uint32_t i = 6; i < verts; ++i) {
            a = (std::max)(a, v[i].color >> 24);
            CHECK(v[i].pos[1] > 90 && v[i].pos[1] < 400 && fabsf(v[i].pos[0]) < 120 && fabsf(v[i].pos[2]) < 120);
            const int r = v[i].color >> 16 & 255, g = v[i].color >> 8 & 255, b = v[i].color & 255;
            CHECK(g > r && g > b);                               // green, as the broth
        }
        if (*draws) { const EffectDraw& d = ((const EffectDraw*)slot.data())[1]; CHECK(d.first == 6 && d.count == verts - 6 && (d.flags & EFFECT_PUFF) && !d.texId); }
        return a;
    };
    uint32_t n = 0;
    PotsFind(all, &p);
    SteamStep(p, 0);
    CHECK(most(&n) == 0 && n == 0);
    SteamStep(p, 0.5f);
    const uint32_t little = most(&n);
    SteamStep(p, 10);
    const uint32_t full = most(&n);
    CHECK(n == 1 && little > 0 && full > little + 10 && full < 200);
    all[2].on = false;
    PotsFind(all, &p);
    SteamStep(p, 0.5f);
    CHECK(most(&n) < full && n == 1);                            // it does not stop at once
    SteamStep(p, 10);
    CHECK(most(&n) == 0 && n == 0);
    SteamStep({}, 1);
}
static void test_loot_armor_row() {
    int armor = 0;
    loot::Body dead = {1, 1, 0, &armor};
    IniFile ini("[Graphics]\r\nMode=vanilla\r\n");
    ModeLink link(kKnown | kCanTrace);
    SettingsLoad({true, true});
    const int r = Row("Gameplay", "LootArmor");
    CHECK(r >= 0 && !strcmp(SettingValue(r), "1") && loot::Open(&dead) == 2);
    CHECK(SettingBlocked(r) && strstr(SettingBlocked(r), "version"));   // the hook is not in: here there is no game
    SettingSet(r, "0");
    CHECK(loot::Open(&dead) == 1);
    SettingSet(Row("Graphics", "Mode"), "rtx");
    CHECK(loot::Open(&dead) == 1);        // it is not part of a picture
    SettingSet(r, "1");
    CHECK(loot::Open(&dead) == 2);
}
namespace xp {
// Script code as in GOTHIC.DAT: 65 pushes a variable, 64 a number, 9 stores, 21 multiplies into, 75 jumps, 45 does nothing, 60 ends
void Put(std::vector<uint8_t>& c, uint8_t op) { c.push_back(op); }
void Put(std::vector<uint8_t>& c, uint8_t op, uint32_t v) { c.push_back(op); c.insert(c.end(), (uint8_t*)&v, (uint8_t*)(&v + 1)); }
constexpr uint32_t kAt = 7, kParam = 1234;
std::vector<uint8_t> Script() {                   // other code, then the function: takes its argument and ends
    std::vector<uint8_t> c(kAt, 45);
    Put(c, 65, kParam); Put(c, 9); Put(c, 60);
    return c;
}
std::vector<uint8_t> OnDisk(uint32_t n) {         // as tools/xp_patch.py leaves it
    std::vector<uint8_t> c = Script();
    const uint32_t cave = (uint32_t)c.size();
    c[kAt] = 75; memcpy(&c[kAt + 1], &cave, 4); c[kAt + 5] = 45;
    Put(c, 65, kParam); Put(c, 9); Put(c, 64, n); Put(c, 65, kParam); Put(c, 21); Put(c, 75, kAt + 6);
    return c;
}
int Give(const std::vector<uint8_t>& c, int xp) { // what add_xp holds when the function goes on; -1: something else ran
    int value = -1;
    std::vector<int> stack = {xp};
    const uint8_t* p = c.data() + kAt;
    for (int k = 0; k < 40; ++k) {
        const uint8_t op = *p++;
        uint32_t v = 0;
        if (op == 64 || op == 65 || op == 75) { memcpy(&v, p, 4); p += 4; }
        if (op == 64 || op == 65) stack.push_back((int)v);
        else if (op == 75) p = c.data() + (int32_t)v;
        else if (op == 9 || op == 21) {
            if (stack.size() < 2 || stack.back() != (int)kParam) return -1;
            stack.pop_back();
            value = op == 9 ? stack.back() : value * stack.back();
            stack.pop_back();
        } else if (op == 60) return stack.empty() && p == c.data() + kAt + 7 ? value : -1;
        else if (op != 45) return -1;
    }
    return -1;
}
}  // namespace xp
static void test_experience_is_multiplied() {
    uint8_t stub[kXpStub] = {};
    std::vector<uint8_t> c = xp::Script();
    CHECK(xp::Give(c, 30) == 30 && xp::Give(xp::OnDisk(5), 30) == 150);
    CHECK(XpHook(c.data(), c.size(), xp::kAt, xp::kParam, stub, 5) && xp::Give(c, 30) == 150);
    CHECK(XpHook(c.data(), c.size(), xp::kAt, xp::kParam, stub, 10) && xp::Give(c, 30) == 300);   // again, live
    CHECK(XpHook(c.data(), c.size(), xp::kAt, xp::kParam, stub, 1) && xp::Give(c, 30) == 30);
    c = xp::OnDisk(5);                                           // the file's own number does not count any more
    CHECK(XpHook(c.data(), c.size(), xp::kAt, xp::kParam, stub, 3) && xp::Give(c, 30) == 90);
    CHECK(XpHook(c.data(), c.size(), xp::kAt, xp::kParam, stub, 1) && xp::Give(c, 30) == 30);
}
static void test_experience_sees_scripts_loaded_again() {
    uint8_t stub[kXpStub] = {};
    std::vector<uint8_t> c = xp::Script();
    CHECK(!XpHooked(c.data(), c.size(), xp::kAt, stub));
    CHECK(XpHook(c.data(), c.size(), xp::kAt, xp::kParam, stub, 5) && XpHooked(c.data(), c.size(), xp::kAt, stub));
    const std::vector<uint8_t> fresh = xp::OnDisk(5);
    c.resize(fresh.size());
    memcpy(c.data(), fresh.data(), fresh.size());                // the same place and size, but the file's own number again
    CHECK(!XpHooked(c.data(), c.size(), xp::kAt, stub) && !XpHooked(c.data(), 5, xp::kAt, stub));
}
static void test_experience_leaves_other_scripts_alone() {
    uint8_t stub[kXpStub] = {};
    auto refused = [&](std::vector<uint8_t> c, uint32_t at, uint32_t param) {
        const std::vector<uint8_t> was = c;
        return !XpHook(c.data(), c.size(), at, param, stub, 5) && c == was;
    };
    CHECK(refused(xp::Script(), xp::kAt, xp::kParam + 1));       // another parameter
    CHECK(refused(xp::Script(), 0, xp::kParam));
    CHECK(refused(xp::Script(), 9999, xp::kParam) && refused(xp::Script(), (uint32_t)xp::Script().size() - 3, xp::kParam));
    std::vector<uint8_t> mod = xp::OnDisk(5);
    mod[xp::Script().size() + 6] = 65;                           // jumps somewhere, but not to a multiplication
    CHECK(refused(mod, xp::kAt, xp::kParam));
    mod = xp::OnDisk(5);
    const uint32_t away = 0x7FFFFFF0;
    memcpy(&mod[xp::kAt + 1], &away, 4);
    CHECK(refused(mod, xp::kAt, xp::kParam));
}
static void test_experience_row() {
    IniFile ini("[Graphics]\r\nMode=vanilla\r\n");
    ModeLink link(kKnown | kCanTrace);
    SettingsLoad({true, true});
    const int r = Row("Gameplay", "Experience");
    CHECK(r >= 0);
    if (r < 0) return;
    CHECK(!strcmp(SettingValue(r), "5") && SettingBlocked(r) && strstr(SettingBlocked(r), "version"));   // no game here
    SettingSetPosition(r, 0);
    CHECK(!strcmp(SettingValue(r), "1"));
    SettingSetPosition(r, 1);
    CHECK(!strcmp(SettingValue(r), "10"));
    SettingStep(r, -1);
    CHECK(!strcmp(SettingValue(r), "9") && ExperienceTimes() == 9);
    SettingSet(r, "2.7");                                         // by hand in the ini: as the row shows it
    CHECK(!strcmp(SettingText(r), "3x") && ExperienceTimes() == 3);
    SettingSet(r, "99");
    CHECK(ExperienceTimes() == 10);
    SettingSet(r, "5");
}
static void test_high_detail_row() {
    IniFile ini("");
    ModeLink link(kKnown | kCanTrace | 64);          // 64: g2render found a pack
    SettingsLoad({true, true});
    const int d = Row("HighDetail", "Models"), m = Row("Graphics", "Mode");
    CHECK(d == 1 && !strcmp(SettingValue(d), "1") && !SettingBlocked(d) && !SettingNote(d));
    SettingSet(d, "0");
    CHECK(!strcmp(SettingValue(d), "0") && !SettingNote(d));   // the player's own choice in RTX too
    SettingSet(m, "enhanced");
    CHECK(!SettingBlocked(d) && !strcmp(SettingValue(d), "0"));
    SettingSet(m, "vanilla");
    CHECK(SettingBlocked(d) && strstr(SettingBlocked(d), "Vanilla"));
}
static void test_high_detail_without_a_pack() {
    IniFile ini("");
    ModeLink link(0);
    SettingsLoad({true, true});
    const int d = Row("HighDetail", "Models");
    CHECK(!SettingNote(d));                          // not known yet
    g_modeBlock.upscalers = kKnown | kCanTrace;
    CHECK(SettingNote(d) && strstr(SettingNote(d), "build.bat"));
    SettingSet(d, "0");
    CHECK(!SettingNote(d));
}
static void test_vanilla_greys_all_but_vsync() {
    IniFile ini("[Graphics]\r\nMode=vanilla\r\n");
    ModeLink link(0);                                // g2render has no device before its first frame
    SettingsLoad({true, true});
    for (int i = 0; i < SettingCount(); ++i) {
        const bool free = i == Row("Graphics", "Mode") || i == Row("Renderer", "VSync");
        CHECK(free ? !SettingBlocked(i) : SettingBlocked(i) && strstr(SettingBlocked(i), !strcmp(SettingAt(i).section, "Gameplay") ? "version" : "Vanilla"));
        CHECK(!SettingNote(i));
    }
}
static void test_rtx_without_ray_tracing_is_enhanced() {
    IniFile ini("[Wind]\r\nAmplitude=3\r\n");
    ModeLink link(kKnown | 2);
    SettingsLoad({true, true});
    SettingsFrame();
    const int m = Row("Graphics", "Mode"), wind = Row("Wind", "Amplitude"), q = Row("RayTracing", "Quality");
    CHECK(SettingsMode() == GraphicsMode::Enhanced && !strcmp(SettingValue(m), "rtx"));
    CHECK(SettingNote(m) && strstr(SettingNote(m), "ray tracing"));
    CHECK(!SettingBlocked(wind) && !strcmp(SettingValue(wind), "3"));
    CHECK(SettingBlocked(q) && strstr(SettingBlocked(q), "ray tracing"));
    g_modeBlock.upscalers = 0;                       // g2render went away: nothing flips
    SettingsFrame();
    CHECK(SettingsMode() == GraphicsMode::Enhanced);
    SettingsLoad({true, false});                     // the game's own sky
    CHECK(SettingsMode() == GraphicsMode::Enhanced && SettingNote(m) && strstr(SettingNote(m), "sky"));
}
static void test_abilities_not_known_yet() {
    IniFile ini("");
    ModeLink link(0);
    SettingsLoad({true, true});
    SettingsFrame();
    const int m = Row("Graphics", "Mode");
    CHECK(SettingsMode() == GraphicsMode::Rtx && !SettingNote(m));
    g_modeBlock.upscalers = kKnown;
    SettingsFrame();
    CHECK(SettingsMode() == GraphicsMode::Enhanced && WorldFrameRayQuality() == RAYS_OFF && SettingNote(m));
}
static void test_ray_tracing_quality_row() {
    IniFile ini("[Graphics]\r\nMode=enhanced\r\n[RayTracing]\r\nQuality=high\r\n");
    ModeLink link(kKnown | kCanTrace);
    SettingsLoad({true, true});
    const int q = Row("RayTracing", "Quality");
    CHECK(!strcmp(SettingText(q), "High") && WorldFrameRayQuality() == RAYS_OFF);
    CHECK(SettingBlocked(q) && strstr(SettingBlocked(q), "RTX"));
    SettingSet(Row("Graphics", "Mode"), "rtx");
    CHECK(WorldFrameRayQuality() == RAYS_HIGH && !SettingBlocked(q));
    SettingStep(q, 1);
    CHECK(!strcmp(SettingText(q), "Very High") && WorldFrameRayQuality() == RAYS_VERY_HIGH);
    SettingSet(q, "ultra");
    CHECK(!strcmp(SettingText(q), "Ultra") && WorldFrameRayQuality() == RAYS_ULTRA);
    SettingStep(q, 1);
    CHECK(!strcmp(SettingValue(q), "low") && WorldFrameRayQuality() == RAYS_LOW);
}
static void test_people_keep_their_proportions() {   // the user's two pictures of 2026-12-27: 90 x 67.5, then 90 x 50.6 on 16:9
    CHECK(fabsf(CameraTrueFovV(90, 67.5f, 1920, 1080) - 58.7155f) < 0.01f);
    CHECK(fabsf(CameraTrueFovV(90, 50.625f, 1920, 1080) - 58.7155f) < 0.01f);
    CHECK(fabsf(CameraTrueFovV(60, 45, 800, 800) - 60) < 0.01f);
    CHECK(CameraTrueFovV(90, 67.5f, 0, 0) == 67.5f && CameraTrueFovV(0, 5, 1920, 1080) == 5 && CameraTrueFovV(180, 90, 1920, 1080) == 90);
}
// [RayTracing] Full and [Water] Clarity, 2026-12-27
static void test_ray_traced_light_only_and_water_clarity() {
    SettingsHost all = {true, true};
    {
        IniFile ini("[Graphics]\r\nMode=rtx\r\n");
        SettingsLoad(all);
        const int f = Row("RayTracing", "Full"), c = Row("Water", "Clarity"), w = Row("Water", "Source");
        CHECK(WorldFramePureRays() && WorldFrameClarity() == 1.0f && !SettingBlocked(f) && !SettingBlocked(c));
        SettingSet(f, "0"); SettingSet(c, "2.0");
        CHECK(!WorldFramePureRays() && WorldFrameClarity() == 2.0f);
        SettingSet(w, "stream");
        CHECK(SettingBlocked(c));
        SettingSet(w, "engine");
    }
    {
        IniFile ini("[Graphics]\r\nMode=enhanced\r\n[RayTracing]\r\nFull=0\r\n[Water]\r\nClarity=9\r\n");
        SettingsLoad(all);
        CHECK(!WorldFramePureRays() && WorldFrameClarity() == 3.0f);
        CHECK(SettingBlocked(Row("RayTracing", "Full")) && !SettingBlocked(Row("Water", "Clarity")));
    }
    IniFile ini("");
    SettingsLoad(all);
}
static void test_mist_row() {
    IniFile ini("[Graphics]\r\nMode=enhanced\r\n[Air]\r\nMist=0.5\r\n");
    ModeLink link(kKnown | kCanTrace);
    SettingsLoad({true, true});
    CHECK(Row("Floor", "Plants") >= 0);
    const int a = Row("Air", "Mist");
    CHECK(SettingBlocked(a) && strstr(SettingBlocked(a), "RTX") && WorldFrameAir() == 0.5f);
    SettingSet(Row("Graphics", "Mode"), "rtx");
    CHECK(!SettingBlocked(a) && WorldFrameAir() == 0.5f);
    SettingStep(a, 1);
    CHECK(fabsf(WorldFrameAir() - 0.6f) < 0.001f);
    SettingSet(a, "0");
    CHECK(WorldFrameAir() == 0);
}
static void test_changed_setting_is_written_and_nothing_else() {
    IniFile ini("; mine\r\n[Debug]\r\nProbe1E=1\r\n\r\n[Clutter]\r\n; far\r\nRadius=120\r\n");
    SettingsLoad({true, true});
    CHECK(!SettingsSave());                          // nothing changed: the file is left alone
    SettingStep(SettingFind("Clutter", "Radius"), 1);
    CHECK(SettingsSave());
    const std::string t = FileText(TestIni());
    CHECK(t.find("Radius=130\r\n") != std::string::npos);
    CHECK(t.find("; mine\r\n[Debug]\r\nProbe1E=1\r\n") == 0);
    CHECK(t.find("; far\r\n") != std::string::npos);
    CHECK(t.find("[Wind]") == std::string::npos);    // untouched ones are not written
}
static void test_screen_keys_and_mouse() {
    IniFile ini("[Graphics]\r\nMode=enhanced\r\n[Clutter]\r\nRadius=120\r\n");
    SettingsLoad({true, true});
    SettingsScreenKey(0xD0, 0x80);
    CHECK(SettingsScreenRow() == 0);                 // closed: keys do nothing
    Press(kSettingsKey);
    CHECK(SettingsGate().open);
    const int dist = SettingFind("Clutter", "Radius");
    while (SettingsScreenRow() != dist && SettingsScreenRow() < SettingCount() - 1) Press(0xD0);
    Press(0xCD);
    CHECK(!strcmp(SettingValue(dist), "130"));
    Press(0xCB); Press(0xCB);
    CHECK(!strcmp(SettingValue(dist), "110"));
    SettingsScreenMouse(8, 120);                     // the wheel only moves the list (user 2026-12-27)
    CHECK(!strcmp(SettingValue(dist), "110"));
    SettingsScreenMouse(0, (DWORD)-5000); SettingsScreenMouse(4, (DWORD)-5000);   // the pointer to the top left, then onto the row's slider
    SettingsScreenMouse(4, (DWORD)(SettingsScreenRowY(dist) - 60)); SettingsScreenMouse(0, 550 + 338);
    CHECK(SettingsScreenRow() == dist);
    const float was = SettingsScreenRowY(dist);
    SettingsScreenMouse(8, (DWORD)-120);             // over a slider too
    CHECK(!strcmp(SettingValue(dist), "110") && SettingsScreenRowY(dist) < was);
    SettingsScreenMouse(8, 120);
    CHECK(!strcmp(SettingValue(dist), "110") && SettingsScreenRow() == dist);
    SettingsScreenMouse(12, 0x80);
    CHECK(!strcmp(SettingValue(dist), "200"));
    SettingsScreenMouse(0, (DWORD)-2000);            // dragged beyond its start
    CHECK(!strcmp(SettingValue(dist), "10"));
    SettingsScreenMouse(12, 0);
    SettingsScreenMouse(0, 700);
    CHECK(!strcmp(SettingValue(dist), "10"));        // let go
    Press(1);
    CHECK(!SettingsGate().open);
    CHECK(FileText(TestIni()).find("Radius=10\r\n") != std::string::npos);   // closing saves
}
static int g_moved[2];
static void test_all_the_mouse_did_reaches_the_screen() {   // the pointer crept along: the game asks for one record at a time until none is left
    InputGate g;
    g.open = true;
    g_moved[0] = g_moved[1] = 0;
    DWORD left = 30, rec[4];
    auto more = [&]() -> DWORD { if (!left) return 0; const DWORD v[4] = {left & 1 ? 0u : 4u, 5, 0, 0}; memcpy(rec, v, sizeof(v)); --left; return 1; };
    auto sink = [](DWORD offset, DWORD data) { if (offset == 0 || offset == 4) g_moved[offset / 4] += (int)data; };
    CHECK(GateRead(g, true, rec, 16, more(), 1, sink, more) == 0);
    CHECK(left == 0 && g_moved[0] == 75 && g_moved[1] == 75);
    g.button[0] = true; left = 3;                    // held as far as the game knows: it is told of its release
    CHECK(GateRead(g, true, rec, 16, more(), 1, sink, more) == 1 && rec[0] == kFirstButton && rec[1] == 0);
    g.open = false; left = 3;                        // closed: the game reads for itself
    CHECK(GateRead(g, true, rec, 16, more(), 1, sink, more) == 1 && left == 2);
    CHECK(GateLost(10, 45) == 35 && GateLost(-10, -45) == -35 && GateLost(0, 7) == 7);
    CHECK(GateLost(10, 10) == 0 && GateLost(10, 0) == 0 && GateLost(10, -4) == 0 && GateLost(45, 10) == 0);
}
static void test_screen_scrolls() {
    IniFile ini("[Graphics]\r\nMode=enhanced\r\n");
    SettingsLoad({true, true});
    Press(kSettingsKey);
    const int n = SettingCount(), page = SettingsScreenRows();
    CHECK(page < n);
    const float top = SettingsScreenRowY(0), last = top + (page - 1) * (SettingsScreenRowY(1) - SettingsScreenRowY(0));
    CHECK(last + 22 <= 972 - 86);                    // three lines of help fit above the last line of the panel
    while (SettingsScreenRow() > 0) Press(0xC8);
    auto seen = [&](int r) { return SettingsScreenRowY(r) > top - 1 && SettingsScreenRowY(r) < last + 1; };
    CHECK(seen(0) && !seen(n - 1));
    for (int i = 1; i < n; ++i) { Press(0xD0); CHECK(SettingsScreenRow() == i && seen(i)); }
    CHECK(!seen(0));
    Press(0xD0);
    CHECK(SettingsScreenRow() == 0 && seen(0));      // round to the top
    Press(0xC8);
    CHECK(SettingsScreenRow() == n - 1 && seen(n - 1));
    Press(0xC9);
    CHECK(SettingsScreenRow() == n - 1 - page || SettingsScreenRow() == 0);   // page up
    CHECK(seen(SettingsScreenRow()));
    while (SettingsScreenRow() > 0) Press(0xC8);
    const std::string before = FileText(TestIni());
    SettingsScreenMouse(0, (DWORD)-5000); SettingsScreenMouse(4, (DWORD)-5000);
    SettingsScreenMouse(0, 200); SettingsScreenMouse(4, 200);                 // over the names: the wheel moves the list
    SettingsScreenMouse(8, (DWORD)-120);
    CHECK(!seen(0) && seen(SettingsScreenRow()));
    for (int i = 0; i < 9; ++i) SettingsScreenMouse(8, (DWORD)-120);
    CHECK(seen(n - 1) && seen(n - page));            // stops at the end
    for (int i = 0; i < 30; ++i) SettingsScreenMouse(8, 120);
    CHECK(seen(0));
    SettingsScreenMouse(0, 5000); SettingsScreenMouse(0, (DWORD)-42); SettingsScreenMouse(12, 0x80);   // the bar at the right
    SettingsScreenMouse(4, 2000);
    CHECK(seen(n - 1) && seen(SettingsScreenRow()));
    SettingsScreenMouse(4, (DWORD)-2000);
    CHECK(seen(0));
    SettingsScreenMouse(12, 0);
    Press(1);
    CHECK(FileText(TestIni()) == before);            // moving the list changes nothing
}
static void test_tree_distance() {
    IniFile ini("[Graphics]\r\nMode=rtx\r\n[Vegetation]\r\nDistance=900\r\n");
    SettingsLoad({true, true});
    const int t = SettingFind("Vegetation", "Distance");
    CHECK(t >= 0);
    if (t < 0) return;
    CHECK(!strcmp(SettingText(t), "500 m") && WorldFrameTreeDistance() == 50000);
    CHECK(!SettingBlocked(t));                       // the player's own in RTX too
    SettingSetPosition(t, 0);
    CHECK(!strcmp(SettingText(t), "75 m") && WorldFrameTreeDistance() == kTreesAsTheGame);
    SettingStep(t, 1);
    CHECK(!strcmp(SettingValue(t), "100"));
    SettingSet(SettingFind("Graphics", "Mode"), "vanilla");
    CHECK(WorldFrameTreeDistance() == 0 && SettingBlocked(t));
}
static void test_creature_distance() {
    float insert = 4500, remove = 5000;
    CreatureRangeInit(&insert, &remove);
    {
        IniFile ini("[Graphics]\r\nMode=rtx\r\n");
        SettingsLoad({true, true});
        CHECK(insert == 4500 && remove == 5000);     // off unless the player asks for it
    }
    IniFile ini("[Graphics]\r\nMode=rtx\r\n[Creatures]\r\nDistance=300\r\n");
    SettingsLoad({true, true});
    const int t = SettingFind("Creatures", "Distance");
    CHECK(t >= 0);
    if (t < 0) return;
    CHECK(!strcmp(SettingText(t), "100 m") && insert == 10000 && remove == 10500);   // none comes and goes at the edge
    SettingSet(SettingFind("Graphics", "Mode"), "vanilla");
    CHECK(insert == 4500 && remove == 5000);
    SettingSet(SettingFind("Graphics", "Mode"), "rtx");
    CHECK(insert == 10000 && remove == 10500);
    SettingSetPosition(t, 0);
    CHECK(!strcmp(SettingText(t), "45 m") && insert == 4500 && remove == 5000);
    insert = 8000; remove = 9000;                    // the game's own console
    CreatureRangeSet(6000);
    CHECK(insert == 8000 && remove == 9000);         // never nearer than the game wants
    CreatureRangeSet(10000);
    CHECK(insert == 10000 && remove == 11000);
    CreatureRangeSet(0);
    CHECK(insert == 8000 && remove == 9000);
    CreatureRangeSet(10000);
    insert = 7000; remove = 7500;                    // the console while ours are in place: those count from now on
    CreatureRangeSet(0);
    CHECK(insert == 7000 && remove == 7500);
    insert = 4500; remove = 5000;
    {
        IniFile there("[Graphics]\r\nMode=rtx\r\n[Creatures]\r\nDistance=100\r\n");
        SettingsLoad({false, false});                // without g2render nobody would see them
        CHECK(insert == 4500 && remove == 5000);
        SettingsLoad({true, true});
        CHECK(insert == 10000);
        CreatureRangeSet(0);
    }
    insert = -3; remove = 1e20f;                     // not the two distances: hands off
    CreatureRangeSet(10000);
    CHECK(insert == -3 && remove == 1e20f);
    CreatureRangeInit(nullptr, nullptr);
    CreatureRangeSet(10000);
}
static void test_wild_numbers_in_the_ini_are_limited() {
    IniFile ini("[Clutter]\r\nRadius=1e35\r\n[Look]\r\nExposure=-4\r\n[Wind]\r\nAmplitude=nan\r\n");
    SettingsLoad({true, true});
    CHECK(!strcmp(SettingText(SettingFind("Clutter", "Radius")), "200 m"));
    CHECK(!strcmp(SettingValue(SettingFind("Look", "Exposure")), "0.50"));
    CHECK(!strcmp(SettingText(SettingFind("Wind", "Amplitude")), "1.0"));
    CHECK(!SettingsSave());                          // the file is the player's: only what is changed on the screen goes in
}
static void test_failed_save_is_tried_again() {
    IniFile ini("[Clutter]\r\nRadius=120\r\n");
    SettingsLoad({true, true});
    HANDLE f = CreateFileW(TestIni().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);   // another program has it
    SettingStep(SettingFind("Clutter", "Radius"), 1);
    SettingsSave();
    CloseHandle(f);
    SettingsSave();
    CHECK(FileText(TestIni()).find("Radius=130\r\n") != std::string::npos);
}
static void test_f10_does_not_open_the_window_menu() {   // Windows stops the window's thread in its menu mode on F10
    MSG m;
    PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);
    SettingsScreenKeepF10();
    for (UINT msg : {WM_SYSKEYDOWN, WM_SYSKEYUP}) {
        PostThreadMessageW(GetCurrentThreadId(), msg, VK_F10, 0);
        CHECK(PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE) && m.message == WM_NULL);
    }
    PostThreadMessageW(GetCurrentThreadId(), WM_SYSKEYDOWN, VK_F4, 0);
    CHECK(PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE) && m.message == WM_SYSKEYDOWN);
}
struct Rec { DWORD ofs, data, time, seq; };
static std::vector<Rec> g_sunk;
static void Sink(DWORD o, DWORD d) { g_sunk.push_back({o, d, 0, 0}); }
static void test_open_screen_keeps_input_from_the_game() {
    InputGate g;
    Rec r[8] = {{0x11, 0x80, 1, 1}, {kSettingsKey, 0x80, 2, 2}, {kSettingsKey, 0, 3, 3}};
    g_sunk.clear();
    CHECK(GateRecords(g, false, r, sizeof(Rec), 3, 8, Sink) == 1);   // F10 is never the game's
    CHECK(r[0].ofs == 0x11 && g_sunk.size() == 2);
    g.open = true;
    r[0] = {0x20, 0x80, 4, 4};
    CHECK(GateRecords(g, false, r, sizeof(Rec), 1, 8, Sink) == 1);   // the held W is let go, the new D not seen
    CHECK(r[0].ofs == 0x11 && r[0].data == 0);
    CHECK(GateRecords(g, false, r, sizeof(Rec), 0, 8, Sink) == 0);   // once
    r[0] = {0x20, 0, 5, 5}; r[1] = {0x11, 0, 6, 6};
    CHECK(GateRecords(g, false, r, sizeof(Rec), 2, 8, Sink) == 0);
    InputGate m;
    r[0] = {12, 0x80, 7, 7}; r[1] = {0, 5, 8, 8};
    CHECK(GateRecords(m, true, r, sizeof(Rec), 2, 8, Sink) == 2);
    m.open = true;
    r[0] = {0, 5, 9, 9}; r[1] = {12, 0, 9, 9};
    CHECK(GateRecords(m, true, r, sizeof(Rec), 2, 8, Sink) == 1);    // its own release, not a second one
    CHECK(r[0].ofs == 12 && r[0].data == 0);
}
static void test_no_key_is_stuck_after_the_screen_closes() {
    InputGate g;
    Rec r[4] = {};
    g.open = true;
    r[0] = {0x11, 0x80, 1, 1};
    CHECK(GateRecords(g, false, r, sizeof(Rec), 1, 4, Sink) == 0);
    g.open = false;
    r[0] = {0x11, 0, 2, 2};                          // pressed inside, let go outside: a release the game never misses
    CHECK(GateRecords(g, false, r, sizeof(Rec), 1, 4, Sink) == 1 && r[0].data == 0);
    r[0] = {0x11, 0x80, 3, 3};
    CHECK(GateRecords(g, false, r, sizeof(Rec), 1, 4, Sink) == 1 && r[0].data == 0x80);
    g.open = true;
    CHECK(GateRecords(g, false, r, sizeof(Rec), 0, 0, Sink) == 0);   // no room: with the next read
    CHECK(GateRecords(g, false, r, sizeof(Rec), 0, 4, Sink) == 1);
}
static void test_menu_art_from_an_archive() {
    const std::wstring dir = std::wstring(ModuleDir()) + L"menuart\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    CreateDirectoryW((dir + L"Data").c_str(), nullptr);
    auto archive = [&](const wchar_t* file, uint32_t time, uint16_t colour) {
        std::vector<uint8_t> tex(36 + 16);
        const uint32_t h[9] = {0x5845545A, 0, 12, 4, 4, 1, 4, 4, 0};   // "ZTEX", DXT3, 4x4
        memcpy(tex.data(), h, 36);
        memset(&tex[36], 0x8F, 8);                                      // alpha: 15 and 8 in turn
        memcpy(&tex[44], &colour, 2);
        std::vector<uint8_t> v(296 + 80);
        memcpy(&v[256], "PSVDSC_V2.00\n\r\n\r", 16);
        const uint32_t head[6] = {1, 1, time, (uint32_t)tex.size(), 296, 80};
        memcpy(&v[272], head, 24);
        memset(&v[296], ' ', 64);
        memcpy(&v[296], "PIC-C.TEX", 9);
        const uint32_t e[4] = {376, (uint32_t)tex.size(), 0, 0};
        memcpy(&v[360], e, 16);
        v.insert(v.end(), tex.begin(), tex.end());
        if (FILE* f = _wfopen((dir + L"Data\\" + file).c_str(), L"wb")) { fwrite(v.data(), 1, v.size(), f); fclose(f); }
    };
    archive(L"a.vdf", 200, 0xF800);
    archive(L"b.vdf", 100, 0x001F);
    MenuPicture p;
    CHECK(LoadMenuPicture(dir.c_str(), "PIC", &p));
    CHECK(p.w == 4 && p.h == 4 && p.argb.size() == 16);
    if (p.argb.size() == 16) CHECK(p.argb[0] == 0xFFFF0000 && p.argb[1] == 0x88FF0000);   // the newer archive's red
    CHECK(!LoadMenuPicture(dir.c_str(), "OTHER", &p));
    DeleteFileW((dir + L"Data\\a.vdf").c_str()); DeleteFileW((dir + L"Data\\b.vdf").c_str());
    RemoveDirectoryW((dir + L"Data").c_str()); RemoveDirectoryW(dir.c_str());
}
int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    RUN(test_every_setting_is_in_the_readme);
    RUN(test_settings_read_and_step);
    RUN(test_people_keep_their_proportions);
    RUN(test_ray_traced_light_only_and_water_clarity);
    RUN(test_mist_row);
    RUN(test_ray_tracing_quality_row);
    RUN(test_graphics_mode_row);
    RUN(test_old_ray_tracing_key_means_enhanced);
    RUN(test_rtx_takes_the_players_values);
    RUN(test_original_water_ends_the_far_view);
    RUN(test_worn_armor_can_be_looted);
    RUN(test_loot_armor_row);
    RUN(test_pot_knows_its_hearth_and_fire);
    RUN(test_pot_in_reach_is_taken);
    RUN(test_using_a_pot_switches_its_fire);
    RUN(test_light_of_a_dead_fire_stays_out);
    RUN(test_broth_steams_while_it_burns);
    RUN(test_experience_is_multiplied);
    RUN(test_experience_leaves_other_scripts_alone);
    RUN(test_experience_sees_scripts_loaded_again);
    RUN(test_experience_row);
    RUN(test_high_detail_row);
    RUN(test_high_detail_without_a_pack);
    RUN(test_vanilla_greys_all_but_vsync);
    RUN(test_rtx_without_ray_tracing_is_enhanced);
    RUN(test_abilities_not_known_yet);
    RUN(test_changed_setting_is_written_and_nothing_else);
    RUN(test_screen_keys_and_mouse);
    RUN(test_screen_scrolls);
    RUN(test_all_the_mouse_did_reaches_the_screen);
    RUN(test_tree_distance);
    RUN(test_creature_distance);
    RUN(test_wild_numbers_in_the_ini_are_limited);
    RUN(test_failed_save_is_tried_again);
    RUN(test_f10_does_not_open_the_window_menu);
    RUN(test_open_screen_keeps_input_from_the_game);
    RUN(test_no_key_is_stuck_after_the_screen_closes);
    RUN(test_menu_art_from_an_archive);
    // first: ProbeSampleNow (later tests) reads the real camera global, which in this exe holds whatever is there,
    // and may fault the camera item 3 times (disabled) depending on memory layout
    RUN(test_model_header_reads_fake_model);
    RUN(test_faded_vob_left_to_stream);
    RUN(test_census_groups_draws_by_signature);
    RUN(test_vob_wind_reads_fake_vob);
    RUN(test_identity_draw_becomes_wind_instance);
    RUN(test_identity_draw_without_vob_world_left_to_stream);
    RUN(test_vegetation_stream_switch);
    RUN(test_material_water_info_reads_fake_material);
    RUN(test_camera_without_vob_is_not_a_fault);
    RUN(test_identify_checksum);
    RUN(test_paths_from_module_dir);
    RUN(test_unsupported_checksum_passthrough);
    RUN(test_forwarding_resolves_all_exports);
    RUN(test_missing_exports_fail_cleanly);
    RUN(test_profile_line_averages_per_frame);
    RUN(test_code_return_candidates_keep_only_the_range);
    RUN(test_camera_trace_reads_camera_vob);
    RUN(test_camera_trace_keeps_last_samples);
    RUN(test_input_keyboard_state_lists_held_keys);
    RUN(test_input_keyboard_events_track_down_up);
    RUN(test_input_mouse_state_sums_deltas);
    RUN(test_input_mouse_events_sum_deltas);
    RUN(test_input_ignores_null_buffers);
    RUN(test_camera_trace_records_hero_and_input);
    RUN(test_hero_dump_writes_hero_bytes);
    RUN(test_cam_smooth_removes_step_bob);
    RUN(test_cam_smooth_catches_up);
    RUN(test_cam_smooth_snaps);
    RUN(test_cam_smooth_no_jolt_when_lagging);
    RUN(test_cam_smooth_holds_when_no_time_passed);
    RUN(test_cam_set_pitch_keeps_right_and_position);
    RUN(test_smooth_height_is_even_on_a_slope_at_40_fps);
    RUN(test_camera_smooth_restores_the_vob);
    RUN(test_cam_smooth_recovers_from_nan);
    RUN(test_camera_smooth_leaves_a_nan_camera_alone);
    RUN(test_camera_smooth_usable_with_the_engine_probe);
    RUN(test_camera_yaw_correction_for_one_render);
    RUN(test_camera_view_swap_nests);
    RUN(test_camera_view_swapped_only_during_activate);
    RUN(test_camera_diagonal_offset_for_one_render);
    RUN(test_camera_stays_in_the_head);
    RUN(test_camera_mode_is_first_person);
    RUN(test_camera_flight_is_not_held_in_the_head);
    RUN(test_camera_diagonal_offset_never_reaches_the_game_camera);
    RUN(test_camera_smooth_only_in_the_hero_world);
    RUN(test_key_binding_parses_gothic_ini_codes);
    RUN(test_diagonal_target_offsets);
    RUN(test_diagonal_turns_hero_and_keeps_camera_on_aim);
    RUN(test_diagonal_turn_is_smooth);
    RUN(test_diagonal_off_with_weapon_or_standing);
    RUN(test_diagonal_ignores_bad_frames);
    RUN(test_diagonal_camera_holds_still_when_diagonal_starts);
    RUN(test_diagonal_camera_follows_mouse_pitch_while_held);
    RUN(test_diagonal_camera_ignores_the_swing_with_a_touched_mouse);
    RUN(test_diagonal_camera_ignores_the_swing_after_a_long_look);
    RUN(test_diagonal_camera_stays_back_when_the_hero_is_slowed);
    RUN(test_diagonal_camera_turns_by_no_frame_after_the_release);
    RUN(test_even_run);
    RUN(test_even_run_finds_the_animation);
    RUN(test_camera_distance_is_steady_while_running);
    RUN(test_camera_distance_gives_way);
    RUN(test_diagonal_camera_does_not_bob_on_a_slope);
    RUN(test_diagonal_camera_softens_bumpy_ground);
    RUN(test_diagonal_camera_does_not_dive_at_a_ledge);
    RUN(test_diagonal_camera_eases_back_after_diagonal);
    RUN(test_diagonal_camera_holds_until_game_camera_settles);
    RUN(test_diagonal_camera_comes_in_at_walls);
    RUN(test_diagonal_camera_stops_at_walls_it_tests_itself);
    RUN(test_diagonal_camera_follows_slopes);
    RUN(test_diagonal_camera_cut_drops_the_hold);
    RUN(test_diagonal_no_camera_offset_when_strafing_alone);
    RUN(test_diagonal_camera_outputs_finite_on_bad_frames);
    RUN(test_strafe_hidden_from_the_first_read);
    RUN(test_strafe_filter_forgets_keys_after_focus_loss);
    RUN(test_input_forgets_held_keys);
    RUN(test_diagonal_starts_fresh_for_a_new_hero);
    RUN(test_strafe_filter_hides_and_restores_key);
    RUN(test_strafe_filter_passes_taps);
    RUN(test_strafe_filter_waits_for_room);
    RUN(test_yaw_rotation_helpers);
    RUN(test_hang_report_timing);
    RUN(test_hang_stack_copy_stays_in_the_stack_region);
    RUN(test_crash_log_records_access_violation);
    RUN(test_trace_counts_vtable_calls);
    RUN(test_hook_local_function);
    RUN(test_hook_rejects_mismatched_prologue);
    RUN(test_hook_set_is_all_or_nothing);
    RUN(test_vob_bookkeeping_only_on_main_thread);
    RUN(test_classdef_read_without_calling);
    RUN(test_vob_set_tracks_add_remove);
    RUN(test_vob_sets_are_per_world);
    RUN(test_sampling_queries_memory_map_rarely);   // before the bad-pointer test disables "vobs"
    RUN(test_world_cleared_on_dispose);
    RUN(test_probe_survives_bad_pointer);
    RUN(test_moving_lights_are_committed_fresh_and_fade_with_distance);
    RUN(test_lights_without_room_leave_smoothly);
    RUN(test_static_lights_are_sent_for_ray_tracing);
    RUN(test_light_strength_is_continuous_over_distance);
    RUN(test_light_fields_decode);
    RUN(test_execute_only_page_not_readable);
    RUN(test_reentrant_init_does_not_deadlock);
    RUN(test_unsupported_exe_forces_gog);
    RUN(test_mode_gog_forwards_create);
    RUN(test_draw_phase_counts);
    RUN(test_drop_modes);
    RUN(test_world_poly_reads_fake_polygon);
    RUN(test_world_dump_writes_file);
    RUN(test_quad_becomes_two_triangles);
    RUN(test_materials_grouped);
    RUN(test_tree_part_by_name);
    RUN(test_trees_grouped_from_level_mesh);
    RUN(test_level_mesh_trees_extracted);
    RUN(test_sky_state_from_controller);
    RUN(test_sky_state_tells_snow_from_rain);
    RUN(test_sky_clock_is_fine_grained);
    RUN(test_sky_state_rejects_bad_controllers);
    RUN(test_autotest_script_parsed);
    RUN(test_clutter_material_flag_from_names);
    RUN(test_blended_and_portal_polys_skipped);
    RUN(test_doorways_are_known);
    RUN(test_alpha_func_read_as_one_byte);
    RUN(test_sunless_material_keeps_constant_light);
    RUN(test_only_water_materials_extracted);
    RUN(test_waterfalls_are_water_too);
    RUN(test_water_surface_known_once_published);
    RUN(test_water_bodies_split_by_connectivity);
    RUN(test_water_region_tied_to_world_seq);
    RUN(test_blob_too_small_fails_cleanly);
    RUN(test_world_change_replaces_blob);
    RUN(test_texture_refill_resends);
    RUN(test_texture_unlock_same_pixels_not_resent);
    RUN(test_texture_ring_full_defers);
    RUN(test_texture_feed_reports_unsent);
    RUN(test_texture_feed_asks_for_unloaded_textures);
    RUN(test_texture_request_kept_until_loaded);
    RUN(test_view_from_camera_vob);
    RUN(test_light_learner_tracks_min_and_rises_slowly);
    RUN(test_light_unseen_levels_follow_the_sky);
    RUN(test_light_scale_ignores_outlier_samples);
    RUN(test_lightmapped_uses_static_light);
    RUN(test_light_learner_fills_gaps);
    RUN(test_light_samples_match_world_positions);
    RUN(test_light_ignores_positions_shared_by_different_levels);
    RUN(test_light_dump_writes_stream_and_feature_values);
    RUN(test_light_dump_notes_draws_with_world_vertex_count);
    RUN(test_failed_extraction_unpublishes_previous_world);
    RUN(test_level_is_sent_again_without_reading_it);
    RUN(test_failed_extraction_forgets_old_textures);
    RUN(test_water_textures_tracked_at_publish);
    RUN(test_visual_marker_nests);
    RUN(test_progmesh_reads_fake_mesh);
    RUN(test_vtable_rtti_name);
    RUN(test_mesh_record_from_fake_progmesh);
    RUN(test_skin_mesh_from_fake_softskin);
    RUN(test_skin_weights_over_four_renormalised);
    RUN(test_skin_normals_follow_solved_bind);
    RUN(test_ensure_sends_each_mesh_once);
    RUN(test_morph_base_from_fake_morph_mesh);
    RUN(test_ensure_finds_the_head);
    RUN(test_ensure_collects_extra_morphs);
    RUN(test_morph_positions_only_when_layout_matches_sent_mesh);
    RUN(test_free_morph_object_recorded_as_a_model);
    RUN(test_head_texture_variant_swapped);
    RUN(test_changed_softskin_list_resends);
    RUN(test_model_meshes_dropped_with_world);
    RUN(test_model_budget_overflow_leaves_rest_to_stream);
    RUN(test_hidden_model_is_kept_for_its_shadow);
    RUN(test_node_matrices_packed_per_model);
    RUN(test_model_texture_swaps_reach_the_instance);
    RUN(test_model_texture_swaps_from_resolver);
    RUN(test_models_kept_known_off_screen);
    RUN(test_model_pose_read_at_commit);
    RUN(test_models_behind_the_camera_keep_their_shadow);
    RUN(test_windows_are_listed);
    RUN(test_windows_open_and_close);
    RUN(test_doors_open_singly);
    RUN(test_painted_windows_are_found);
    RUN(test_out_of_view_objects_cast_shadows);
    RUN(test_tree_names);
    RUN(test_trees_stay_solid_far_away);
    RUN(test_objects_stay_far_away);
    RUN(test_objects_of_unseen_rooms_are_drawn);
    RUN(test_far_objects_wait_for_their_textures);
    RUN(test_jointed_objects_stay_far_away);
    RUN(test_creatures_stay_far_away);
    RUN(test_flame_without_light_gets_one);
    RUN(test_real_fires_shine);
    RUN(test_fire_does_not_switch_off_beside_a_light);
    RUN(test_flame_fades_with_distance);
    RUN(test_node_matrices_composed_from_parents);
    RUN(test_mesh_sent_once_per_world);
    RUN(test_mesh_record_has_name);
    RUN(test_still_morph_mesh_is_an_object);
    RUN(test_still_morph_mesh_place);
    RUN(test_long_name_is_cut);
    RUN(test_texture_record_has_name);
    RUN(test_mesh_id_reused_after_world_change_resends);
    RUN(test_mesh_waits_for_ring_room);
    RUN(test_vanilla_sends_no_textures_and_forgets_no_change);
    RUN(test_vanilla_collects_no_meshes);
    RUN(test_one_instance_per_vob_per_frame);
    RUN(test_instance_world_matrix_from_draw);
    RUN(test_pretransformed_draw_not_instanced);
    RUN(test_inventory_preview_not_instanced);
    RUN(test_instance_overflow_falls_back);
    RUN(test_instances_only_for_current_world_meshes);
    RUN(test_covered_follows_commit);
    RUN(test_covered_only_once_texture_delivered);
    RUN(test_mesh_resent_when_visual_changes);
    printf(g_fail ? "%d FAILED\n" : "ALL PASSED\n", g_fail);
    return g_fail;
}
