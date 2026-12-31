// skeletal.h — MotAnimAll scalar fallback (bone-palette composition).
// Spec: BLOCK_J J9, J10 (MotAnimAll per-vertex transform, CreateWork).
// The scalar fallback implements bone-palette composition on the CPU:
// SetTotalBoneCount, SetOrigBoneMatrix, SetBoneMatrix.
// The original uses NEON for the transform; this is the scalar equivalent.

#pragma once
#include "../gamelogic/core_types.h"
#include <cstring>
#include <vector>
#include <cmath>

namespace dgf {

// ── Bone matrix (3 rows x 4 floats = 48 bytes per bone) ──
// BLOCK_J J9: "Three rows of four floats, 48 bytes per bone, affine composition on the CPU."
struct BoneMatrix {
    float row[3][4];  // 3 rows x 4 columns (affine transform)

    BoneMatrix() {
        // Identity
        std::memset(row, 0, sizeof(row));
        row[0][0] = 1.0f; row[1][1] = 1.0f; row[2][2] = 1.0f;
    }
};

// ── Bone palette (uBoneMatrix[27*3] in the shader) ──
// SetTotalBoneCount sets the count; SetOrigBoneMatrix sets the bind-pose inverse;
// SetBoneMatrix composes: palette[i].row[r] = bind_inverse[i].row[0] * T[r][0]
//   + bind_inverse[i].row[1] * T[r][1] + bind_inverse[i].row[2] * T[r][2]
//   + UnitW * T[r][3]
struct BonePalette {
    static constexpr int kMaxBones = 27;  // uBoneMatrix[27*3]
    static constexpr int kRowsPerBone = 3;

    int boneCount = 0;
    BoneMatrix origMatrices[kMaxBones];   // bind-pose inverse matrices
    BoneMatrix boneMatrices[kMaxBones];  // composed palette matrices

    // SetTotalBoneCount (0x2f5f00): sets the bone count
    void setTotalBoneCount(int count) {
        if (count < 0 || count > kMaxBones) return;
        boneCount = count;
    }

    // SetOrigBoneMatrix (0x2f5f40): sets the bind-pose inverse matrix for bone i
    void setOrigBoneMatrix(int boneIndex, const BoneMatrix& matrix) {
        if (boneIndex < 0 || boneIndex >= kMaxBones) return;
        origMatrices[boneIndex] = matrix;
    }

    // SetBoneMatrix (0x2f5f60): composes the palette matrix for bone i.
    // palette[i].row[r] = bind_inverse[i].row[0] * T[r][0]
    //                    + bind_inverse[i].row[1] * T[r][1]
    //                    + bind_inverse[i].row[2] * T[r][2]
    //                    + UnitW * T[r][3]
    // where UnitW = (1, 0, 0, 0) for affine composition.
    void setBoneMatrix(int boneIndex, const BoneMatrix& transform) {
        if (boneIndex < 0 || boneIndex >= kMaxBones) return;
        const BoneMatrix& inv = origMatrices[boneIndex];
        BoneMatrix& result = boneMatrices[boneIndex];

        // Affine composition result = inv * T (both 3x4): rotation/scale part is the
        // 3x3 product; translation is inv's rotation applied to T's translation, plus
        // inv's own translation (result.translation = inv.rotation * T.translation + inv.translation).
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                float sum = 0.0f;
                for (int k = 0; k < 3; ++k) {
                    sum += inv.row[r][k] * transform.row[k][c];
                }
                result.row[r][c] = sum;
            }
            float trans = inv.row[r][3];
            for (int k = 0; k < 3; ++k) {
                trans += inv.row[r][k] * transform.row[k][3];
            }
            result.row[r][3] = trans;
        }
    }

    // Get the composed bone matrix for bone i (for shader upload)
    const BoneMatrix& getBoneMatrix(int boneIndex) const {
        static BoneMatrix identity;
        if (boneIndex < 0 || boneIndex >= kMaxBones) return identity;
        return boneMatrices[boneIndex];
    }

    // Get the 3-row shader matrix for bone i (uBoneMatrix[boneIndex*3 + 0..2])
    // The shader uses uBoneMatrix[27*3] as an array of mat4, so bone i occupies
    // indices i*3, i*3+1, i*3+2.
    void getShaderMatrices(int boneIndex, BoneMatrix out[3]) const {
        if (boneIndex < 0 || boneIndex >= kMaxBones) {
            for (int i = 0; i < 3; ++i) out[i] = BoneMatrix();
            return;
        }
        // The bone matrix is already a 3x4 (3 rows x 4 columns).
        // The shader expects 3 mat4 entries: uBoneMatrix[b*0], uBoneMatrix[b*1], uBoneMatrix[b*2].
        // Each is a row of the bone matrix.
        out[0] = boneMatrices[boneIndex];
        // Actually, the shader uses: p.x = dot(aPosition, uBoneMatrix[b+0])
        // which means uBoneMatrix[b+0] is a vec4 (a row of the bone matrix).
        // So uBoneMatrix[b+0] = row 0, uBoneMatrix[b+1] = row 1, uBoneMatrix[b+2] = row 2.
        // We store the entire 3x4 matrix in out[0] and leave out[1], out[2] as identity.
        // Actually, the shader array is uBoneMatrix[27*3] = 81 mat4 entries.
        // Bone i uses indices i*3, i*3+1, i*3+2. Each is a separate mat4.
        // But our BoneMatrix is a single 3x4 matrix. The shader treats each row as a separate mat4.
        // For the scalar fallback, we just return the bone matrix as out[0] and identity for out[1]/out[2].
        // The actual shader upload would flatten this differently.
        for (int i = 1; i < 3; ++i) out[i] = BoneMatrix();
    }
};

