# ARM32 measurements (2026-12-10)

QuickJS-NG and the harness built for 32-bit ARM Linux and run under QEMU: as a Cortex-A8 in user mode for
correctness and live acceptance, and in a 256 MB ARM guest for memory and instruction counts. Evidence labels:
[M] measured here, [L] live against YouTube, [I] inferred, [N] not measured.

Only QuickJS-NG was built for ARM (the engine already chosen). Escargot and JavaScriptCore on ARM32 are [N].

## Setup

| Piece | What | Where |
|---|---|---|
| Compiler | Zig 0.17.1 (`zig cc`, clang + musl + libc++), target `arm-linux-musleabihf -mcpu=cortex_a8`, static, `-O2` | `scripts/arm32/build.sh` |
| Platform layer | `harness/native/platform_posix.cpp` (pthreads watchdog, `/proc` memory, file relay for HTTPS) | new |
| User mode | `qemu-arm -cpu cortex-a8` 11.1.4 | `scripts/arm32/run.sh` |
| Guest | `qemu-system-arm -M virt -m 256`, Alpine 3.25 armv7 `vmlinuz-lts`, RAM disk with a 60-line init | `scripts/arm32/guest.sh`, `init.c` |
| Instruction counts | `-icount shift=0`: the guest clock advances 1 ns per instruction, so 1 "ms" = 1 million instructions | `BT_ICOUNT=1` |
| Tools | downloaded by `scripts/arm32/setup.sh` into `~/boxtube-arm` inside WSL (Arch), no root | Zig 57 MB, qemu-user 14.0 MB, qemu-system-arm 5.4 MB + firmware 1.6 MB, Alpine kernel 10.6 MB (+ initramfs 8.7 MB, unused) |

Deviations from the device: Linux and musl instead of iOS; the guest CPU is a Cortex-A15 because the Alpine kernel
needs LPAE (the same Cortex-A8 binary runs in it; the Cortex-A8 instruction set was checked in user mode); the
guest has 233 MB after the kernel, about 190 MB free once the RAM disk with the test files is loaded.

The ARM binary is 1.68 MB stripped, of which QuickJS-NG is 0.97 MB of code (quickjs 856 KB, libunicode 62 KB,
libregexp 35 KB, dtoa 13 KB) and the harness with the slicer 0.23 MB; the rest is libc and libc++. [M]

## Correctness [M] [L]

| Check | Result |
|---|---|
| Player slicer on today's `main` player, ARM against Windows x86 | same `n` and signature answers; slim file byte-identical |
| All scenarios as a Cortex-A8 (user mode) | no illegal instruction |
| WEB integrity token grade, same challenge: V8 / ARMv7 / x86-64 Linux / Windows x86 | 8 challenges: 60 on all four. 4 earlier challenges, V8 / ARMv7: 60/60 three times, 60/63 once (unexplained) |
| Media servers, WEB token minted on ARMv7 (grade 60) | OK; no token, random and corrupted tokens were not |
| Media servers, TV token minted on ARMv7 | OK; the controls were not |
| Watchdog interrupts `while(true){}` (pthreads) | yes, engine usable afterwards |
| 48 MB engine heap limit | fails cleanly, engine usable afterwards |
| Persistent BotGuard runtime + 3 temporary player runtimes (`overlap`) | passes; 33.9 → 34.1 → 34.1 MB private, no growth |

The HTTPS request of the att/log step is made by the host through files (`scripts/arm32/http-relay.mjs`,
`BT_HTTP_RELAY`); the ARM program computes everything else. In the offline guest the server's recorded answer
is replayed (`BT_HTTP_REPLAY`).

The `cycle` scenario (full solver and DOM shim in one runtime, a design since replaced by the slim flow and
separate runtimes) failed on ARM **and on Windows** with "Illegal constructor at URL": since the interface work
of today the shim defines `URL` as a non-constructible stub, which the full solver trips over. The scenario was
retired on 2026-12-10 rather than fixed; `overlap` covers the lifecycle of the current design. The cause remains:
code that shares a runtime with the DOM shim cannot use `new URL(...)`.

## Memory in the 256 MB guest [M]

Peak resident memory of the process (kernel `ru_maxrss`), Windows x86 peak working set for comparison.

| Job | ARMv7 peak | Windows x86 peak | ARMv7 after the run |
|---|---|---|---|
| Engine + shim, idle | 1.9 MB | | |
| New player version, first run, `main` | 45.2 MB | 48.4 MB | 10.5 MB |
| New player version, first run, `tv` | 42.0 MB | 46.7 MB | 11.3 MB |
| New player version, first run, `tcl` | 49.0 MB | 52.5 MB | 10.7 MB |
| Start with cached slim file, `main` / `tv` / `tcl` | 2.4 / 2.4 / 3.4 MB | 6.7 / 6.4 / 7.8 MB | 0.9–1.6 MB |
| WEB PO token, whole flow | 5.8 MB | 14.6 MB | 3.6 MB |
| TV BotGuard snapshot | 5.3 MB | | 3.3 MB |
| Full solver, cold (no slicer) | 161 MB | 128 MB | 127 MB |
| Full solver, preprocessed | 63.6 MB | | 30 MB |
| 48 MB heap limit reached | 77.4 MB | 55.9 MB | |

