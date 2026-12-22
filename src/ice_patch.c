// ice_patch.c - corrects the parallax of Borderlands 2's ice material.
//
// The material draws a second layer under the ice by shifting its texture coordinates along the view vector V (in
// tangent space):
//
//     uv_below = uv + V.xy * depth
//
// The shift should grow as the surface is seen at a steeper angle, which takes a division by V.z. Without it the lower
// layer rises towards the surface away from the centre of the view, like the inside of a bowl. The corrected version is
//
//     uv_below = uv + V.xy * depth / max(|V.z|, 0.2)
//
// where 0.2 limits the shift to five times the original at grazing angles.
//
// The game ships one compiled shader per lighting combination, 19 in total. This file holds no game code: only a hash to
// recognise each shader, the offsets of the instruction to change, and the instructions to add.
#include "ice_patch.h"

#include <string.h>

// Direct3D 9 shader model 3 tokens (see D3DSHADER_INSTRUCTION_OPCODE_TYPE in d3d9types.h). Bits 24-27: operand count.
enum {
    PS_3_0     = 0xFFFF0300u,
    END_TOKEN  = 0x0000FFFFu,
    OP_COMMENT = 0xFFFEu,
    OP_MOV     = 0x02000001u,
    OP_MAD     = 0x04000004u,
    OP_MUL     = 0x03000005u,
    OP_RCP     = 0x02000006u,
    OP_MAX     = 0x0300000Bu,
    OP_NRM     = 0x02000024u,
    OP_DEF     = 0x05000051u,

    TEMP       = 0x80000000u,          // register file r#
    INPUT      = 0x90000000u,          // v#
    CONST      = 0xA0000000u,          // c#
    MASK_Z     = 0x00040000u,
    MASK_W     = 0x00080000u,
    MASK_XYZ   = 0x00070000u,
    MASK_ALL   = 0x000F0000u,
    SWZ_XXXX   = 0x00000000u,
    SWZ_ZZZZ   = 0x00AA0000u,
    SWZ_WWWW   = 0x00FF0000u,
    SWZ_XYZW   = 0x00E40000u,
    ABS        = 0x0B000000u,

    LIMIT_REG  = 31u                   // constant register none of the 19 shaders uses
};
#define LIMIT_BITS 0x3E4CCCCDu         // 0.2f

const ice_shader ice_shaders[] = {
//    hash                   len  view  mad free temp? view
    { 0x021645960821d379ull, 618, 513, 513,  11, 0,   4 },
    { 0x0b7009f5c5c42b37ull, 611, 420, 420,  11, 0,   0 },
    { 0x0da42e848ac36dd6ull, 578, 423, 423,   9, 0,   3 },
    { 0x23c583a5da5cbac7ull, 686, 590, 590,  11, 0,   4 },
    { 0x25c8dbb3ec8b3f5bull, 674, 569, 569,  11, 0,   5 },
    { 0x2f156804d51b3d20ull, 537, 390, 390,   9, 0,   0 },
    { 0x4df25871b4ceff31ull, 641, 545, 545,  11, 0,   4 },
    { 0x50e9b2446391b87cull, 785, 403, 489,  14, 1,   4 },
    { 0x58996017cf2681a4ull, 678, 569, 569,  12, 0,   4 },
    { 0x7921db9999b7de6dull, 726, 617, 617,  12, 0,   5 },
    { 0x79a3db0b51ff265bull, 649, 544, 544,  11, 0,   5 },
    { 0x83a8144fc287c5d8ull, 620, 439, 439,   9, 0,   3 },
    { 0x964d4188125767eeull, 701, 592, 592,  12, 0,   5 },
    { 0x97f0399f1983b0b7ull, 586, 406, 406,   9, 0,   1 },
    { 0x9e820681b4c55973ull, 670, 561, 561,  12, 0,   4 },
    { 0xcdfcd3aa4f241a32ull, 661, 565, 565,  11, 0,   4 },
    { 0xd3e6ecbb4d4050cfull, 626, 521, 521,  11, 0,   4 },
    { 0xf9110736ce3ae374ull, 638, 542, 542,  11, 0,   3 },
    { 0xf95834423daa8f2dull, 540, 393, 393,   9, 0,   1 },
};
const size_t ice_shader_count = sizeof(ice_shaders) / sizeof(ice_shaders[0]);

