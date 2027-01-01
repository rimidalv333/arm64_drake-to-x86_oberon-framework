# 8. The console as a platform

What has to exist under the host layer and the renderer. Declarations, constants and error codes: [reference/console-calls.md](../reference/console-calls.md). How a console comes to run homebrew is outside this framework.

## 8.1 The executable

```
clang 18, -target x86_64-sie-ps5 -march=znver2      lld, position-independent, 16 KB pages
  → ELF → converter (rebuilds the dynamic tables and PT_TLS in the console's form) → eboot.bin
title folder: eboot.bin · sce_sys/param.json, icon0.png · sce_module/libc.prx · data
```
- One static program: lifted code, host, renderer, driver, codecs. No loading of libraries at run time; `dlopen` becomes a switch over names.
- Segments: text, read-only, relro, data, dynamic, TLS. **Before `.data` come `.tdata` and `.tbss`:** the converter stores the data segment only up to its last section that is not TLS, and initial values behind it load as zeros.
- `PT_TLS` alignment ≤ 32: "alignment of segment 7 is 40. it must be less than 32" (hexadecimal: 0x40).
- Compile with `-fno-emulated-tls -ftls-model=local-exec`; at a ThinLTO link add `-mllvm -emulated-tls=0`, because the SDK's linker wrapper passes the opposite. Emulated TLS is a call and two loads an access, dozens a draw.
- Check at start that a second thread sees its own, *initialised* copy of a `thread_local`, and stop with a clear line if not. The failure is otherwise far from its cause.
- Unwinding: `.eh_frame_hdr` in its own segment; C++ exceptions work with the SDK's libunwind.

## 8.2 Start-up, in order

1. Standard error to the kernel log. First line: version, build, driver revision, translator stamp, changed settings.
2. Settings file into the environment (`examples/settings_file/`): before *any* static object reads a switch.
3. TSC frequency, own clock. Signal handlers with an alternate stack for each thread.
4. **Reserve** address space: guest window, heap ranges, scratch. In pieces of ≤ 16 GB, at fixed addresses, before the driver takes its own.
5. Parachute (128 MB of direct memory held back). Memory guard thread.
6. Microphone port, if you want one: late it is refused.
7. Vulkan instance, device, swapchain, a first picture. `sceSystemServiceHideSplashScreen`.
8. Caches: stamps compared, or the first-start preparation.
9. Lifted image copied to its place, relocations, `init_array`, the title's `main` on a guest thread.

`catchReturnFromMain`: ask the shell to close the title (`LoadExec("exit")`), then sleep. Everything else counts as a crash.

## 8.3 Threads and cores

Priorities are strict: 256 first, 767 last, 700 default, first in first out among equals. The title gets 13 logical processors (`0x1fff`): 0-7 on the first core complex, 8-12 on the second (12 shares its core with one the system uses).

| Thread | Mask | Priority | Spins, then sleeps |
|---|---|---|---|
| guest threads | `0x10ff` | 700 | 20 µs on frame-critical locks, 5 µs elsewhere |
| replay | `0x0c00` | 636 | until work: 20-200 µs, futex |
| recorder | `0x0300` | 636 | the same |
| submit, present, flip | `0x0300`, or all but the replay's core | 636 | futex |
| driver's kick thread | as submit | 636 (found by its first call, raised by hand) | in the kernel |
| compile, load, texture and file workers | `0x10ff` | 700 or less important | futex |
| memory guard | `0x10ff` | 700; 604 only while memory is short | timer, 200 ms |
| log writer, sampler's writer | `0x0300` | 760 | timer |

Rules behind the table:
- `nice` and `setpriority` do **nothing** here. Code from another system that lowers its helpers that way leaves them level with the title's threads. Use `scePthreadSetprio`, in the thread's first lines.
- The recorder must not come before the submit thread: at a higher priority it kept finished work from being handed over.
- Producer and consumer of a ring sit on **neighbouring cores of one complex**. The L3 is 4 MB for each and is not shared across.
- The replay owns a physical core: nothing on its SMT sibling. A read-ahead thread there gained as much as it took.
- Never place renderer threads at a high priority into the guest's complex: −5 to −8 fps in light scenes, because they push the title's main thread off its core.
- One service thread that woke 20 times a second at the highest priority moved a guest thread onto the recorder's core each time: 6 to 8 ms stalls of the replay on a ring that was nearly empty.
- Threads of libraries and of the driver inherit from whoever caused their creation. Wrap `pthread_create`, log name, creator, mask, priority once.

