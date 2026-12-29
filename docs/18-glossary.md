# 18. Words used here

| Word | Meaning |
|---|---|
| **CCX** | core complex: four Zen 2 cores with 4 MB of L3 |
| **Census** | a walk over the title's own data to list all its programs |
| **Cold store** | a file that takes pages nobody touches while memory is short |
| **Control section** | 0xd8 bytes that describe a shader stage |
| **Ctx** | the struct with a guest thread's registers |
| **Deferred bind** | a bind that stores the address of an array which the title fills later |
| **Drake** | the main chip of NS2 (T239) |
| **Driver bank (c0 … c2)** | constant buffers the guest driver fills for shaders: addresses, handles (reference/guest-shaders.md) |
| **Entry hook** | host code at the start of a lifted function that may answer in its place |
| **FDE** | unwind entry: start and size of a function, from the module's `.eh_frame` |
| **GGA** | guest graphics API: the thin native API of the guest. Calls are named without their prefix |
| **GOB, block** | 512 bytes of texture storage, 64 bytes × 8 rows; a block is 1 to 32 of them high (chapter 6.4) |
| **Guest** | the console and the program the title was made for (NS2) |
| **Hitch** | one frame that takes much longer than its neighbours |
| **Host** | the machine and the program it runs in now (base PS5) |
| **Hot list** | the functions compiled with full optimisation |
| **Import** | guest memory made usable for the GPU without a copy |
| **Kick, suspend point** | the call after which the console really starts submitted GPU work (reference/radv-gfx1013.md) |
| **Lean pass** | rewriting of finished SPIR-V behind the program cache |
| **Lift** | to translate machine code into C ahead of time |
| **Miss** | an indirect call to a guest address with no lifted function |
| **NS1, NS2** | the older and the newer console of the guest's family |
| **Oberon** | the main chip of the base PS5. Used here for "base PS5, not the later models" |
| **Overlap, console's order** | the game goes on when its frame is recorded, as it does on its own console (chapter 9.4) |
| **Overlay** | a stream copy of a uniform range that later draws bind in place of the title's buffer |
| **Page table (shader)** | a buffer that turns guest addresses into device addresses |
| **Part** | one command buffer's worth of a frame: cut at pass ends, ~9 a frame |
| **Pin** | a count of kernel or GPU uses that keep a unit from being moved |
| **Reactive mask** | per pixel: how little the upscaler should trust the past |
| **Record / replay** | to write the title's graphics calls into a stream / to turn that stream into Vulkan |
| **Recorder** | the thread that makes the driver calls the replay thread has prepared |
| **Reference title / reference port** | the finished port all measured numbers come from |
| **Reserve, emergency, parachute** | the steps of the memory guard (chapter 10) |
| **Slot** | the set of resources for one frame in flight |
| **Stamp** | a hash over the sources that decide what a stored thing looks like |
| **Stand-in (mesh)** | a mesh program run as compute, then drawn |
| **Switch, lever** | a setting that turns one change on and off / the automatic test that does it while the player stands still |
| **Thread region** | 0x200 bytes a guest thread, found by TPIDRRO_EL0, partly read by inlined SDK code |
| **Title** | the game, as a program |
| **Unit** | 64 KB of guest memory, the grain of commit, give-back and cold store |
| **Warp, wave** | 32 threads of a guest GPU program / 32 or 64 lanes of a host one |
| **Window** | a range of guest addresses such a table covers |
| **Write mark** | a bit that says a page was written by the CPU since the last look |
| **Zero reclaim** | giving back pages that hold only zeros |
