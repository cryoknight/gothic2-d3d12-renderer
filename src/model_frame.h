// Phase 1D: the zCModels the engine renders, collected per frame and sent as model instances with the next packet.
// Recorded in zCModel::Render (meshes, lights); at commit, the node matrices and vob transform are read again from
// the engine so the pose is the one of the frame being drawn (the packet goes out before the models render).
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"
#include "model_mesh.h"

void ModelFrameReset();
void ModelFrameEnable(bool on);              // [Models] Source=engine
bool ModelFrameEnabled();
void ModelFrameSetView(const float view[16]);   // world -> camera of the current frame
// Model space node matrices (3 rows of an engine 3x4 each) composed from each node's parent-relative trafo
// (node+0x0C, parent at node+0x00). False when unreadable.
bool ReadModelNodes(const void* model, std::vector<float>* nodes);
// The engine's object -> world of a vob (vob+0x3C, column-vector) as a row-vector matrix.
bool ReadVobWorld(const void* vob, float world[16]);
// A model rendered this frame in the published world: its meshes (all sent), object -> world, node matrices.
bool ModelFrameRecord(const void* model, const ModelMeshSet& set, const float world[16], const float* nodes, uint32_t nodeCount,
                      float fatness, float scale);
// The light state of a draw inside the model's Render (camera space, D3D7 as the engine set it); first draw wins.
void ModelFrameNoteLights(const void* model, uint32_t ambient, const VobLight* lights, uint32_t numLights);
// Present: this frame's records become the next packet's instances. Models within 30 m of the camera that were not
// rendered stay known (not drawn) for 2 s with their last matrices.
void ModelFrameEndFrame(double nowMs);
bool ModelFrameDrawn(const void* model);     // the next packet has it to be drawn (not just for the rays)
void ModelFrameKeepNear(bool on);            // Phase 3: no time limit: a character behind the camera keeps its shadow
void ModelFrameHide(const void* model);      // first person: in the packet for its shadow and mirror image, not in the picture; null: none
void ModelFrameForget(const void* model);    // its vob left the world
// Fresh pose at commit: reads node matrices and world of a recorded model; null = use the recorded ones (tests).
using ModelPoseReader = bool (*)(const void* model, float world[16], std::vector<float>* nodes);
void ModelFrameSetPoseReader(ModelPoseReader r);
// Writes the ready instances (drawn first) to slot, nodes and morph; returns the count. At most kG2MaxModels
// instances and kG2MaxNodes node matrices: the rest stays on the stream.
uint32_t ModelFrameCommit(ModelInstance* slot, float* nodes, float* morph);
// This frame's head positions of a recorded model (per vertex of its MESH_MORPH_BASE mesh); returns count, or 0 when
// the model was not recorded this frame or count exceeds kG2MaxMorphVerts. A head that does not fit the packet's
// budget at commit is left to the stream (morph 0).
uint32_t ModelFrameMorphPositions(const void* model, const float* pos, uint32_t count, uint32_t index = 0);   // 0 head, 1.. extra morphs
// One the game leaves out because it is far away, as it stands now; its lights in world space. Before ModelFrameCommit; for that packet only.
struct ModelFar {
    const void* model;
    ModelMeshSet set;
    float world[16];
    std::vector<float> nodes, morph, extra[kG2MaxModelExtraMorphs];
    float fatness, scale, gone;
    uint32_t ambient, numLights;
    VobLight lights[kG2MaxVobLights];
};
void ModelFrameAddFar(ModelFar&& f);
void ModelFrameUncover();
bool ModelFrameCovered(const void* model);   // committed and drawn in the current packet
// Push the draw marker for this render: recorded now, or drawn by g2render from the last record (final review 1).
bool ModelFrameShouldMark(const void* model, bool recorded);
// ... and part (a mesh whose render issues the draw: soft skin or rigid node visual) is one g2render drew for it
bool ModelFrameCoversPart(const void* model, const void* part);
// a draw of this model with this texture surface bound: one of the parts g2render drew has that texture
// (the engine's soft-skin draws carry no mesh marker, so the bound texture tells the part)
bool ModelFrameCovers(const void* model);   // g2render drew this model this frame
bool ModelFrameCoversSurface(const void* model, const void* surface);
// The model whose Render is running (innermost), for the draws it issues; null outside model renders.
void ModelMarkerPush(const void* model);
void ModelMarkerPop();
const void* CurrentModel();
// the model's prototype name as recorded this session ("-" if unknown); snapshot rows only
const char* ModelFrameName(const void* model);
bool ModelFrameHasName(const void* model);
void ModelFrameSetName(const void* model, const char* name);