static size_t instruction_length(uint32_t token)
{
    if ((token & 0xFFFFu) == OP_COMMENT) return 1 + ((token >> 16) & 0x7FFFu);
    return 1 + ((token >> 24) & 0xFu);
}

size_t ice_shader_length(const uint32_t* code)
{
    if (!code || code[0] != PS_3_0) return 0;
    for (size_t i = 1; i < ICE_MAX_DWORDS; i += instruction_length(code[i]))
        if (code[i] == END_TOKEN) return i + 1;
    return 0;
}

uint64_t ice_hash(const uint32_t* code, size_t dwords)
{
    const unsigned char* p = (const unsigned char*)code;
    uint64_t h = 0xCBF29CE484222325ull;
    for (size_t i = 0; i < dwords * 4; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

const ice_shader* ice_find(const uint32_t* code, size_t dwords)
{
    uint64_t hash = 0;
    for (size_t i = 0; i < ice_shader_count; ++i) {
        if (ice_shaders[i].dwords != dwords) continue;      // cheap test first: almost every shader stops here
        if (!hash) hash = ice_hash(code, dwords);
        if (ice_shaders[i].hash == hash) return &ice_shaders[i];
    }
    return NULL;
}

static size_t put(uint32_t* out, size_t n, const uint32_t* tokens, size_t count)
{
    memcpy(out + n, tokens, count * sizeof(*tokens));
    return n + count;
}

size_t ice_patch(const uint32_t* code, size_t dwords, const ice_shader* s, uint32_t* out)
{
    const uint32_t r = s->free_reg, depth = (size_t)s->mad_at + 2 < dwords ? code[s->mad_at + 2] : 0;
    const uint32_t limit[] = { OP_DEF, CONST | MASK_ALL | LIMIT_REG, LIMIT_BITS, 0, 0, 0 };
    const uint32_t view[] = {                                                       // r.z = V.z
        s->view_is_temp ? OP_MOV : OP_NRM,
        TEMP | (s->view_is_temp ? MASK_Z : MASK_XYZ) | r,
        s->view_is_temp ? TEMP | SWZ_ZZZZ | s->view_reg : INPUT | SWZ_XYZW | s->view_reg,
    };
    const uint32_t scale[] = {
        OP_MAX, TEMP | MASK_Z | r, TEMP | ABS | SWZ_ZZZZ | r, CONST | SWZ_XXXX | LIMIT_REG,     // r.z = max(|V.z|, 0.2)
        OP_RCP, TEMP | MASK_Z | r, TEMP | SWZ_ZZZZ | r,                                         // r.z = 1 / r.z
        OP_MUL, TEMP | MASK_W | r, depth, TEMP | SWZ_ZZZZ | r,                                  // r.w = depth * r.z
    };
    size_t n = 0;
    int limit_done = 0, view_done = 0, mad_done = 0;

    if (dwords != s->dwords || dwords > ICE_MAX_PATCH_DWORDS || code[0] != PS_3_0 || code[dwords - 1] != END_TOKEN) return 0;
    out[n++] = code[0];
    for (size_t i = 1; i < dwords; ) {
        if (code[i] == END_TOKEN && i != dwords - 1) return 0;
        size_t len = code[i] == END_TOKEN ? 1 : instruction_length(code[i]);
        if (len > dwords - i) return 0;
        if (!limit_done && (code[i] & 0xFFFFu) != OP_COMMENT) {                     // after the leading comments
            n = put(out, n, limit, sizeof(limit) / 4);
            limit_done = 1;
        }
        if (i == s->view_at) {
            n = put(out, n, view, sizeof(view) / 4);
            view_done = 1;
        }
        if (i == s->mad_at) {
            if (code[i] != OP_MAD || !view_done) return 0;
            n = put(out, n, scale, sizeof(scale) / 4);
            n = put(out, n, code + i, len);
            out[n - len + 2] = TEMP | SWZ_WWWW | r;                                 // V.xy * r.w instead of V.xy * depth
            mad_done = 1;
        } else {
            n = put(out, n, code + i, len);
        }
        i += len;
    }
    return mad_done && n == dwords + ICE_PATCH_EXTRA ? n : 0;
}
