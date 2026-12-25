// Phase 1C: static-mesh visuals (zCProgMeshProto) to g2render through the blob's mesh ring (src/ipc/g2ipc.h).
// A mesh is identified by its visual pointer and sent once per world. Blended or skipped submeshes are left out:
// their draws stay on the stream.
#pragma once
#include <stdint.h>
#include <vector>
#include "ipc/g2ipc.h"

// Builds the record of a visual: wedges become vertices, triangles indices, one MeshSub per drawn submesh;
// coveredTex receives the texture ids of those submeshes. False when the mesh is unreadable or nothing is drawn.
bool BuildMeshRecord(const void* visual, uint32_t worldSeq, MeshRecord* r, std::vector<uint8_t>* payload,
                     std::vector<uint32_t>* coveredTex);

void MeshFeedReset(uint32_t worldSeq);          // a new world: forget every mesh; new records carry worldSeq
// The mesh id (the visual pointer) once its record is in the ring; 0 while it waits for room or if it cannot be sent.
// The first request builds and queues the record and tracks its textures.
uint32_t MeshFeedRequest(const void* visual);
uint32_t MeshFeedRequestSkinned(const void* softSkin);   // same, as a MESH_SKINNED record (zCMeshSoftSkin)
// Phase 1E: a sent morph mesh's current positions, in the order of the vertices g2render got for it; false (logged once
// per mesh) when not sent or when its parts no longer build to the same vertex, index and submesh counts
bool MeshFeedMorphPositions(const void* progMesh, std::vector<float>* out);
// visual a zCMorphMesh: the game draws its corners already in place, WORLD empty. Finds object -> what they were put into (row vectors,
// as WORLD) from one draw of a part of it. False when it is no morph mesh, or the corners are not the mesh's, only moved and turned.
bool MeshIsMorph(const void* visual);
bool MorphPlace(const void* visual, const void* verts, uint32_t stride, uint32_t count, float world[16]);
uint32_t MeshFeedRequestMorph(const void* progMesh, const void* morphMesh = nullptr);   // morphMesh: where its name is; same, as a MESH_MORPH_BASE record (a head's current ProgMesh)
// Builds a ProgMesh's vertices, indices and submeshes as BuildMeshRecord sends them (blended submeshes left out).
bool BuildMeshVerts(const void* progMesh, std::vector<MeshVertex>* v, std::vector<uint32_t>* idx, std::vector<MeshSub>* subs,
                    std::vector<uint32_t>* coveredTex, bool seeThrough = false);
// Whether the part of a sent mesh drawn with this surface is a see-through one (glass), not a solid part.
bool MeshFeedSurfaceBlends(const void* visual, const void* surface);
// The ProgMesh's current positions per sent vertex, in BuildMeshVerts' order (3 floats each). False when unreadable.
bool MeshVertexPositions(const void* progMesh, std::vector<float>* out);
uint32_t MeshFeedWorldSeq();                    // the worldSeq new records carry
bool MeshFeedCovers(const void* visual, uint32_t texId);   // sent, and a submesh with this texture is in it
bool MeshFeedCoversSurface(const void* visual, const void* surface);
bool MeshFeedTexturesSent(const void* visual);   // g2render has every texture of it
void MeshFeedTextures(const void* visual, std::vector<uint32_t>* out);   // appends the sent submeshes' texture ids   // same, by the texture's bound surface
void MeshFeedFlushTo(uint8_t* ringRegion);      // writes queued records (TexRingHeader at the start)
size_t MeshFeedCount();
void MeshFeedPause(bool on);   // Vanilla: no new meshes are read
void MeshFeedFlush();                           // MeshFeedFlushTo the link's mesh ring; nothing while the link is down