- The slim flow fits the "around 64 MB" target on ARM: 49 MB worst case once per player version, under 6 MB
  otherwise.
- With musl the process keeps freed memory: 10–11 MB stay resident after a first run until the process ends, and
  the heap-limit test peaks 60% above the limit. This is the allocator of this build, not the engine; iOS has
  another allocator [N].
- With less free memory: 62 MB free → slim first run and token flow pass, the full solver is killed by the
  kernel. 34 MB free → the slim first run is killed (it needs 45 MB), the token flow still passes. (Guests of
  64 and 48 MB do not boot: the RAM disk alone does not fit.)

## Instructions and a rough Apple TV 2 time [M] → [I]

Instructions are measured. The time is an estimate: Apple TV 2 = Apple A4, one Cortex-A8 at 1 GHz, assumed to
spend 1.5–2.5 ns per instruction on interpreter code (the factor is an assumption).

| Step | Instructions | Apple TV 2 estimate |
|---|---|---|
| Start with a cached player up to the first `n` (`main`): boot 9 M + load 17 M + first `n` 27 M | 54 M | 0.08–0.13 s |
| Same, `tcl` | 120 M | 0.18–0.3 s |
| Each further `n` | 15 M | 22–37 ms |
| Each signature | 2 M | 3–5 ms |
| WEB PO token, whole flow without network (boot 163 M, load 91 M, challenge init 1,686 M, mint 15 M) | 2.0 G | 3–5 s |
| TV BotGuard snapshot | 1.1 G | 1.6–2.7 s |
| New player version, first run, `main` (scan 1.4 G, lazy load 1.6 G, slim emit 0.8 G) | 4.2 G | 6–11 s |
| New player version, first run, `tv` | 3.7 G | 5.6–9.3 s |
| New player version, first run, `tcl` | 5.2 G | 8–13 s |
| Full solver, cold | 43.8 G | 66–110 s |

Not included: network, flash I/O, the 3 MB player download, anything iOS-specific. The token flow is the cost a
user would feel; the first-run cost occurs once per player version and can run in the background behind the
last good version.

## Reproduce

```
bash scripts/arm32/setup.sh                      # inside WSL: tools into ~/boxtube-arm
bash scripts/arm32/build.sh armv7                # build/harness/bt-quickjs-ng-armv7-linux   (x64: native Linux build)
bash scripts/arm32/run.sh info --root .          # as a Cortex-A8, user mode
bash scripts/arm32/measure.sh main lifecycle small
node scripts/arm32/summarise.mjs build/work/arm/guest-icount.log
node harness/ref/att-ab.mjs --n 4 --set "" --exe wsl:armv7 --exe wsl:x64        # with the relay running:
node scripts/arm32/http-relay.mjs build/work/arm/relay --seconds 1500           #   (build/work/arm/run.env names the directory)
node harness/ref/accept.mjs --exe wsl:armv7 --client web --video aqz-KE-bpKQ
```

The guest jobs need `build/work/latest/player-98ec7f09-*.js`, a prepared `build/work/arm/att` directory with one
recorded answer (`replay-1.txt`), and for `lifecycle` a preprocessed player (`build/work/arm/win/pre-main.js`).

Raw rows: `results/2026-12-10/arm32-guest-*.jsonl`, `arm32-att-ab.jsonl`, `acceptance-arm32.jsonl`.
In `arm32-att-ab.jsonl` the third column of the first four rows is 0: the Windows harness was started with the
ARM launcher's arguments by mistake.

## Open

- Real hardware and iOS: allocator, memory limits the system enforces on an app, time per instruction. [N]
- One 63 on ARM where V8 graded 60 (1 of 12 challenges). Explained and fixed later the same day: QuickJS-NG's
  property order of language built-ins, not ARM (`report/notes-acceptance.md` section 13). After the fix the ARM
  build graded 60 on 20 of 20 shared challenges and its WEB token was accepted again.
- Escargot and JavaScriptCore on ARM32. [N]
- The shim's `URL` is not constructible (found through the retired `cycle` scenario). Decided 2026-12-10: left
  as it is. Nothing we run needs it and BotGuard was not seen constructing one in real Chrome; revisit only if a
  trace shows the program doing `new URL(...)` or other code must share the BotGuard runtime.
