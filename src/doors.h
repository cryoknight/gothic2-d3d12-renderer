// The doors of furniture that the detailed models have (tools/hd/furniture.py): the player opens and closes each by itself with the action
// key, the one they look at. By its place, as the windows. Loading a level or a savegame shuts them all.
#pragma once
#include <stdint.h>
#include "ipc/g2ipc.h"
#include "window_state.h"

void DoorsReset();                                              // a new level
void DoorsFrame(const float view[16], bool on);                 // where the camera is; on: the detailed models are shown
void DoorsHave(uint32_t bits);                                  // ControlBlock::doorModels: the others have no doors to open
int DoorsKind(const char* name);                                // -1: it has none
uint32_t DoorsSeen(int kind, const float world[16], const void* visual);   // one that is in this frame: how far its doors are open, as VobInstance::doors
void DoorsDress(VobInstance* in, uint32_t n);
void DoorsDressModels(ModelInstance* in, uint32_t n, const float* nodes);
bool DoorsPartAt(const ModelInstance& in, const float* nodes, float world[16]);   // where the stiff part with the door is: on its node
// The action key went down: true when it meant a door. focus: the visual of what the game would act on, which it is left to do: a stove's
// door only opens when no cooking came of it. hand.busy: they are using that already, and the key is free
bool DoorsTake(const WindowHand& hand, const void* focus);
void DoorsStep(double seconds, bool busy);                      // once a frame; busy: the player is using something of the game's
