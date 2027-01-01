# Console calls a port needs

Declarations as used by open homebrew, with what was learned about each. All return a negative number (`0x80……`) for an error unless noted. Nothing here is about getting code onto a console. Read together with [chapter 8](../docs/08-platform.md).

## 1. Memory

```c
int32_t  sceKernelAllocateDirectMemory(int64_t from, int64_t to, size_t bytes, size_t align, int type, int64_t *phys);
int32_t  sceKernelMapDirectMemory(void **addr, size_t bytes, int prot, int flags, int64_t phys, size_t align);
int32_t  sceKernelReserveVirtualRange(void **addr, size_t bytes, int flags, size_t align);
int32_t  sceKernelReleaseDirectMemory(int64_t phys, size_t bytes);
int32_t  sceKernelMunmap(void *addr, size_t bytes);
int32_t  sceKernelMprotect(const void *addr, size_t bytes, int prot);
int32_t  sceKernelQueryMemoryProtection(void *addr, void **start, void **end, uint32_t *prot);
int32_t  sceKernelDirectMemoryQuery(int64_t offset, int find_next, void *info, size_t info_size);      /* {int64 start, end; int32 type} */
int32_t  sceKernelAvailableDirectMemorySize(int64_t from, int64_t to, size_t align, int64_t *phys, size_t *largest);
int32_t  sceKernelAvailableFlexibleMemorySize(size_t *bytes);
int64_t  sceKernelGetDirectMemorySize(void);
int32_t  sceKernelGetCurrentCpu(void);
```

| Constant | |
|---|---|
| protection | 1 CPU read, 2 CPU write, 4 CPU execute, **0x10 GPU read, 0x20 GPU write** |
| flags | 0x10 fixed address |
| type | **12**: write-back, coherent for CPU and GPU. For everything, the C heap included |
| page | 16 KB. Useful unit 64 KB. 2 MB alignment of *both* addresses gives large pages |

- **Direct memory** (12,016 MiB seen by a title on this console) is what you want. **Flexible memory** is a small pool of its own, and the loader takes `.data` and `.bss` from it: over ~188 MB of `.bss` and the title does not start (`Not enough flexible memory to load executable`), and may take the system's interface down with it.
- **Order for a commit:** allocate physical → map at a private address → zero → map `MAP_FIXED` at the guest address → unmap the private one. The same physical range may be mapped several times: that is how zeroing, moving and checking work without the title noticing.
- **Decommit:** `sceKernelReserveVirtualRange` with the fixed flag over the mapping replaces it in one step. `Munmap` first leaves a hole that another thread's `mmap` can take.
- A reservation larger than 16 GB fails: make it in pieces.
- Ask for no address and you may get one inside the GPU driver's window (from 256 GB): name your own ranges.
- Counting free memory: `AvailableDirectMemorySize` gives the largest hole only; the sum needs a walk with `DirectMemoryQuery` (0.3 to 1.5 ms with thousands of pieces). One low-priority thread does it.
- Changing protection of one page: 26 to 43 µs with its fault. A `Mprotect` over 100 MB: 9 ms.
- Failure at the limit is not local: a driver allocation that fails after yours succeeded can end in a GPU fault that restarts the system's interface. Keep the reserve of chapter 10.

## 2. Threads, time, sleeping

```c
int32_t  scePthreadSetprio(pthread_t t, int32_t prio);              /* 256 most important … 700 default … 767 least */
int32_t  scePthreadSetaffinity(pthread_t t, uint64_t mask);         /* title: 0x1fff, 13 logical processors */
uint64_t sceKernelGetTscFrequency(void);                            /* rdtsc is constant rate */
int      _umtx_op(void *obj, int op, unsigned long val, void *uaddr, void *uaddr2);
int      sceKernelUsleep(unsigned us);                              /* wakes late: sleep short of the goal and spin the rest */
```
- Strict priorities with first-in-first-out inside a level: a thread that spins at 700 on a processor never lets another 700 thread there run. A higher one always does.
- Futex: `UMTX_OP_WAIT_UINT_PRIVATE` (15) with a relative `timespec` in `uaddr2` and its size in `uaddr`; `UMTX_OP_WAKE_PRIVATE` (16) with the number of threads in `val`. Errors come in `errno` (`ETIMEDOUT`, and `EFAULT` for a word on a page your own handler would have made readable: read the word yourself first). Waking and running takes 7 to 8 µs on a PC, more here under load.
- `clock_gettime` is a real system call: 0.8 µs. Own clock: `rdtsc`, 128-bit multiply by `10^9 / frequency`, offset taken once.
- Threads take the priority and mask of their creator. Set both in the thread's first lines.
- `sigaltstack` + `SA_ONSTACK` + `SA_SIGINFO` work for faults (`SIGSEGV`, `SIGBUS`). The handler may map memory and return. Keep the alternate stack at 64 KB or more per thread.
- The unwinder can walk your frames if `.eh_frame_hdr` is loaded. With `-fno-omit-frame-pointer` you do not need it.

