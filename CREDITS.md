# What this stands on

The port behind these chapters is built on other people's open work. Code in this folder was written for it; facts about formats and hardware come from the port and from the projects below. Links: [docs/references.md](docs/references.md).

The Apache-2.0 license covers this folder only. A port also takes on the licenses of what it links: Longshot, PS5_Vulkan and Eden's shader recompiler, for example, are GPL-3.0.

| Project | Behind |
|---|---|
| **Longshot** and the project it grew from | lifter, host layer, replay renderer (chapters 4 to 7) |
| **Eden, suyu, yuzu**, **sirit** | shader programs to SPIR-V; lowering of the newer instruction set; task and mesh programs (chapter 7, reference/guest-shaders.md) |
| **Mesa's NAK** | instruction encodings (reference/guest-shaders.md) |
| **deko3d**; the MIT-licensed native graphics layer of **MacNativeGames** (jhaizhou) | texture storage layout, driver constant banks, record design (reference/gga-to-vulkan.md, `examples/block_linear/`) |
| **PS5_Vulkan**, **PS5_Mesa**, **Mesa RADV** | Vulkan on the console, link recipe (chapters 8 and 12, reference/radv-gfx1013.md) |
| **PS5 payload SDK** | platform layer, declarations (reference/console-calls.md) |
| **PS5_Mesa's `hdr10` branch**, punktfunk's **client-ps5** | HDR10 format code, title attribute, how the display's answer is read (`examples/ps5/hdr10_output.c`) |
| **RenHDrum**, **KytyPS5** | two-tone vibration as sound, rumble on the triggers (chapter 8), the pad's audio port (reference/console-calls.md) |
| punktfunk's **client-ps5**, **ProsperoLight** (BlackBearRevived), **PS5_Mesa** pull request 5 (bizkut) | variable refresh: the calls, their answers, the idle link's 48 Hz, the flip at the next line (chapter 8, reference/console-calls.md) |
| **qssr-bridge** (mtp-24), **VI.QSSR** (Clippy95) | that Sony's QSSR runs on a base console, and what its functions take (chapter 11.6) |
| **chulinx** (longshot-oberon issue 84) | found that the microphone's filters fill a core (`examples/ring_filter/` was written anew) |
| **PS5_RetroArch**, **ProsperoCraft** | microphone port: early, kept open |
| **PS5_Mariachii** | replacing `memcmp` for the whole program, cost of the clock call (`examples/fast_memcmp/` was written anew) |
| **Chips and Cheese** | the reduced FPU |
| **FidelityFX SDK**, the projects that run **FSR 4** outside Windows | chapter 11 |
| **LLVM/Clang**, **SPIRV-Tools**, **glslang**, **capstone**, **unicorn** | the tools and tests work with them |
