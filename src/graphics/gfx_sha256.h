// gfx_sha256.h — self-contained SHA-256 (FIPS 180-4), C + C++ compatible.
//
// Shared by the GL command-stream tracer (tools/glxtrace.c, C) and the
// verification harness (src/graphics/trace_format.h, C++; the ctest). One
// implementation, tested once (the FIPS "abc" vector in
// tests/gfx_gltrace_test.cpp), so the C shim and the C++ backend produce
// byte-identical data-payload fingerprints for the canonical trace format.
//
// Header-only: static functions, no linkage. C11 / C++11.
#ifndef DGF_GFX_SHA256_H
#define DGF_GFX_SHA256_H

#include <stdint.h>
#include <string.h>

static const uint32_t gfx_sha256_k[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };

static void gfx_sha256_block(uint32_t st[8], const uint8_t* p) {
    uint32_t w[64];
    int i;
    for (i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[i*4] << 24) | ((uint32_t)p[i*4+1] << 16) |
               ((uint32_t)p[i*4+2] << 8) | (uint32_t)p[i*4+3];
    for (i = 16; i < 64; i++) {
        uint32_t x = w[i-15], y = w[i-2];
        uint32_t s0 = ((x >> 7) | (x << 25)) ^ ((x >> 18) | (x << 14)) ^ (x >> 3);
        uint32_t s1 = ((y >> 17) | (y << 15)) ^ ((y >> 19) | (y << 13)) ^ (y >> 10);
        w[i] = w[i-16] + s0 + w[i-7] + s1;
    }
    uint32_t a=st[0],b=st[1],c=st[2],d=st[3],e=st[4],f=st[5],g=st[6],h=st[7];
    for (i = 0; i < 64; i++) {
        uint32_t S1 = ((e >> 6) | (e << 26)) ^ ((e >> 11) | (e << 21)) ^ ((e >> 25) | (e << 7));
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + S1 + ch + gfx_sha256_k[i] + w[i];
        uint32_t S0 = ((a >> 2) | (a << 30)) ^ ((a >> 13) | (a << 19)) ^ ((a >> 22) | (a << 10));
        uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + mj;
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    st[0]+=a; st[1]+=b; st[2]+=c; st[3]+=d; st[4]+=e; st[5]+=f; st[6]+=g; st[7]+=h;
}

// out must be >= 65 bytes (64 hex + NUL).
static void gfx_sha256_hex(const uint8_t* data, size_t len, char out[65]) {
    uint32_t st[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                      0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    uint8_t rem[128];
    size_t i = 0, r;
    int j;
    for (; i + 64 <= len; i += 64) gfx_sha256_block(st, data + i);
    r = len - i;
    memcpy(rem, data + i, r);
    rem[r] = 0x80;
    int lpos = (r <= 55) ? 56 : 120;
    memset(rem + r + 1, 0, (size_t)(lpos - (int)(r + 1)));
    uint64_t bits = (uint64_t)len * 8;
    for (j = 0; j < 8; j++) rem[lpos + 7 - j] = (uint8_t)(bits >> (8 * j));
    gfx_sha256_block(st, rem);
    if (lpos == 120) gfx_sha256_block(st, rem + 64);
    int o = 0;
    for (j = 0; j < 8; j++)
        for (int k = 3; k >= 0; k--) o += sprintf(out + o, "%02x", (st[j] >> (8 * k)) & 0xff);
    out[64] = 0;
}

#endif  // DGF_GFX_SHA256_H