## 3. GPU submission

```c
struct   agc_submit { void *words; uint32_t word_count; uint8_t flag, padding[3]; };                    /* PM4 packets */
int32_t  sceAgcDriverSubmitDcb(struct agc_submit *description);     /* the Vulkan driver does this for you */
int32_t  sceAgcSuspendPoint(void);                                  /* may block 1.3 ms; without it work can wait a refresh */
```
The Vulkan driver starts Sony's graphics library as version 8. A second library that asks for a newer one has to be told that this is done: [chapter 11.6](../docs/11-picture.md).

A title that submits nothing for a few seconds is fine. A GPU that does not finish within some seconds takes the title down, sometimes the console: own watchdog at 3 s.

## 4. Video output

```c
struct   video_buffer { void *data, *metadata, *reserved[2]; };
int      sceVideoOutOpen(int32_t user, int32_t bus, int32_t index, const void *param);                   /* 0xff, 0, 0, NULL */
void     sceVideoOutSetBufferAttribute2(void *attr80, uint64_t pixel_format, uint32_t tiling, uint32_t w, uint32_t h, uint64_t, uint32_t, uint64_t);   /* 80 bytes; tiling 0 = 64 KB R_X */
int      sceVideoOutRegisterBuffers2(int32_t handle, int32_t set, int32_t start, struct video_buffer *buffers, int32_t n, void *attr, int32_t, void *option);
int      sceVideoOutSubmitFlip(int32_t handle, int32_t index, uint32_t mode, int64_t argument);          /* mode 1: at the vertical blank; 2: at the next line, a cut in the picture on a fixed screen */
int      sceVideoOutGetFlipStatus(int32_t handle, uint64_t status[16]);                                  /* [0] flips so far, [1] process time of the last one (us), [2] its time stamp counter, [3] the argument of the flip now on the screen */
int      sceVideoOutSetFlipRate(int32_t handle, int32_t rate);                                           /* 0: 60, 1: 30, 2: 20 */
int      sceVideoOutWaitVblank(int32_t handle);
int      sceVideoOutIsOutputSupported(int32_t handle, uint32_t mode, const void *, const void *, const void *);     /* mode 15: 120 Hz */
int      sceVideoOutConfigureOutput(int32_t handle, uint32_t mode, const void *, const void *, const void *);       /* 15 to switch, 1 to go back */
int      sceVideoOutGetDeviceCapabilityInfo_(int32_t handle, uint64_t *info, size_t size);               /* bit 0x80: HDR10 can be shown (0x181; else 0x101) */
int32_t  sceVideoOutVrrUnpegFromFixedRate(int32_t handle);                                              /* variable refresh: the output follows the flips. System software 5.02 and later */
int32_t  sceVideoOutVrrPegToFixedRate(int32_t handle, uint64_t, uint64_t);                              /* and is held at its rate again (0, 0) */
```
- 8-bit SDR (`0x8000000000000000`, B8G8R8A8) and HDR10 (`0x8100070422000000`: red in the low 10 bits, BT.2020, PQ) buffers have the same size and tiling, only the code differs. A title may register HDR10 only if `attribute` in its `param.json` has bit `0x20000000`; else error `0x80290003`: register the same buffers as SDR at once, so that there is a picture. One kind for a run. `examples/ps5/hdr10_output.c`.
- `0x80290009`: busy, the flip queue is full.
- `0x8029001c`: the output is already in the state asked for (the two variable refresh calls). Not an error.
- The SDK's stub has not got those two: link against a stub that names them. A weak import stays empty even where the function is there. On older system software the loader answers 0, or one address for both.
- `param.json`, `attribute3`: 0x40000 asks for a variable refresh. With 0x80000 or 0x100000 beside it the console logs an unknown parameter and keeps the rate fixed.
- The refresh is 59.94 Hz: 16.683 ms. A timer at 16.667 ms drifts through the refresh every 17 s: pace by the flip status or the blanks you counted.
- After a flip was submitted its buffer is on the screen until the *next* flip has happened. Four buffers: one shown, one queued, one ready, one being drawn.

## 5. Sound