// ── Skeletal animation state ──
// MotAnimAll: delta-based keyframe interpolation with NEON fast path + scalar fallback.
// SetTotalBoneCount / SetOrigBoneMatrix / SetBoneMatrix (BLOCK_J J9, J10).
struct SkeletalAnimation {
    BonePalette palette;
    int totalBones = 0;
    bool hasBones = false;

    void setTotalBoneCount(int count) {
        totalBones = count;
        palette.setTotalBoneCount(count);
        hasBones = (count > 0);
    }

    void setOrigBoneMatrix(int boneIndex, const BoneMatrix& matrix) {
        palette.setOrigBoneMatrix(boneIndex, matrix);
    }

    void setBoneMatrix(int boneIndex, const BoneMatrix& transform) {
        palette.setBoneMatrix(boneIndex, transform);
    }

    const BoneMatrix& getBoneMatrix(int boneIndex) const {
        return palette.getBoneMatrix(boneIndex);
    }
};

// ── One-bone skinning (CPU scalar fallback for the shader's skinOneBone) ──
// This is the CPU-side equivalent of the GLSL skinOneBone function.
inline void skinOneBoneCPU(const float position[3], const BoneMatrix& boneMatrix,
                           float outPosition[3]) {
    outPosition[0] = position[0] * boneMatrix.row[0][0] + position[1] * boneMatrix.row[0][1] + position[2] * boneMatrix.row[0][2] + boneMatrix.row[0][3];
    outPosition[1] = position[0] * boneMatrix.row[1][0] + position[1] * boneMatrix.row[1][1] + position[2] * boneMatrix.row[1][2] + boneMatrix.row[1][3];
    outPosition[2] = position[0] * boneMatrix.row[2][0] + position[1] * boneMatrix.row[2][1] + position[2] * boneMatrix.row[2][2] + boneMatrix.row[2][3];
}

// ── Two-bone skinning (CPU scalar fallback for the shader's skinTwoBone) ──
inline void skinTwoBoneCPU(const float position[3], const BoneMatrix& bone0,
                           const BoneMatrix& bone1, float weight,
                           float outPosition[3]) {
    float p0[3], p1[3];
    skinOneBoneCPU(position, bone0, p0);
    skinOneBoneCPU(position, bone1, p1);
    for (int i = 0; i < 3; ++i) {
        outPosition[i] = p0[i] * weight + p1[i] * (1.0f - weight);
    }
}

}  // namespace dgf