## 8.4 The C heap

The SDK's allocator maps segments of 2 MB and multiples, places them on 64 KB lines, and gives a segment back only when it is completely empty.

| Change | Gives |
|---|---|
| segments on 2 MB lines, virtual and physical (wrap map and unmap) | a miss costs 146 instead of 171 ns |
| blocks of 16 KB to 1 MB from an own heap: 2 MB chunks, a bitmap of 4 KB pages, lowest address first, empty chunks unmapped | 377 MB of empty segments gone |
| `malloc` of frame-lifetime data replaced by arenas in the replay | no lock on the hot thread |
| allocation log by call site, sampled 1 in 64, dumped at a button | who grows: 0.6 to 2 MB a pipeline compiled in play |

## 8.5 Faults as a tool

`SIGSEGV`/`SIGBUS` arrive on the thread that touched the page, with address and registers. Used for: committing guest memory at first touch, growing stacks, reading cold units back, page-exact write watching in tests.
```c
static void on_fault(int sig, siginfo_t *si, void *uc) {
    const uintptr_t a = (uintptr_t)si->si_addr;
    if (in_window(a) && commit_or_open(a)) return;                /* 35 µs; look again under the lock: another thread may have done it */
    if (in_a_stack(a) && grow_stack(a)) return;
    crash_report(sig, a, uc);
}
```
- The handler runs on the alternate stack: a stack overflow is one of its cases.
- Sequential faults: open 2, 4, 8, 16 units at a time.
- System calls do **not** fault on unmapped or protected buffers, they return `EFAULT`: touch or open ranges before `read`, `_umtx_op`, GPU use.

## 8.6 Crash report and watchdog

**Crash:** signal, address, registers, guest thread name, function name from the address table (sorted array of starts, in the executable), frames by `rbp`, last 64 log lines, memory numbers. Plain system calls into a file opened at start: no `malloc`, no `printf`. A guest PC is a host PC here, so the stack reads like the title's own.

**GPU watchdog, 3 s** without a finished submission while work is out: write the ring's state, last begun and last finished markers (`VK_AMD_buffer_marker`), the last 200 record ops with program hashes, then end the title. Waiting longer lets the system do it, and a hard reset can damage installed software.

**Memory guard:** chapter 10.

## 8.7 Logging

`log()` formats into a lock-free ring, a thread writes batches every 250 ms to the kernel log. One direct write from the replay thread once took 140 to 310 ms. Off by default: 1 to 2 % of a frame in heavy scenes. Every line starts with a time and an area prefix, so that scripts can read it (chapter 13).

## 8.8 Display

- Swapchain of 4 in FIFO order, 1080p, 1440p or 4K, chosen at start.
- 59.94 Hz. Even pacing at 60: hand over one frame a refresh, about 3 ms before the blank; a frame that is late by less than 2 ms still makes it. At 30: every second blank, not every 33.33 ms.
- 120 Hz: ask `IsOutputSupported(15)`, `ConfigureOutput(15)`, back to 1 at exit.
- HDR10 needs no change of the driver: same buffers, another format code at registration (`examples/ps5/hdr10_output.c`), plus shaders that write PQ.
- 120 pictures on a screen of 60: flips at the next *line* put two into each refresh, with a cut between them. For a look at the picture only.
- Variable refresh (48 to 119.88 Hz), as far as other projects' code and simulated screens go; not yet seen on such a screen here:
  - The title's `param.json` has to ask for it, then two calls let the output go and hold it again ([reference](../reference/console-calls.md)). Let go only after a first picture has been on the screen.
  - Nobody flips: the link idles at 48 refreshes a second. Do not take that for a screen of 60, and do not pace by it.
  - Hold it at an even rate for made frames and for a cap under 48.
  - Show in the menu whether the screen really follows. It needs the TV's and the console's own settings, too.

## 8.9 Pad and sound

- Pad by polling at ~250 Hz on its own thread; the guest reads the latest state plus the samples since its last call.
- Voice coils (port type 10) take the guest's two-tone vibration nearly as it is. Switch the pad to mode 1 first, back to 2 when the port closes.
- Pad speaker: port type 4, mono.
- Rumble on the adaptive triggers: short pulses, and only while a trigger is held. Given to them as a steady strength, they shook in 898 of 900 steps of a test, touched or not. Let the triggers go while a menu is up: the guest's pause flag covers only some of its menus.
- Sound output thread: priority above the guest's threads, grain 256, three blocks ahead (16 ms).
