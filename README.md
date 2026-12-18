# Sampling Profiler

A statistical sampling profiler for x86-64 Linux, written in C. It launches a program, pauses it every few milliseconds, looks at where it is and who called it, and prints a ranked list of the functions where the time goes. You do not have to change the program you are profiling.

Built for the CSC4041 Systems Programming course (Project 44). It is a team project, made with AI-assisted development: the team specified the design and behavior and reviewed the code. The full write-up is in [Sampling_Profiler_IEEE_Report_Team.docx](Sampling_Profiler_IEEE_Report_Team.docx).

## Example

```text
$ ./profiler 10 fixed ./demo

Sampling profiler | successful samples: 298 | unrecorded stacks: 0
Function                         Self    Self %  Inclusive
heavy_task                        223    74.83%        223
medium_task                        64    21.48%         64
light_task                         11     3.69%         11
main                                0     0.00%        298
workload                            0     0.00%        298
[unknown/external]                  0     0.00%        298

Most frequent stacks (caller -> callee):
  223  [unknown/external] -> main -> workload -> heavy_task
   64  [unknown/external] -> main -> workload -> medium_task
   11  [unknown/external] -> main -> workload -> light_task
```

- **Self** counts samples where the function was the one running.
- **Inclusive** counts samples where it was anywhere on the call stack.
- The same report is written to `report.txt`.

## Quick start

You need Linux (Ubuntu, Debian or Kali, a VM is fine), GCC, GNU Make and GNU binutils.

```sh
sudo apt update && sudo apt install build-essential binutils
make
make test
```

`make test` profiles the included demo for about three seconds. No sudo is needed, because the profiler traces a program that it starts itself.

## Usage

```sh
./profiler <interval_ms> <fixed|jitter> <target> [target args...]
```

| Argument | Meaning |
|---|---|
| `interval_ms` | Time between samples, from 2 to 1000 ms. |
| `fixed` | Samples at exactly the chosen interval. |
| `jitter` | Adds a random offset to each interval (about ±50%), so sampling does not lock onto a repeating workload. |
| `target` | A compatible executable (see below), followed by its arguments. |

```sh
./profiler 10 fixed ./demo
./profiler 10 jitter ./demo
cat report.txt
```

### Profiling your own program

Compile it with frame pointers and symbols kept, and without PIE:

```sh
gcc -g -O0 -fno-omit-frame-pointer -fno-optimize-sibling-calls -no-pie my_program.c -o my_program
./profiler 10 jitter ./my_program
```

## How it works

```text
1. Load symbols      nm -S --defined-only  ->  pipe  ->  symbol table
2. Launch target     fork -> PTRACE_TRACEME -> execv
3. Sample loop       resume -> sleep -> SIGSTOP -> waitpid
4. Read the stack    registers (RIP, RBP, RSP) -> follow frame pointers -> map to functions
5. Report            sort -> terminal + report.txt
```

1. **Symbols.** A helper process runs GNU `nm` and sends the function names, addresses and sizes back through a pipe. An address belongs to a function when it falls inside that function's range.
2. **Tracing.** The target asks to be traced and is replaced by the program to profile. The profiler is its parent and uses `ptrace` to control it. The target is killed if the profiler exits.
3. **Sampling.** The profiler resumes the target, sleeps for the interval, stops it with `SIGSTOP` and waits until it has really stopped.
4. **Stack walk.** It reads the registers with `PTRACE_GETREGS`. `RIP` gives the running function. Following the saved frame pointers (`PTRACE_PEEKDATA`) gives the return addresses, and so the callers. The walk checks alignment, distance and depth, and stops at anything suspicious.
5. **Counting.** The top function gets one self count. Each distinct function in the stack gets one inclusive count, so recursion is not counted twice. Identical stacks are merged and counted.

## Files

| File | Purpose |
|---|---|
| `profiler.c` | Sampler, stack walker, symbol resolver, counting and report. |
| `demo.c` | A test program with three functions doing 75%, 20% and 5% of the work. |
| `Makefile` | Builds the profiler (`-O2`) and the demo (frame pointers kept, no PIE). |
| `example-report.txt` | A real report from a development run. |
| `Sampling_Profiler_IEEE_Report_Team.docx` | Team report: design, method, results and limitations in IEEE format. |

## Results

The report's recorded run of the demo took 297 samples at 10 ms. The demo's iteration split is 75%, 20% and 5%.

| Function | Planned share | Measured self % |
|---|---|---|
| `heavy_task` | 75% | 76.09% |
| `medium_task` | 20% | 19.87% |
| `light_task` | 5% | 4.04% |

The profiler ranked the functions correctly, and the shares landed within about one percentage point. This shows that it finds hotspots in this test program. It does not prove exact CPU-time accuracy, measure the profiler's own overhead, or show that `jitter` beats `fixed`. The report explains what a stronger evaluation would need.

## Limits

- x86-64 Linux, 64-bit little-endian **non-PIE** ELF programs only.
- The target needs its function symbols and frame pointers. The profiler checks the file format but cannot check that frame pointers were kept.
- It profiles the main thread of a program it starts itself, not running processes, child processes or other threads.
- Shared-library code and unresolved addresses are grouped as `[unknown/external]`. This is a frame-pointer walker, not a DWARF unwinder, so optimized code can give incomplete stacks.
- Samples show where a program is over wall-clock time, not exact CPU time. A function that is blocked can still be sampled, and stopping the program adds overhead.
- Fixed sizes: 4096 symbols, 4096 distinct stacks and 32 frames per stack. If the stack table fills, the overflow is counted and the function totals keep updating.

## Ideas for future work

- Support PIE programs and shared libraries.
- Unwind with DWARF information instead of frame pointers.
- Profile several threads.
- Use a sorted symbol table and a hash table for the stacks, so large programs run faster.
- Repeat runs at several intervals and compare with independent timing.