```c
int32_t  sceAudioOutInit(void);
int32_t  sceAudioOutOpen(int32_t user, int32_t type, int32_t index, uint32_t grain, uint32_t rate, uint32_t format);
int32_t  sceAudioOutOutput(int32_t port, const void *samples);      /* blocks until the port takes the next grain */
int32_t  sceAudioOutClose(int32_t port);
```
| Port | type | user | format | |
|---|---|---|---|---|
| main, stereo | 0 | 0xff | 1 (S16 × 2) | grain 256 … 2,048, a multiple of 256 |
| main, 8 channels | 0 | 0xff | 2 (S16 × 8) | order FL FR FC LFE, surround pair, last pair (silent for 5.1). If it is refused: stereo, and fold down |
| pad speaker | 4 | the pad's user | 0 (S16 mono) | follows cable or radio; only with a pad there |
| **pad voice coils** | 10 | the pad's user | 1 (S16 × 2) | left and right hand. Pad in vibration mode 1 (fine); mode 2 is two motors |

The guest's vibration is two tones a hand (amplitude, frequency), sent every 5 ms: synthesise `a_low · sin(f_low) + a_high · sin(f_high)` at 48 kHz, smooth the amplitudes over 4 ms, limit to 0.8.

Microphone: `sceAudioInInit()`, then `sceAudioInOpen(user, 1, 0, 256, 48000, 0)` (type 1 general, 0 voice chat; else 16,000 Hz): S16 mono. `sceAudioInInput` blocks for a grain: a thread of its own. Open it **early**, before the title's memory is taken, and keep it: late, both calls were refused. `sceAudioInGetSilentState`: 0 is the only state in which sound may be used.

## 6. Pad

```c
struct pad_sample {                 /* 120 bytes */
    uint32_t buttons;
    uint8_t  lx, ly, rx, ry, l2, r2, reserved[2];
    float    orientation[4];        /* 0x0c  quaternion */
    float    accel[3];              /* 0x1c  g */
    float    gyro[3];               /* 0x28  rad/s */
    uint8_t  touch[24];             /* 0x34 */
    int32_t  connected;             /* 0x4c */
    uint64_t time_us;               /* 0x50 */
    uint8_t  rest[32];
};
int  scePadOpen(int32_t user, int32_t type, int32_t index, const void *param);                          /* type 0 */
int  scePadRead(int32_t handle, void *samples, int32_t n);                                              /* up to 64 since the last call, ~250 Hz */
int  scePadSetMotionSensorState(int32_t handle, bool on);                                               /* off after every open */
int  scePadSetAngularVelocityDeadbandState(int32_t handle, bool on);                                    /* off for aiming */
int  scePadSetVibrationMode(int32_t handle, int32_t mode);                                              /* 1 voice coils, 2 motors */
int  scePadSetVibration(int32_t handle, const uint8_t motors[2]);
int  scePadSetLightBar(int32_t handle, const uint8_t rgba[4]);
int  scePadSetTriggerEffect(int32_t handle, const struct trigger_param *p);
struct trigger_command { uint32_t mode; uint8_t zero[4], data[48]; };                                   /* 0 off; 1 from place data[0] on a pull of data[1]; 2 a click between data[0] and data[1], strength data[2]. Places 0-9, strengths 1-8 */
struct trigger_param   { uint8_t which, zero[7]; struct trigger_command l2, r2; };                      /* 120 bytes; which: 1 L2, 2 R2 */
```
| Button | Bit | | Button | Bit |
|---|---|---|---|---|
| L3, R3 | 0x2, 0x4 | | L1, R1 | 0x400, 0x800 |
| options | 0x8 | | triangle, circle | 0x1000, 0x2000 |
| up, right, down, left | 0x10, 0x20, 0x40, 0x80 | | cross, square | 0x4000, 0x8000 |
| L2, R2 | read the analogue bytes | | touch pad pressed | 0x100000 |

Pads belong to users: enumerate the logged-in ones (`sceUserServiceGetLoginUserIdList`) once a second. Mode 5 (a growing pull), known from drivers for other systems, is refused here (`0x80920001`): look at the return code before you build on one.

## 7. The rest

- `sceSystemServiceHideSplashScreen()` after your first picture is ready.
- Leaving: `sceSystemServiceLoadExec("exit", NULL)`, then sleep for ever. `exit()` or returning from the entry point is reported as a crash.
- `sceKernelDebugOutText(0, text)`: the kernel log. Several hundred lines a second cost percents of a core.
- Files: the title's folder is `/app0`. Writes in it work for homebrew titles, slowly: ~60 ms a call whatever its size.

## 7. Libraries

```c
int32_t  sceKernelLoadStartModule(const char *path, size_t args, const void *argp, uint32_t flags, const void *option, int *result);    /* > 0: its handle */
int32_t  sceKernelDlsym(int32_t module, const char *name, void **at);                                   /* C++ functions by their mangled names */
int32_t  sceKernelGetModuleInfo(int32_t module, void *info);                                            /* 352 bytes, the first 8 hold that size; up to 4 segments: address, size, rights */
```
- A library marked for a newer SDK than the title's is refused.
- Before you call it: is it where the answer says? Compare 64 bytes of its constants with the file.
