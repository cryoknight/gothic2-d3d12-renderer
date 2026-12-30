// Gothic II NotR 2.6 fix engine addresses and offsets. Values (facts only) taken from
// reference/GothicMemoryLocations2_6_fix.h; hooked functions are verified by tools/verify_addresses.py.
#pragma once
#include <stdint.h>

namespace g2 {
// ---- hooked functions (thiscall)
constexpr uintptr_t zCWorld_Render = 0x00621700;              // void zCWorld::Render(zCCamera&)
constexpr uintptr_t zCWorld_LoadWorld = 0x006270D0;           // int zCWorld::LoadWorld(const zSTRING&, int mode)
constexpr uintptr_t zCWorld_DisposeWorld = 0x00623D30;        // void zCWorld::DisposeWorld()
constexpr uintptr_t zCWorld_VobAddedToWorld = 0x00624830;     // void zCWorld::VobAddedToWorld(zCVob*)
constexpr uintptr_t zCWorld_VobRemovedFromWorld = 0x00624970; // void zCWorld::VobRemovedFromWorld(zCVob*)
constexpr uintptr_t zCModel_AdvanceAnis = 0x0057CA90;         // void zCModel::AdvanceAnis()
constexpr uintptr_t zCBspTree_Render = 0x00530080;            // void zCBspTree::Render() (world polygons + vob collection)
// int zCWorld::TraceRayNearestHit(const zVEC3& start, const zVEC3& ray, zCVob* ignore, int flags): ecx = world,
// edx = &start, stack &ray, ignore, flags (callee pops 12; the camera's own collision code at 0x4AFDDA calls it the
// same way, through 0x621FA0). Hit point: world + 0x44 (x, y, z). Flags 0x901 as the camera code: no-collision
// dynamic vobs, transparent polygons and characters ignored.
constexpr uintptr_t zCWorld_TraceRayNearestHit = 0x00621B80;
constexpr uint8_t zCWorld_TraceRayNearestHit_prologue[8] = {0x83, 0xEC, 0x74, 0x53, 0x55, 0x8B, 0xE9, 0x8B};
constexpr uintptr_t World_FoundIntersection = 0x44;
constexpr uintptr_t zCCamera_SetFOV = 0x0054A960;             // void zCCamera::SetFOV(float h, float v) (thiscall), degrees; every way to set it ends here
constexpr uintptr_t zCCamera_Activate = 0x0054A700;           // void zCCamera::Activate() (thiscall): view matrices from the connected vob
constexpr uintptr_t zCRnd_D3D_FlushPolys = 0x00650A60;        // zCRnd_D3D poly flush (renderer vtable +0x0C -> +0x190), thiscall, no args

// ---- unattended tests (autotest.cpp)
constexpr uintptr_t Var_GameManager = 0x008C2958;             // CGameManager*
constexpr uintptr_t CGameManager_Menu = 0x004292D0;           // void CGameManager::Menu(int) (thiscall): the main or in-game menu
constexpr uint8_t CGameManager_Menu_prologue[7] = {0x6A, 0xFF, 0x68, 0x35, 0x9A, 0x7E, 0x00};
constexpr uintptr_t CGameManager_RunFrameCall = 0x00425E35;    // in the main loop, once a frame before the game's update:
constexpr uintptr_t CGameManager_RunFrameTarget = 0x005053E0;  // "call 5053E0" (void, no arguments)
constexpr uintptr_t oCGame_TriggerChangeLevel = 0x006C7AF0;  // void oCGame::TriggerChangeLevel(const zSTRING& level, const zSTRING& waypoint) (thiscall): notes it, the main loop changes the level
constexpr uint8_t oCGame_TriggerChangeLevel_prologue[8] = {0x51, 0x53, 0x55, 0x56, 0x8B, 0x74, 0x24, 0x14};
constexpr uintptr_t CGameManager_Read_Savegame = 0x0042A040;  // void CGameManager::Read_Savegame(int slot) (thiscall)
constexpr uintptr_t zCResourceManager_CacheIn = 0x005DD040;   // int CacheIn(zCResource*, float priority) (thiscall); priority >= 0 queues it for the loader thread, < 0 loads it at once
constexpr uint8_t zCResourceManager_CacheIn_head[13] = {0x64, 0xA1, 0, 0, 0, 0, 0x6A, 0xFF, 0x68, 0x08, 0x7E, 0x80, 0x00};
constexpr uintptr_t Var_ResourceManager = 0x0099AB30;         // zCResourceManager*
constexpr uintptr_t oCGame_SetTime = 0x006C4DE0;              // void oCGame::SetTime(int day, int hour, int minute) (thiscall)
constexpr uintptr_t oCNpc_ResetPos = 0x006824D0;              // void oCNpc::ResetPos(zVEC3&) (thiscall): moves an npc and resets its physics
constexpr uintptr_t zCVob_SetHeadingYWorld = 0x0061C450;      // void zCVob::SetHeadingYWorld(zCVob* at) (thiscall): reads only at's position
// ---- looting (read out of the exe 2026-12-28)
constexpr uintptr_t oCNpcContainer_CreateList = 0x0070B570;   // void (thiscall): the belongings of a body, without armour and worn things
constexpr uint8_t oCNpcContainer_CreateList_prologue[10] = {0x83, 0xEC, 0x0C, 0x55, 0x8B, 0xA9, 0xA0, 0x00, 0x00, 0x00};
constexpr uintptr_t oCItemContainer_Insert = 0x00709360;      // oCItem* (oCItem*) (thiscall)
constexpr uint8_t oCItemContainer_Insert_head[12] = {0x51, 0x53, 0x55, 0x56, 0x8B, 0x74, 0x24, 0x14, 0x85, 0xF6, 0x8B, 0xE9};
constexpr uintptr_t oCNpc_GetEquippedArmor = 0x00737B50;      // oCItem* () (thiscall)
constexpr uint8_t oCNpc_GetEquippedArmor_head[12] = {0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x87, 0xB8, 0x09, 0x00, 0x00, 0x33, 0xF6};
constexpr uintptr_t oCNpc_IsHuman = 0x00742640;               // int () (thiscall): guild 16 or less
constexpr uint8_t oCNpc_IsHuman_head[15] = {0x8A, 0x91, 0x66, 0x07, 0x00, 0x00, 0x33, 0xC0, 0x80, 0xFA, 0x10, 0x0F, 0x9E, 0xC0, 0xC3};
constexpr uintptr_t oCNpc_IsDead = 0x00736740, oCNpc_IsUnconscious = 0x00736750;   // int () (thiscall)
constexpr uint8_t oCNpc_IsDead_head[14] = {0x8B, 0x91, 0xB8, 0x01, 0x00, 0x00, 0x33, 0xC0, 0x85, 0xD2, 0x0F, 0x9E, 0xC0, 0xC3};
constexpr uint8_t oCNpc_IsUnconscious_head[8] = {0x6A, 0xFC, 0x81, 0xC1, 0x88, 0x05, 0x00, 0x00};
// tests only (autotest.cpp)
constexpr uintptr_t oCNpc_DoDie = 0x00736760;                 // void (oCNpc* by) (thiscall)
constexpr uintptr_t oCNpc_DropUnconscious = 0x00735EB0;       // void (float, oCNpc* by) (thiscall)
constexpr uintptr_t oCNpc_SetFocusVob = 0x00732B60;           // void (zCVob*) (thiscall)
constexpr uintptr_t oCNpc_OpenDeadNpc = 0x00762970;           // void () (thiscall): of the one in focus
constexpr uintptr_t oCNpc_CloseDeadNpc = 0x00762B40;          // void () (thiscall)
constexpr uintptr_t Var_DeadNpcContainer = 0x00AB27E0;        // oCNpcContainer*
constexpr uintptr_t Var_Game = 0x00AB0884;                    // oCGame*

// ---- fires under cauldrons (cauldron.cpp)
constexpr uintptr_t oCWorld_MergeVobSubtree = 0x006273E0;   // zCVob* (zSTRING& file, zCVob* parent, int) (thiscall): puts the objects of a small level file into the world
constexpr uint8_t oCWorld_MergeVobSubtree_head[] = {0x8B, 0x44, 0x24, 0x0C, 0x53, 0x33, 0xDB, 0x57, 0xA3, 0x64, 0x43, 0x9A};
constexpr uintptr_t zCVob_AddRefSubtree = 0x00601CC0;   // void (zCTree*, int) (thiscall): keeps it and its children while they are in no world
constexpr uint8_t zCVob_AddRefSubtree_head[] = {0x56, 0x8B, 0x74, 0x24, 0x08, 0x85, 0xF6, 0x57, 0x8B, 0xF9, 0x75, 0x07};
constexpr uintptr_t zCVob_ReleaseSubtree = 0x00601D40;   // void (zCTree*) (thiscall)
constexpr uint8_t zCVob_ReleaseSubtree_head[] = {0x53, 0x8B, 0x5C, 0x24, 0x08, 0x85, 0xDB, 0x57, 0x8B, 0xF9, 0x75, 0x07};
constexpr uintptr_t zCVob_SetPositionWorld = 0x0061BB70;   // void (zVEC3&) (thiscall)
constexpr uint8_t zCVob_SetPositionWorld_head[] = {0x56, 0x8B, 0xF1, 0x8B, 0x86, 0x08, 0x01, 0x00, 0x00, 0x24, 0x03, 0xF6};
constexpr uintptr_t zCWorld_AddVobAsChild = 0x006247F0;   // void (zCVob*, zCVob* parent) (thiscall)
constexpr uint8_t zCWorld_AddVobAsChild_head[] = {0x8B, 0x44, 0x24, 0x08, 0x85, 0xC0, 0x74, 0x10, 0x8B, 0x40, 0x24, 0x85};
constexpr uintptr_t zCVobLight_OnTrigger = 0x00608050;   // void (zCVob*, zCVob*) (thiscall): full range again; OnUntrigger, 608120: none
constexpr uint8_t zCVobLight_OnTrigger_head[] = {0x83, 0xEC, 0x24, 0x56, 0x8B, 0xF1, 0xF6, 0x86, 0x64, 0x01, 0x00, 0x00};
constexpr uintptr_t zCVobSound_OnTrigger = 0x0063E350;   // void (zCVob*, zCVob*) (thiscall): plays; OnUntrigger, 63E370: stops
constexpr uint8_t zCVobSound_OnTrigger_head[] = {0x8A, 0x91, 0x40, 0x01, 0x00, 0x00, 0x80, 0xCA, 0x20, 0x6A, 0x01, 0x88};
constexpr uintptr_t zCVobLight_vtable = 0x00839A74, zCVobSound_vtable = 0x0083ACEC, zCVobSoundDaytime_vtable = 0x0083AC54, oCMobFire_vtable = 0x0083D19C;
constexpr uintptr_t Light_RangeFull = 0x14C;   // float: Light_Range is 0 while it is switched off
constexpr uintptr_t Sound_Name = 0x124, Sound_Flags = 0x140;   // zSTRING; byte
constexpr uint8_t Sound_Wanted = 0x20;
constexpr uintptr_t Mob_State = 0x1F4;         // int, oCMobInter; a hearth's: 1 burns

// ---- globals
constexpr uintptr_t Var_CameraAi = 0x008CEAB8;             // zCAICamera*: the one in use
constexpr uintptr_t CamAI_Mode = 0x26C;                    // zSTRING (text at 8, length at 12): "CAMMODFIRSTPERSON", ...; read at 0x4A0D40
constexpr uintptr_t Var_ActiveCam = 0x008D7F94;            // zCCamera*
constexpr uintptr_t Var_Player = 0x00AB2684;               // oCNpc*
constexpr size_t Vob_GroundPoly = 0xBC;                      // zCPolygon* beneath it
constexpr uintptr_t oCNpc_vtable = 0x0083D724;             // creatures and people
constexpr uintptr_t Var_SpawnInsertRange = 0x008BACD0;     // float, cm: oCSpawnManager adds characters nearer than this (4500)
constexpr uintptr_t Var_SpawnRemoveRange = 0x008BACD4;     // float, cm: and takes them away beyond this (5000)
constexpr uintptr_t oCSpawnManager_SetInsertRange = 0x00777820, oCSpawnManager_SetRemoveRange = 0x00777840;   // only compared: mov eax,[esp+4]; mov [range],eax; ret
constexpr uint8_t oCSpawnManager_SetInsertRange_code[] = {0x8B, 0x44, 0x24, 0x04, 0xA3, 0xD0, 0xAC, 0x8B, 0x00, 0xC3};
constexpr uint8_t oCSpawnManager_SetRemoveRange_code[] = {0x8B, 0x44, 0x24, 0x04, 0xA3, 0xD4, 0xAC, 0x8B, 0x00, 0xC3};
constexpr uintptr_t Var_DInputKeyboard = 0x008D1D64;       // IDirectInputDevice7A* (zCInput_Win32 keyboard)
constexpr uintptr_t Var_DInputMouse = 0x008D1D70;          // IDirectInputDevice7A* (mouse)
constexpr uintptr_t OBJ_ActiveSkyController = 0x0099AC8C;  // zCSkyControler*
constexpr uintptr_t ClassDef_zCVobLight = 0x009A3810;
constexpr uintptr_t ClassDef_oCNpc = 0x00AB1E20;
constexpr uintptr_t ClassDef_oCItem = 0x00AB1168;

// ---- zCWorld
constexpr uintptr_t World_GlobalVobTree = 0x24;
constexpr uintptr_t Vob_TreeNode = 0x24;
// The game's scripts (zCParser): its symbols, and the code, where the interpreter sets its position to a jump's target
constexpr uintptr_t Var_Parser = 0xAB40C0, zCParser_CallFunc = 0x7929F0;   // cdecl (parser, function, arguments...)
constexpr uintptr_t Npc_Experience = 0x42C;
constexpr uintptr_t Parser_Symbols = 0x18, Parser_SymbolCount = 0x20, Parser_Code = 0x48, Parser_CodeSize = 0x54;
constexpr uintptr_t Symbol_Name = 0x8, Symbol_Content = 0x18, Symbol_Kind = 0x20;
constexpr uintptr_t Parser_JumpCase = 0x79258F, Parser_SetPosition = 0x7A4B20;
constexpr uint8_t Parser_JumpCase_head[] = {0x8B, 0xCF, 0xE8, 0xAA, 0x26, 0x01, 0x00, 0x50, 0x8B, 0xCF, 0xE8, 0x82, 0x25, 0x01, 0x00, 0xE9};
constexpr uint8_t Parser_SetPosition_head[] = {0x8B, 0x01, 0x03, 0x44, 0x24, 0x04, 0x89, 0x41, 0x04, 0xC2, 0x04, 0x00};
constexpr uintptr_t World_SkyControllerOutdoor = 0xE4;
constexpr uintptr_t World_BspTree = 0x1AC;
// ---- zCBspTree
constexpr uintptr_t BspTree_SectorList = 0x40;
// ---- zCVob
constexpr uintptr_t Vob_TrafoObjToWorld = 0x3C;  // zMAT4 embedded (row-major; pos = column 3), not a pointer
constexpr uintptr_t Npc_Name = 0x124;   // tests only (autotest.cpp)
constexpr uintptr_t Vob_WorldPosX = 0x48;
constexpr uintptr_t Vob_WorldPosY = 0x58;
constexpr uintptr_t Vob_WorldPosZ = 0x68;
constexpr uintptr_t Vob_Type = 0xB0;
constexpr uintptr_t Vob_HomeWorld = 0xB8;
constexpr uintptr_t Vob_Visual = 0xC8;                     // zCVisual*; a character's zCModel
constexpr uintptr_t Vob_Flags = 0x104;
// ---- oCNpc (measured: hit points and fight mode in a running game)
constexpr uintptr_t Npc_HitPoints = 0x1B8;     // int, now; the most: 0x1BC
constexpr uintptr_t Npc_FightMode = 0x250;     // int: 0 nothing drawn; 4 two-handed sword
constexpr uintptr_t Npc_FocusVob = 0x9AC;
constexpr uintptr_t Npc_InteractMob = 0x964;  // what they are using
constexpr uintptr_t oCInformationManager_Get = 0x0065F790;   // cdecl, no arguments
constexpr uintptr_t Info_IsDone = 0x2C;        // int: no conversation
// ---- zCVobLight
constexpr uintptr_t Light_Color = 0x140;   // zCOLOR, bytes B,G,R,A
constexpr uintptr_t Light_Range = 0x144;   // float
constexpr uintptr_t Light_Info = 0x164;    // flags; 0x20 = enabled
// (Light_MaskEnabled 0x20 removed: probe session 1 found it set on every light.)
// ---- zCCamera
constexpr uintptr_t Cam_FarPlane = 0x8FC;
constexpr uintptr_t Cam_NearPlane = 0x900;
constexpr uintptr_t Cam_ViewWidth = 0x70, Cam_ViewHeight = 0x74;   // int, pixels; 0 before the first SetViewport
constexpr uintptr_t Cam_FovH = 0x918;
constexpr uintptr_t Cam_FovV = 0x91C;
constexpr uintptr_t Cam_ConnectedVob = 0x920;
// ---- zCSkyControler_Outdoor
constexpr uintptr_t Sky_WeatherType = 0x30;
constexpr uintptr_t Sky_MasterTime = 0x80;
constexpr uintptr_t Sky_RainStart = 0x6A8, Sky_RainStop = 0x6AC;   // zCSkyControler_Outdoor, master time
// (Sky_DayCounter 0x534 removed: probe session 1 read 0.00 across midnight.)
// ---- zCModel
constexpr uintptr_t Model_HomeVob = 0x60;
constexpr uintptr_t Model_NodeList = 0x70;
constexpr uintptr_t Model_NumActiveAnis = 0x34, Model_AniChannels = 0x38;   // int; zCModelAniActive*[6], whose first field is the zCModelAni
constexpr uintptr_t AniActive_Frame = 0x0C;                 // zCModelAniActive: float, the frame it is at
// zCModelAni (read in the running game, 2026-12-30: S_RUNL 20 frames of 34 nodes, T_RUN_2_RUNL's next is S_RUNL)
constexpr uintptr_t Ani_Name = 0x24, Ani_Next = 0x94;       // zSTRING; zCModelAni* that follows
constexpr uintptr_t Ani_RootColumn = 0xB8, Ani_NodeList = 0xC8, Ani_NumColumns = 0xC0;   // int; zCModelNode** of the columns; their number
constexpr uintptr_t Ani_Samples = 0xCC, Ani_PosMin = 0xD0, Ani_PosScale = 0xD4, Ani_NumFrames = 0xD8, Ani_NumNodes = 0xDA;   // 12-byte samples; floats; uint16
constexpr uintptr_t Node_Name = 0x04;                       // zCModelNode: zSTRING
}  // namespace g2
