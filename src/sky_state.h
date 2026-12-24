// Reads the game's sky controller (zCSkyControler_Outdoor) into the frame packet's SkyState (Phase 1G).
#pragma once
#include "ipc/g2ipc.h"

bool SkyControllerIsOutdoor(const void* controller);           // by its class name: caves have another kind
bool ReadSkyState(const void* controller, SkyState* out);      // false and all zero when unreadable or implausible
void SkyStateEnable(bool on, float clouds);                    // [Sky] Source=engine, Clouds
float SkyClock();                                              // seconds, for what moves: clouds, rain
bool SkyTimeOfDay(float* time);          // the game's clock, 0 noon .. 0.5 midnight .. 1, whoever draws the sky; false: not to be read now
void SkyStateForFrame(SkyState* out);
void SkyStateSetSource(void (*source)(SkyState*));   // tests: instead of the engine's controller; null: the engine                          // the active controller's; on = 0 when there is no sky to draw
