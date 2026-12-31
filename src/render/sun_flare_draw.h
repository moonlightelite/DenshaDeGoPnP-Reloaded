// sun_flare_draw.h - the flare objects as draw lists for the renderer (gl_renderer.h writeBgModelPackets): the three objects InitSunFlare opens (0x210cd4) are billboards at the
// sun position (attr bit 25 of objCalcCoord 0x200ff0: the object matrix is the transposed camera rotation) drawn from the Effect.aar assets the object's model index names
// (sun_flare_effect.h; DALObjectAdd 0x19b0b8 / DALObjectExecCommand 0x19a454 / ALAssemble::AssembleTry), additive (blend SRC_ALPHA, ONE), no depth test, back-face cull. The fragment
// colour is texture * (vertex colour * uColor): uColor = (LightColor * objRGB / 128, objAlpha / 128) as the original's trace shows (0.9375, 0.9375, 0.8984, alpha).
#pragma once

#include <cstdint>
#include <vector>

#include "sun_flare_effect.h"

namespace dgf {
namespace sunflare {

// One flare object ready to draw: tri = {x, y, z, u, v} per vertex, three vertices per triangle, model space (x right, y up, z away from the camera, metres at the sun's distance).
struct DrawObj {
    uint32_t gl = 0;            // the GL texture of the object's ALIG image (0: nothing to draw)
    uint32_t glMask = 0;        // its alpha channel as a mask image for the renderer's mask unit (0: the white mask: the image is opaque)
    float col[3] = {1.0f, 1.0f, 1.0f};   // objRGB / 128 times the vertex colour (the LightColor factor is applied by the renderer)
    float alpha = 1.0f;         // objAlpha / 128 times the vertex colour alpha
    std::vector<float> tri;
    std::vector<float> raw;     // the vertices as the original submits them (raw s16 positions as floats, u, v; 5 floats per vertex, the order of tri): drawn with the object's own matrix (renderer flare direct path)
    float lawS = 0.0f;          // the mesh law L: position = raw * lawS + lawOff (EffectMeshData)
    float lawOff[3] = {0.0f, 0.0f, 0.0f};
};

}  // namespace sunflare
}  // namespace dgf
