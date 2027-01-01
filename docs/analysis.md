# Phase 1 analysis

Data obtained on 2026-12-29 from version 1.0.38233. It is regenerated with `python tools/nso/nso.py` and `python tools/assets/pkg.py`.

## Verified

**Modules**

| Module | Contents | Does `main` need it? |
|---|---|---|
| `main` | Game, with FMOD Studio 2.1, Bink 2, Lua, The Forge and SPIRV-Cross linked in | It is recompiled |
| `sdk` | nnSdk 9.3.0, libc, libc++ and NVN | 487 imports: runtime of our own |
| `subsdk0` | Nintendo's Vulkan | 100 imports: Android's Vulkan provides them |
| `subsdk1` | OpenGL | No imports: discarded |
| `romfs/nro/EOSSDK…` | Epic Online Services, loaded with `nn::ro` | 39 imports: answered with an explicit error |

The other 4 imports, out of 630, are `__rel_*` symbols of the linker.

**Code of `main`** (6.4 MB)

- No `svc`. Only system instruction: `mrs xN, tpidr_el0`, 118 times.
- `x18` appears in 5364 instructions, as a temporary register. The count matches `llvm-objdump` address by address.
- Relocations of 4 types: `RELATIVE`, `ABS64`, `GLOB_DAT` and `JUMP_SLOT`.
- It imports no JIT API. The only dynamic module in the RomFS is Epic's.

**Graphics**

- `main` calls **standard Vulkan**; it imports nothing from NVN. The only thing specific to the Switch is `vkCreateViSurfaceNN`.
- 74 shaders (`.frag` and `.vert`), all in **SPIR-V 1.0**, combined by 58 `.shader` files. Capabilities: `Shader` and, in one, `Sampled1D`.

**Data**

| Type | Quantity | Format |
|---|---|---|
| Textures in `.pkg` | 620 | BC7, 1716 MiB uncompressed |
| Textures in `.pkg` | 61 | RGBA8, 9 MiB; almost all are 3D color tables |
| `.xnb` fonts | 110 | 8 bits, one channel |
| Video | 673 | Bink 2, 2.1 GB |
| Audio | 11 `.bank` and 1 `.fsb` | FMOD, 962 MB |
| Scripts | 97 | Lua as text |

**TLS accesses**

- TLS is used with constant offsets from `tpidr_el0` (TLSDESC already resolved when linking), without relocations. Changing the pointer that `mrs` returns is enough.
- The initial template has no data: it is `0x439` bytes of zeros. It matches the code, whose largest offset is `0x448` (16 of header plus `0x438`).

**Startup**

- `nninitStartup` creates the heap and the allocator `malloc` takes from. `DT_INIT` calls `__nnmusl_init_dso` and then goes through the 87 constructors.
- The constructors ask for memory: they have to run after `nninitStartup`.

## Assumed, still to be checked

- That the Mali-G77 does not sample BC7. It is confirmed with the phone.
- That the textures are in linear order, not block-linear. Their being uploaded with `vkCmdCopyBufferToImage` suggests it.
- That the 74 shaders work without changes on the Mali driver.
- Which Vulkan extensions the game requires and which are optional: only their names have been seen.
- That the game goes on if Epic and the network answer with an error.

## Viability questions

1. **How many imports?** 630, of which Vulkan covers 100 and 39 are Epic's. About 490 are left; a large part is libc, math and libc++.
2. **How many shaders, and in what form?** 74, in SPIR-V. No translator is needed.
3. **Code generated at run time?** No signs of it.

**Recommendation: go on.** The main risk moves from the shaders to the C++ ABI and the behavior of `nn::*`.
