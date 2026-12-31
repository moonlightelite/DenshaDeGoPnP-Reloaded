// src/graphics/al_model.h — the ALModel / ALModelImp / mesh scene-graph objects
// for the model draw chain (the 4 DALModel* functions).
//
// The original is a 32-bit ARM binary. The structs are re-implemented 64-bit;
// the 32-bit field offsets are kept in comments. The BEHAVIOUR of the methods
// the 4 DALModel* functions call is what is preserved byte-exactly (see
// dal_model.h + tests/gfx_dal_model_*_test.cpp).
//
// ── Namespacing ──────────────────────────────────────────────────────────────
// All types live in dgf::gfx::al, isolated from the pre-existing object_exec.h
// (dgf::gfx: ALModel, NodeImpl, ALMaterial, MeshList, MeshInner, Loadable)
// types. dal_model.h references these as al::ALModelImp, al::ALMesh, etc.
//
// Source of truth: Ghidra program `dgf`.
//   ALModelImp::GetMeshMaterial @ 0x32d2cc  (a DIRECT call, (model, u))
//     // return *( *( *( *(this+0x70) + 0x58) + 0x18) + u*4 );
//       model->d->a->matArray[u]   (the u-th mesh's material)
//
// Mesh hierarchy (verified):
//   imp->GetMesh(i) (node-imp vtable[74]) -> ALMesh*
//     mesh+0x08     = MatWrapper* (the mesh's material wrapper)
//       wrapper vtable[0]  = lazy material init
//       wrapper vtable[11] = GetMaterialTag (type check vs ALModel::NODE_TYPE)
//       wrapper+0x04       = ALModelImp* (the model)
//         model+0x70       = D*
//           D+0x2c         = MeshMaterialList* T (count via vtable[15])
//           D+0x58         = A2*
//             A2+0x18      = ALMaterial* matArray[] (GetMeshMaterial reads [u])
//
// Node-imp vtable slots (verified; the node imp is a model node):
//   0x114/4=69  GetMeshCount()
//   0x128/4=74  GetMesh(i)
#pragma once

#include <cstdint>
#include <cstddef>
#include "al_material.h"

namespace dgf {
namespace gfx {
namespace al {

// MeshMaterialList (T = model->d->t): count via vtable[15].
struct MeshMaterialList {
    const void* vtable;   // @0x00 (GetMeshCount at slot 15)
};

// A2 (model->d->a): the material array (matArray[u] = the u-th material).
struct A2 {
    ALMaterial* matArray;  // @0x18
};

// D (model->d): the model's data pointer (model+0x70).
struct D {
    MeshMaterialList* t;   // @0x2c (the mesh-material list, count via vtable[15])
    A2*               a;   // @0x58 (the material-array owner)
};

// ALModelImp — the model object (GetMeshMaterial's receiver).
struct ALModelImp {
    const void* vtable;   // @0x00
    D*          d;        // @0x70
};

// MatWrapper — the mesh's material wrapper (mesh+0x08).
struct MatWrapper {
    const void*  vtable;  // @0x00 (lazy init slot 0, GetMaterialTag slot 11)
    ALModelImp*  model;   // @0x04 (the model)
};

// ALMesh — a single mesh (returned by imp->GetMesh(i)).
struct ALMesh {
    const void*  vtable;      // @0x00
    MatWrapper*  matWrapper;  // @0x08
};

// ── Seams (declared here; defined in the host or the byte-exact test) ───────
// ALModelImp::GetMeshMaterial(model, u) — return the u-th mesh's material.
// 0x32d2cc (a direct call).
inline ALMaterial* ALModelImp_GetMeshMaterial(ALModelImp* model, uint32_t u);

}}}  // namespace dgf::gfx::al
