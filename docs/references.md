# References

Public sources. Links change; search for the name if one is dead.

## Host CPU and GPU
- **PS5's Zen 2 and its reduced FPU**, measured: Chips and Cheese, <https://chipsandcheese.com/p/the-nerfed-fpu-in-ps5s-zen-2-cores>, on a board with a harvested PS5 chip. Two arithmetic ports, stores beside them, 160 vector registers, scheduler sizes: the source of the FPU row in chapter 2.
- **Software optimization guide for AMD family 17h, models 30h and up** (Zen 2), and **Agner Fog's tables**: <https://www.agner.org/optimize/>. Latencies, ports, store buffer. Mind the missing pipes.
- **LLVM AMDGPU backend**, `gfx1013`: <https://llvm.org/docs/AMDGPUUsage.html>. Features of the target, calling and memory model, `GCR` semantics.
- **RDNA 1 shader ISA** and the **RDNA performance guide**: <https://gpuopen.com>. Encodings, wave sizes, cache behaviour.
- **PS5 GPU figures** (units, clocks, ROPs, memory): <https://www.techpowerup.com/gpu-specs/playstation-5-gpu.c3480>.
- **Mesa**: RADV <https://docs.mesa3d.org/drivers/radv.html>, switches <https://docs.mesa3d.org/envvars.html>. Family `CHIP_GFX1013`; start in `src/amd/vulkan/radv_cmd_buffer.c` (barriers), `src/amd/common/ac_gpu_info.c` (what the family has), `src/amd/compiler/` (ACO). <https://gitlab.freedesktop.org/mesa/mesa>.

## Guest CPU
- **Arm architecture reference manual** (DDI 0487), **A64 instruction pages with pseudo-code** (DDI 0602): <https://developer.arm.com>. The pseudo-code functions `FPProcessNaNs`, `FPToFixed`, `FPRecipEstimate` settle most questions of chapter 4.
- **AAPCS64, C++ and TLS ABI**: <https://github.com/ARM-software/abi-aa>.
- **Cortex-A78C technical reference manual**: extensions and implementation registers.

## Guest GPU
- **Open GPU documentation of its vendor**: <https://github.com/NVIDIA/open-gpu-doc>. Class methods (`clc597` and later), shader program header, block-linear layout, inline-to-memory, semaphores.
- **Mesa's NAK compiler**, `src/nouveau/compiler/nak/`: encoders for SM70 and later, the best public description of the instruction word (MIT).
- **deko3d**: <https://github.com/devkitPro/deko3d>. A small graphics API for the older console: image layout (`dk_image.cpp`), command words, driver constants.
- **Shader recompiler of yuzu, suyu, Eden** (GPL) and **sirit** (BSD): guest programs to SPIR-V.

## Vulkan and shaders
- **Vulkan and SPIR-V specifications**: <https://registry.khronos.org/vulkan/>, <https://registry.khronos.org/SPIR-V/>.
- **SPIRV-Tools**: <https://github.com/KhronosGroup/SPIRV-Tools>. **glslang**: <https://github.com/KhronosGroup/glslang>.
- **lavapipe**: <https://docs.mesa3d.org/drivers/llvmpipe.html>.
- **ASTC and BC**: <https://github.com/ARM-software/astc-encoder>, <https://github.com/richgel999/bc7enc_rdo>.
- **FidelityFX SDK** (FSR 3.1): <https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK>. **dxil-spirv**, for shaders that exist as DXIL only: <https://github.com/HansKristian-Work/dxil-spirv>.

## Console side, open source
- **PS5 payload SDK**: <https://github.com/ps5-payload-dev/sdk>. Headers, stubs, start-up code.
- **PS5_Vulkan** and **PS5_Mesa**: <https://github.com/mihawk-99/PS5_Vulkan>, <https://github.com/mihawk-99/PS5_Mesa>. The driver, its platform layer, the link recipe and converter.
- **Longshot**: <https://git.magicbean.dev/MagicBeanDev/Longshot>. A GPL-3.0 static recompilation of an NS2 title for the PC: lifter, host layer, replay renderer.
- **client-ps5** <https://github.com/punktfunk/client-ps5>, **ProsperoLight** <https://github.com/BlackBearRevived/ProsperoLight>: display calls, HDR10, variable refresh.
- **qssr-bridge** <https://github.com/mtp-24/qssr-bridge>, **VI.QSSR** <https://github.com/Clippy95/VI.QSSR>: Sony's QSSR on a base console (GPL-3.0).
- **dav1d** <https://github.com/videolan/dav1d>, FFmpeg, libopus, zstd, **Dear ImGui** <https://github.com/ocornut/imgui>.

## Tools
- **capstone** <https://github.com/capstone-engine/capstone>, **unicorn** <https://github.com/unicorn-engine/unicorn>.
- **Clang**: profile use <https://clang.llvm.org/docs/UsersManual.html#profile-guided-optimization>, ThinLTO <https://clang.llvm.org/docs/ThinLTO.html>, ThreadSanitizer <https://clang.llvm.org/docs/ThreadSanitizer.html>.

## How to read somebody else's port
1. Its settings list: every switch is a problem somebody had.
2. Its closed issues and changelog, newest first.
3. The difference between two versions, not the whole tree.
4. Port one change at a time, and note its commit.
