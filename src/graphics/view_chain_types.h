// src/graphics/view_chain_types.h - the plain inputs of the original's TWO-POINT camera (the exterior view and the special views), kept in GameState.
//
// GameViewUpdate 0x1ddaa4 (ViewType 3, the exterior view; _CameraRunRoutepos / _CameraOfs / _CameraRoll staged by ViewComSet 0x1dd0f0) and setRouteposToCamera 0x1de05c (the tail of
// setCameraLib 0x1de1c4: ViewType 4 = the station replay, 5, 6, 8) build the camera the same way (Ghidra and Binary Ninja pseudo-C, both read):
//   A  = trRilRoutePosToVector(route A, dist A);   A' = trRilRoutePosToVector(route A, dist A + _RunDir * 10);   trRilSetBaseVector(&A)   -> BaseVector := A
//   M1 = UnitMatrix, ZVectorToMatrix(A' - A);      CameraVec0 (= _CameraVec 0x6d55e4) = ApplyMatrix(M1, ofsA)                             (base space: relative to A)
//   B  = trRilRoutePosToVector(route B, dist B);   B' = the same + _RunDir * 10;  M2 = UnitMatrix, ZVectorToMatrix(B' - B)
//   look = B + ApplyMatrix(M2, ofsB);              CameraVec1 (= _CameraVec + 0x10) = trRilVec2BaseVec(look) = look - A
//   [setCameraLib only: _CameraVec.y += 4.8 / 2.0 / ... on CameraVec0 and CameraVec1]
//   WinSetView(Win0, CameraVec0, CameraVec1, roll)       (ViewType 8 additionally WinSetViewXYZ(CameraVec0, CameraVec1, _MainViewRot.x, .y, trainCant))
// The renderer's chain (al_camera_chain.h twoPointCameraMvp) starts from these inputs.
#pragma once

namespace dgf {
namespace gfx {

struct TwoPointCameraIn {
    bool valid = false;
    float a[3] = {0.0f, 0.0f, 0.0f};        // A (world): BaseVector and the origin of CameraVec0
    float aDir[3] = {0.0f, 0.0f, 1.0f};     // A' - A (the raw difference, ZVectorToMatrix normalises it)
    float ofsA[3] = {0.0f, 0.0f, 0.0f};
    float b[3] = {0.0f, 0.0f, 0.0f};        // B (world)
    float bDir[3] = {0.0f, 0.0f, 1.0f};     // B' - B
    float ofsB[3] = {0.0f, 0.0f, 0.0f};
    float yAdd0 = 0.0f, yAdd1 = 0.0f;       // setCameraLib's additions to _CameraVec[1] and _CameraVec[5] (base space)
    float roll = 0.0f;                      // WinSetView's roll (_CameraRoll for ViewType 3, 0.0 for the special views)
    bool xyz = false;                       // ViewType 8: the final camera is WinSetViewXYZ(rx, ry, rz)
    float rx = 0.0f, ry = 0.0f, rz = 0.0f;
};

}  // namespace gfx
}  // namespace dgf
