// bl2_ice_fix.c - Borderlands 2: fixes the parallax of the ice floors in memory, as the game creates its shaders.
//
// Loaded from Binaries\Win32\Plugins\ by a plugin loader (for example the one shipped with the Borderlands 2 mod SDK).
// It redirects Borderlands2.exe's import of d3d9!Direct3DCreate9, then two Direct3D 9 interface slots:
// IDirect3D9::CreateDevice and IDirect3DDevice9::CreatePixelShader. When the game creates one of the 19 ice shaders
// (recognised by hash), Direct3D receives a corrected copy instead; every other shader passes through untouched.
// No game file is read or written. If anything does not match exactly, the original shader is used.
//
// Writes one short log next to the DLL: bl2_ice_fix.log.
#include <windows.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdarg.h>
#include <stddef.h>

#include "ice_patch.h"

#define VERSION "0.9.0"

typedef IDirect3D9* (WINAPI *create9_fn)(UINT);
typedef HRESULT (STDMETHODCALLTYPE *createdev_fn)(IDirect3D9*, UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, IDirect3DDevice9**);
typedef HRESULT (STDMETHODCALLTYPE *createps_fn)(IDirect3DDevice9*, const DWORD*, IDirect3DPixelShader9**);

static create9_fn g_create9;
static createdev_fn g_createdev;
static createps_fn g_createps;
static CRITICAL_SECTION g_log_cs;
static CRITICAL_SECTION g_hook_cs;     // one hook installation at a time
static FILE* g_log;
static volatile LONG g_fixed;

static void log_line(const char* fmt, ...)
{
    if (!g_log) return;
    va_list ap;
    va_start(ap, fmt);
    EnterCriticalSection(&g_log_cs);
    vfprintf(g_log, fmt, ap);
    fputc('\n', g_log);
    fflush(g_log);
    LeaveCriticalSection(&g_log_cs);
    va_end(ap);
}

// Points *slot at ours, keeping the first value found there in *orig. Only one function is kept per method, so another
// vtable is only patched if it holds that same function: anything else (another implementation, or another hook) is
// left alone, since forwarding to the wrong function would crash.
// ponytail: one original per method; keep one per vtable if a setup with two device implementations ever shows up.
static void hook_slot(void** slot, void* ours, void** orig, const char* name)
{
    DWORD prot, unused;
    EnterCriticalSection(&g_hook_cs);
    void* cur = *slot;
    if (cur == ours) goto done;
    if (*orig && cur != *orig) { log_line("%s: holds a different function, left alone", name); goto done; }
    // execute kept, in case the slot shares its page with code
    if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &prot)) { log_line("%s: VirtualProtect failed", name); goto done; }
    if (InterlockedCompareExchangePointer(slot, ours, cur) != cur) {
        log_line("%s: changed by someone else meanwhile, left alone", name);
    } else {
        if (!*orig) *orig = cur;
        log_line("%s: hooked", name);
    }
    if (!VirtualProtect(slot, sizeof(void*), prot, &unused)) log_line("%s: could not restore page protection", name);
done:
    LeaveCriticalSection(&g_hook_cs);
}
#define SLOT(vtbl, member) (offsetof(vtbl, member) / sizeof(void*))

static HRESULT STDMETHODCALLTYPE hook_createps(IDirect3DDevice9* dev, const DWORD* code, IDirect3DPixelShader9** out)
{
    size_t n = ice_shader_length((const uint32_t*)code);
    const ice_shader* s = n ? ice_find((const uint32_t*)code, n) : NULL;
    if (s) {
        uint32_t fixed[ICE_MAX_PATCH_DWORDS + ICE_PATCH_EXTRA];
        if (ice_patch((const uint32_t*)code, n, s, fixed)) {
            HRESULT hr = g_createps(dev, (const DWORD*)fixed, out);
            if (SUCCEEDED(hr)) {
                LONG k = InterlockedIncrement(&g_fixed);
                log_line("fixed ice shader %016llx (%ld so far)", (unsigned long long)s->hash, k);
                return hr;
            }
            log_line("ice shader %016llx: corrected version rejected (0x%08lx), original used", (unsigned long long)s->hash, (unsigned long)hr);
        } else {
            log_line("ice shader %016llx: unexpected layout, original used", (unsigned long long)s->hash);
        }
    }
    return g_createps(dev, code, out);
}

static HRESULT STDMETHODCALLTYPE hook_createdev(IDirect3D9* d3d, UINT adapter, D3DDEVTYPE type, HWND w, DWORD flags,
                                                D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out)
{
    HRESULT hr = g_createdev(d3d, adapter, type, w, flags, pp, out);
    if (SUCCEEDED(hr) && out && *out)
        hook_slot(&(*(void***)*out)[SLOT(IDirect3DDevice9Vtbl, CreatePixelShader)], (void*)hook_createps, (void**)&g_createps,
                  "IDirect3DDevice9::CreatePixelShader");
    return hr;
}

static IDirect3D9* WINAPI hook_create9(UINT sdk)
{
    IDirect3D9* d3d = g_create9(sdk);
    if (d3d)
        hook_slot(&(*(void***)d3d)[SLOT(IDirect3D9Vtbl, CreateDevice)], (void*)hook_createdev, (void**)&g_createdev,
                  "IDirect3D9::CreateDevice");
    return d3d;
}

// Redirects the main executable's import of d3d9!Direct3DCreate9 to hook_create9.
// Returns 1 if hooked, 0 if the import was found but could not be hooked, -1 if there is no such import.
static int hook_import(void)
{
    unsigned char* base = (unsigned char*)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return -1;
    for (IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); d->Name; ++d) {
        if (_stricmp((char*)base + d->Name, "d3d9.dll") || !d->OriginalFirstThunk) continue;
        IMAGE_THUNK_DATA* names = (IMAGE_THUNK_DATA*)(base + d->OriginalFirstThunk);
        IMAGE_THUNK_DATA* slots = (IMAGE_THUNK_DATA*)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            if (strcmp((char*)((IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData))->Name, "Direct3DCreate9")) continue;
            hook_slot((void**)&slots->u1.Function, (void*)hook_create9, (void**)&g_create9, "import Direct3DCreate9");
            return g_create9 != NULL;
        }
    }
    return -1;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(self);
    HMODULE pinned;                    // the hooks point into this DLL: it must never be unloaded
    BOOL pin_ok = GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                     (LPCSTR)hook_createps, &pinned);
    InitializeCriticalSection(&g_log_cs);
    InitializeCriticalSection(&g_hook_cs);
    char path[MAX_PATH + 32];
    DWORD len = GetModuleFileNameA(self, path, MAX_PATH);
    char* slash = len && len < MAX_PATH ? strrchr(path, '\\') : NULL;
    if (slash) { strcpy(slash + 1, "bl2_ice_fix.log"); g_log = fopen(path, "w"); }
    log_line("bl2_ice_fix " VERSION ": %u ice shaders known", (unsigned)ice_shader_count);
    if (!pin_ok) { log_line("could not pin the DLL in memory: nothing will be fixed"); return TRUE; }
    int r = hook_import();
    if (r < 0) log_line("d3d9!Direct3DCreate9 import not found: is this Borderlands2.exe? Nothing will be fixed.");
    else if (r == 0) log_line("d3d9!Direct3DCreate9 import could not be hooked: nothing will be fixed.");
    return TRUE;
}
