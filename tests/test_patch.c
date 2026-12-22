// test_patch.c - unit test of ice_patch on small hand-written shaders (no game data needed).
#include "ice_patch.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

// ps_3_0; comment; nrm r0.xyz, v3; mad r1.xy, r0.w, r0, v1; mov oC0, r1; end
static const uint32_t shader_nrm[] = {
    0xFFFF0300, 0x0001FFFE, 0x12345678,
    0x02000024, 0x80070000, 0x90E40003,
    0x04000004, 0x80030001, 0x80FF0000, 0x80E40000, 0x90E40001,
    0x02000001, 0x800F0800, 0x80E40001,
    0x0000FFFF,
};

// Same, with V in temporary r0 built by hand (mad r0.xyz, ...) instead of a nrm of an interpolator.
static const uint32_t shader_temp[] = {
    0xFFFF0300,
    0x04000004, 0x80070000, 0x80AA0000, 0x90E40002, 0x90E40003,
    0x04000004, 0x80030001, 0x80FF0002, 0x80E40000, 0x90E40001,
    0x0000FFFF,
};

// V in r0, saved at the mov (offset 6) before that mov overwrites r0.z; the mad that uses it comes later (offset 9).
static const uint32_t shader_temp_late[] = {
    0xFFFF0300,
    0x04000004, 0x80070000, 0x80AA0000, 0x90E40002, 0x90E40003,
    0x02000001, 0x80040000, 0xA0AA0000,
    0x04000004, 0x80030001, 0x80FF0002, 0x80E40000, 0x90E40001,
    0x0000FFFF,
};

static const uint32_t def_limit[] = { 0x05000051, 0xA00F001F, 0x3E4CCCCD, 0, 0, 0 };
static const uint32_t scale_r5[] = {
    0x0300000B, 0x80040005, 0x8BAA0005, 0xA000001F,
    0x02000006, 0x80040005, 0x80AA0005,
};

int main(void)
{
    uint32_t out[64];
    for (size_t i = 0; i < ice_shader_count; ++i)
        CHECK(ice_shaders[i].dwords <= ICE_MAX_PATCH_DWORDS && ice_shaders[i].view_at <= ice_shaders[i].mad_at);
    size_t n = sizeof(shader_nrm) / 4;
    CHECK(ice_shader_length(shader_nrm) == n);
    CHECK(ice_find(shader_nrm, n) == NULL);                    // not one of the game's shaders

    ice_shader s = { ice_hash(shader_nrm, n), (uint16_t)n, 6, 6, 5, 0, 3 };
    size_t m = ice_patch(shader_nrm, n, &s, out);
    CHECK(m == n + ICE_PATCH_EXTRA);
    if (!m) { puts("FAILED: no patch"); return 1; }                  // the checks below read out
    CHECK(ice_shader_length(out) == m);
    CHECK(!memcmp(out, shader_nrm, 3 * 4));                     // version and comment kept
    CHECK(!memcmp(out + 3, def_limit, sizeof(def_limit)));      // def c31, 0.2, 0, 0, 0 right after the leading comments
    CHECK(!memcmp(out + 9, shader_nrm + 3, 3 * 4));             // original nrm kept
    static const uint32_t view_nrm[] = { 0x02000024, 0x80070005, 0x90E40003 };    // nrm r5.xyz, v3
    CHECK(!memcmp(out + 12, view_nrm, sizeof(view_nrm)));
    CHECK(!memcmp(out + 15, scale_r5, sizeof(scale_r5)));
    static const uint32_t mul[] = { 0x03000005, 0x80080005, 0x80FF0000, 0x80AA0005 };   // mul r5.w, r0.w, r5.z
    CHECK(!memcmp(out + 22, mul, sizeof(mul)));
    static const uint32_t mad[] = { 0x04000004, 0x80030001, 0x80FF0005, 0x80E40000, 0x90E40001 };  // depth -> r5.w
    CHECK(!memcmp(out + 26, mad, sizeof(mad)));
    CHECK(!memcmp(out + 31, shader_nrm + 11, 4 * 4));          // rest unchanged

    n = sizeof(shader_temp) / 4;
    ice_shader t = { 0, (uint16_t)n, 6, 6, 5, 1, 0 };
    m = ice_patch(shader_temp, n, &t, out);
    CHECK(m == n + ICE_PATCH_EXTRA);
    static const uint32_t view_mov[] = { 0x02000001, 0x80040005, 0x80AA0000 };    // mov r5.z, r0.z
    CHECK(m && !memcmp(out + 7, shader_temp + 1, 5 * 4) && !memcmp(out + 12, view_mov, sizeof(view_mov)));

    n = sizeof(shader_temp_late) / 4;
    ice_shader u = { 0, (uint16_t)n, 6, 9, 5, 1, 0 };
    m = ice_patch(shader_temp_late, n, &u, out);
    CHECK(m == n + ICE_PATCH_EXTRA);
    CHECK(m && !memcmp(out + 12, view_mov, sizeof(view_mov)));             // saved before the overwrite...
    CHECK(m && !memcmp(out + 15, shader_temp_late + 6, 3 * 4));            // ...which stays in place
    CHECK(m && !memcmp(out + 18, scale_r5, sizeof(scale_r5)) && out[31] == 0x80FF0005);
    CHECK(m && ice_shader_length(out) == m);

    // anything unexpected: no patch
    ice_shader bad = s; bad.mad_at = 3;
    CHECK(ice_patch(shader_nrm, sizeof(shader_nrm) / 4, &bad, out) == 0);   // not a mad there
    bad = s; bad.dwords = 99;
    CHECK(ice_patch(shader_nrm, sizeof(shader_nrm) / 4, &bad, out) == 0);   // length differs
    bad = s; bad.view_at = 11; bad.mad_at = 6;
    CHECK(ice_patch(shader_nrm, sizeof(shader_nrm) / 4, &bad, out) == 0);   // view after the mad
    bad = s; bad.mad_at = 7;
    CHECK(ice_patch(shader_nrm, sizeof(shader_nrm) / 4, &bad, out) == 0);   // inside an instruction
    uint32_t early[sizeof(shader_nrm) / 4];
    memcpy(early, shader_nrm, sizeof(early)); early[11] = 0x0000FFFF;     // end token before the end
    CHECK(ice_patch(early, sizeof(early) / 4, &s, out) == 0);
    memcpy(early, shader_nrm, sizeof(early)); early[14] = 0x00000000;     // no end token
    CHECK(ice_patch(early, sizeof(early) / 4, &s, out) == 0);
    static const uint32_t vs[] = { 0xFFFE0300, 0x0000FFFF };
    CHECK(ice_shader_length(vs) == 0 && ice_shader_length(NULL) == 0);     // vertex shader / nothing

    puts(failures ? "FAILED" : "ok: ice_patch");
    return failures != 0;
}
