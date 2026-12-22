# Borderlands 2 Ice Parallax Fix

A small DLL that fixes the "bowl" effect on the ice floors of Borderlands 2.

The ice material draws a deep layer under the surface. In the stock game, this layer only looks deep in the middle of
the screen. Towards the edges it rises up to the surface, so frozen lakes look like the inside of a bowl that follows
the camera. With the fix, the deep layer stays under the surface at every angle.

This repository has no screenshots yet. To see what the bug looks like and why it happens, watch
[Fixing Borderlands 2's Ice Shader](https://www.youtube.com/watch?v=dfjsXlbvxGs) by Dooge on YouTube. That video is
not made by the author of this project and is not affiliated with it; it is linked only to help understand the fix.

## Requirements

- **Borderlands 2 for PC**, 32-bit Direct3D 9 version. Tested with the Steam release.
- **A plugin loader** that loads DLLs from `Binaries\Win32\Plugins\` at startup. The
  [Borderlands 2 mod manager / SDK](https://github.com/bl-sdk/willow2-mod-manager) ships one (its `ddraw.dll`). The fix itself does not
  use Python or any SDK feature: it only needs to be loaded.

## Download

Get `bl2_ice_fix.dll` from the [Releases page](https://github.com/communitytranslations/bl2-ice-fix/releases). The
current version is **0.9.0, a pre-release**: it works in game on Linux, but it has not been tested on native Windows
yet. Each release lists the SHA-256 of the DLL, so you can check your download.

## Status

| Platform | Status |
|---|---|
| Linux, Steam + Proton (DXVK), NVIDIA | Tested in game |
| Windows (native) | **Not tested yet.** It should work, but reports are welcome. |
| With ReShade, overlays or other Direct3D 9 mods | Not tested |

## Installation

1. Install the plugin loader (for example, the mod SDK) if you do not have it yet.
2. Copy `bl2_ice_fix.dll` (from the [Releases page](https://github.com/communitytranslations/bl2-ice-fix/releases)) into `Borderlands 2\Binaries\Win32\Plugins\`.
3. **Linux / Proton only:** the SDK's loader is a `ddraw.dll`, so Wine must use it instead of its own. Add this to the
   game's launch options in Steam:

   ```
   WINEDLLOVERRIDES="ddraw=n,b" %command%
   ```

   If you already use the mod SDK under Proton, this is already done.
4. Start the game.

### Checking that it works

The DLL writes `bl2_ice_fix.log` next to itself. After visiting an icy area (for example Southern Shelf), it should
contain lines like:

```
bl2_ice_fix 0.9.0: 19 ice shaders known
import Direct3DCreate9: hooked
IDirect3D9::CreateDevice: hooked
IDirect3DDevice9::CreatePixelShader: hooked
fixed ice shader 83a8144fc287c5d8 (1 so far)
```

The three `hooked` lines appear as soon as the game starts. A `fixed ice shader` line appears each time the game loads
one of the ice shaders.

## Uninstallation

Delete `bl2_ice_fix.dll` (and `bl2_ice_fix.log`) from `Binaries\Win32\Plugins\`. The fix does not change any game file.

## How it works

The game does not compile its shaders: it loads precompiled Direct3D 9 bytecode from its shader cache. The ice
material comes in 19 versions, one for each lighting combination. Each of them moves the texture coordinates of the
deep layer along the view direction V, in tangent space:

```
uv_deep = uv + V.xy * depth
```

For the layer to stay at a fixed depth under the surface, that shift has to grow as the surface is seen at a flatter
angle, which means dividing by V.z. The stock shaders do not divide. The fix changes this to:

```
uv_deep = uv + V.xy * depth / max(|V.z|, 0.2)
```

The `0.2` limit keeps the shift at most five times the original when looking along the surface.

At startup, the DLL redirects the game's call to `Direct3DCreate9`. It then hooks `IDirect3D9::CreateDevice` and
`IDirect3DDevice9::CreatePixelShader`. When the game creates a pixel shader, the DLL checks it against the 19 known ice
shaders:

- Every other shader is passed through unchanged.
- When an ice shader is recognised, Direct3D receives a corrected copy built in memory. The DLL adds four instructions
  and one constant, and changes one operand of an existing instruction. The game's own copy is not modified.

Ice shaders are recognised by length and by an FNV-1a 64 hash of their bytecode. If anything does not match exactly,
including a different game version, the original shader is used. The hash covers the whole bytecode, comments
included, so a shader that differs in any byte (for example, one rebuilt by another mod) is not recognised either.

**No game code or data is included.** The table in `src/ice_patch.c` only holds hashes, instruction offsets and
register numbers. The instructions it adds are written from scratch. Everyone runs the fix on the shaders of their own
copy of the game.

## Building

You need a MinGW-w64 32-bit cross-compiler (`i686-w64-mingw32-gcc`). On Debian or Ubuntu, it comes with the
`gcc-mingw-w64-i686` package. Release builds were made with GCC 13 (`13-win32`). The DLL only imports `KERNEL32.dll`
and `msvcrt.dll`, both part of Windows; you can check with `i686-w64-mingw32-objdump -p bl2_ice_fix.dll | grep 'DLL Name'`.

```sh
./build.sh        # builds bl2_ice_fix.dll
./build.sh test   # also builds and runs the unit test of the shader patch on the host
```

| File | |
|---|---|
| `src/ice_patch.c`, `src/ice_patch.h` | The correction: shader table and bytecode patch. Plain C with no Windows dependency. |
| `src/bl2_ice_fix.c` | The DLL: Direct3D 9 hooks and log. |
| `tests/test_patch.c` | Unit test on small hand-written shaders. |
| `build.sh` | Build script. |

## FAQ

**Does it affect performance?** The cost is one hash per created pixel shader, and only for the rare shaders whose
length matches an ice shader. Nothing runs per frame. The corrected shaders have four more instructions.

**Does it work in multiplayer?** It only changes how your own client draws the ice, so other players are not
affected.

**Does it work with Borderlands: The Pre-Sequel?** No. The table only covers the Borderlands 2 shaders. In another
game nothing would match, and the DLL would do nothing.

## AI disclosure

This project was developed with the help of an AI coding assistant (Claude, by Anthropic). The assistant wrote most of
the code and of this README, and another AI model reviewed the code. The author directed the work and tested the fix in
game. The checks described under [Building](#building) are part of the repository and can be run by anyone.

As with any pre-release, please report problems in the issues.

## License

MIT; see [LICENSE](LICENSE). Borderlands 2 is a trademark of its owners; this project is not affiliated with or
endorsed by them, and it ships none of their code or data.
