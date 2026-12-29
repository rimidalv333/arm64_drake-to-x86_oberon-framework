# The guest SDK: what to answer, family by family

Family names are the SDK's own namespaces, without the vendor's. "Functions" is how many the reference port answers natively in each. Everything else of the SDK (containers, formatting, math, parts of the C++ library) runs lifted. Read together with [chapter 5](../docs/05-host.md).

## 1. Families

| Family | Functions | What it is | First needed for |
|---|---|---|---|
| `os` | 131 | threads, mutexes, condition variables, events, semaphores, queues, multi-wait, timers, memory, ticks, TLS slots, fibers | the first instruction of `main` |
| `fs` | 32 | mounts, files, directories, save data, cache storage | first loading screen |
| `vi`, `gs`, `syncpt` | 30 | display, layer, vsync event, native sync objects | first frame |
| graphics API | ~430 | [gga-to-vulkan.md](gga-to-vulkan.md) | first frame |
| `hid` | 32 | controllers, six-axis, touch, vibration | title screen |
| `audio` | 128 | graph renderer, input streams | sound; some titles wait for its event at start |
| `codec` | 55 | Opus, video decoders | movies, streamed music |
| `oe` | 27 | operation mode, focus messages, language, performance mode, exit handling | start-up: a title waits for its first messages |
| `account` | 12 | user list, open, nickname, network flags | save data |
| `time` | 14 | clocks, calendar | saves, day/night of some titles |
| `pl`, `ngc`, `err`, `web`, applets | ~10 | shared fonts, word filter, error dialogs, software keyboard | answer "cancelled", or a small one of your own |
| `prepo`, `socket`, `nifm`, `nsd`, `ec`, `bcat`, `friends` | ~15 | telemetry, network | "not available": the code each function documents, never 0 with an empty result |
| `diag` | 3 | abort, log, backtrace | first bug |
| C library | ~40 | `malloc` family stays the title's; `memcpy`, `strlen` hooks; `setjmp`, `abort`, `pthread` shims | |

## 2. Result codes

`uint32_t result = module | description << 9`, 0 is success. `fs` is module 2: "path not found" is `2 | 1 << 9`. Titles branch on single values: a wrong error makes them give up where the right one makes them create the file.

## 3. Rules that hold everywhere

- **Every function that touches a type, or none.** Look for variants: `Try…`, `Timed…`, `…WithoutInvocationFrame`, `…ForDebug`, `detail::…`. New SDK versions add them.
- **Static initialisers exist:** objects may be used without `Initialize…`, zero-filled or with constants in them. Create the host object at first use.
- **Structs are copied, zeroed and freed without notice.** Key on the address, check, renumber.
- **Outputs before the return value:** write out-parameters only on success, unless the function says otherwise.
- Do not guess sizes: compile the title's use of them from the lifted code (`sizeof` shows up as the stack space and the argument of `memset`).

## 4. `os`

| Part | Points |
|---|---|
| Threads | `CreateThread(type, fn, arg, stack, size, priority[, core])`. Not running until `StartThread`. `GetCurrentThread` returns the guest's own struct: keep it at **thread region + 0x1F8**, where inlined code reads it. The owner handle inlined lock checks read is at **+0x110** (older SDKs: struct + 0x1B0). Left 0, every free lock looks held by the caller, and the first allocation aborts |
| TLS | `TPIDR_EL0` points into the middle of a 4 KB block. The first `thread_local` of the main module is at TP + 0x10 + alignment. Several modules: DTV through the SDK's `__tls_get_addr`; run the SDK's thread-start hook, or all threads share one set |
| Stack | guest SP = top of the title's stack, 16-byte aligned. `GetCurrentStackInfo` must answer it |
| Mutex | always allow recursion. `IsMutexLockedByCurrentThread` is used in asserts |
| Condition variable | `TimedWait` with 0 or negative time: check and return, still unlocks once |
| Event | manual or automatic clear at `Initialize`. `SignalEvent` on a signalled automatic event is lost, as on the console |
| Light event | the same semantics, but an inline fast path may read the struct's counter: keep it lifted, or own the word |
| Multi-wait | holders can belong to events, semaphores, queues, threads, sync points and vsync. `WaitAny` returns the **first linked** signalled holder and does not clear automatic events for you |
| Message queue | storage is the title's array: write into it, titles peek |
| Ticks | `GetSystemTick` 31.25 MHz; `ConvertToTimeSpan` in the SDK uses the frequency function: answer both |
| Memory | `SetMemoryHeapSize`, `AllocateMemoryBlock` (2 MB units), `AllocateAddressRegion`, `MapMemory`, `QueryMemoryInfo`: totals must look like the original's |
| Fibers | host `ucontext`-like switch: save `x19-x30`, SP, `d8-d15`, FPCR → MXCSR, TLS stays the thread's |

## 5. `fs`

- Mount points: package data (read only), save data by user, cache storage by index, temporary storage. `Mount` creates nothing.
- `ReadFile(handle, offset, buffer, size)` in parallel from many threads: positioned reads, no lock.
- `OpenFile` for writing without the append flag must refuse to grow: error, not growth. `SetFileSize` allocates.
- **Commit** makes writes to save data real. Before it a crash loses all of them together, never half.
- Directory listings: order as the package's, not the host's.
- `SetPriorityOnCurrentThread`: map to the queue of your reader threads, background loads otherwise delay streaming.

## 6. `vi`, frame pacing

- One display, one layer, one native window handle. `GetDisplayVsyncEvent`: an automatic event signalled at each refresh of the *real* screen.
- Say no to variable refresh and to the title's own HDR until both work: titles choose other render paths by it.
- Swap interval 1 at 60, 2 at 30. The wait is in `AcquireTexture` + its sync, not in `Present`.

## 7. `hid`

- One style (the full controller) on player 1 and in "handheld", nothing else connected. `GetNpadStates` returns the last *n* samples with a counter that goes up by one each: titles take differences of it to find new ones.
- Buttons as 64-bit mask; sticks −32,767 … 32,767 with y up; stick directions also as buttons.
- Six-axis: acceleration in g, angular velocity in **turns a second**, direction matrix. The sensor on this console gives rad/s in another handedness.
- Vibration devices: two (left, right). `SendVibrationValues` every 5 ms from a thread of its own: never block it.

## 8. `audio`

- Work buffer sizes are asked first: answer the original's formula, not less.
- `RequestUpdate` publishes the graph: copy the parameters that changed, under a short lock. `GetReleasedWaveBuffer` returns the title's own pointers, in order. A buffer that is never released stops music for ever.
- The renderer's system event fires every 5 ms (240 samples at 48 kHz). Title code waits on it: it is a clock.
- Volumes go over 1.0: limit at the end, not in the voices.
- Depop: when a voice stops, ramp its last sample down over some ms.

## 9. `codec`

- Decoder "work buffers" of many MB: accept, do not touch.
- Video: `Submit` returns at once, `Acquire` gives the next picture with its time stamp in *display* order. Colour: NV12 or RGBA, BT.709 limited, unless the stream says otherwise.
- Opus packets have an 8-byte header (size, final range, big endian).

## 10. `oe` and start-up

A minimal conversation that gets most titles to their first frame: `Initialize` → focus state "in focus", operation mode "docked" (1080p and more) or "handheld", performance mode "boost", no pending exit → notification queue: empty → `account`: one user, opened → `fs`: package mounted, save data exists or can be created → `vi` and graphics.
