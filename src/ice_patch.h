// ice_patch.h - the shader correction itself: plain C, no Windows or Direct3D dependency, so it can be unit-tested anywhere.
#ifndef ICE_PATCH_H
#define ICE_PATCH_H

#include <stddef.h>
#include <stdint.h>

#define ICE_PATCH_EXTRA 20u            // DWORDs the correction adds to a shader
#define ICE_MAX_DWORDS 4096u           // upper bound while measuring
#define ICE_MAX_PATCH_DWORDS 1024u     // largest shader ice_patch accepts; the 19 ice shaders have fewer than 800 DWORDs

// Where and how to correct one shader. Positions are DWORD offsets in the original bytecode.
typedef struct {
    uint64_t hash;                     // FNV-1a 64 of the original bytecode
    uint16_t dwords;                   // its length, end token included
    uint16_t view_at;                  // insert the instruction that gets the view vector's z here
    uint16_t mad_at;                   // the "uv + V.xy * depth" instruction
    uint8_t  free_reg;                 // temporary register the shader does not use
    uint8_t  view_is_temp;             // 0: V = normalize(interpolator view_reg); 1: V is already in temporary view_reg
    uint8_t  view_reg;
} ice_shader;

// Length in DWORDs (end token included) of ps_3_0 bytecode, or 0 if it is not ps_3_0 or is longer than ICE_MAX_DWORDS.
// Like Direct3D itself, it trusts the bytecode: code must be a well-formed shader, since no buffer size is known.
size_t ice_shader_length(const uint32_t* code);

// The table entry for this shader, or NULL if it is not one of the ice shaders.
const ice_shader* ice_find(const uint32_t* code, size_t dwords);

// Writes the corrected shader to out (room for dwords + ICE_PATCH_EXTRA) and returns its length.
// Meant for a shader that ice_find matched to s: it checks the layout s describes, not every rule of shader model 3.
// Returns 0, leaving out unspecified, if the bytecode does not have the expected instruction at the expected place.
size_t ice_patch(const uint32_t* code, size_t dwords, const ice_shader* s, uint32_t* out);

uint64_t ice_hash(const uint32_t* code, size_t dwords);

extern const ice_shader ice_shaders[];
extern const size_t ice_shader_count;

#endif
