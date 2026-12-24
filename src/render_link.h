// The link from ddraw.dll (x86) to g2render.exe (x64): one shared section (control block, frame packets, static
// blob) and two auto-reset events. g2render.exe runs in a kill-on-close job, so it never outlives this process.
#pragma once
#include "common.h"
#include "ipc/g2ipc.h"

// Creates the section and events and launches <exeDir>g2render.exe <pid>. False (and the link stays down) when the
// exe is missing ("g2render.exe not found" is logged once) or anything fails. Returns before the handshake:
// poll LinkAlive(). A second call while a link is up stops the old one first.
bool LinkStart(const wchar_t* exeDir);
// As LinkStart, writing `version` into the control block (tests: a mismatch makes the renderer refuse).
bool LinkStartVersion(const wchar_t* exeDir, uint32_t version);
// The renderer process runs and has reported rendererState 1.
bool LinkAlive();
ControlBlock* LinkControl();            // null while the link is down
uint8_t* LinkBlob(size_t* size);        // the static blob region; null while down
FramePacket* LinkNextPacket();          // the slot for frameSeq + 1 (fill it, then LinkSendFrame)
void LinkSendFrame();                   // publishes that packet: bumps frameSeq, signals req
bool LinkWaitAck(DWORD ms);             // true once rendererFrameDone == frameSeq (within ms)
void LinkSendBetween();                 // asks for the picture between (ControlBlock::between*)
bool LinkWaitBetween(DWORD ms);
enum class LinkHealth { Fine, Ended, Refused };   // Ended: the process is gone; Refused: it said why it will not run
LinkHealth LinkState();
bool LinkRelaunch();                    // a new g2render on the same section, whose level data stays; the old one is ended first
HANDLE LinkProcess();                   // the renderer process handle (owned by the link); null while down
void LinkStop();                        // closes the job (kills the renderer), unmaps and closes everything
