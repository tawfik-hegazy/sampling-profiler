# Sampling Profiler — CSC4041 Project 44

A statistical sampling profiler written in C for x86-64 Linux. It launches a target executable, periodically pauses it, reads CPU registers and follows frame pointers, aggregates stack traces and writes a ranked report. No GUI or instrumentation of each target function is required.

Team project for the CSC4041 Systems Programming course (Project 44), built with AI-assisted development: the team specified the design and behavior and reviewed the code.

## Setup (Ubuntu/Kali Linux, including a VM)

```sh
sudo apt update
sudo apt install build-essential binutils
make
make test
```

Run from the extracted project directory. `make test` profiles the included demo for about three seconds. No sudo is needed to run the profiler under ordinary Linux configurations because it traces its own child. If ptrace is denied, use a normal Linux VM rather than weakening system-wide security settings.

```sh
./profiler 10 fixed ./demo
./profiler 10 jitter ./demo
cat report.txt
```

Arguments: interval in milliseconds (2–1000), mode (`fixed` or `jitter`), target executable path, and optional target arguments. Each run replaces report.txt. To profile your own compatible C program:

```sh
gcc -g -O0 -fno-omit-frame-pointer -fno-optimize-sibling-calls -no-pie my_program.c -o my_program
./profiler 10 jitter ./my_program
```

## Files
- profiler.c: sampler, stack walker, symbol resolver, aggregation and reporting.
- demo.c: nested CPU-heavy functions with approximately 75:20:5 work ratios.
- Makefile: compilation and demo test.
- Sampling_Profiler_IEEE_Report.pdf: IEEE-format report with design, results and limitations.
- example-report.txt: actual sample output from development test.

## Scope and limitations
- x86-64 Linux, non-PIE ELF executable, unstripped function symbols, preserved frame pointers. This is checked for ELF architecture/type; preserving frame pointers is a build requirement, not automatically verified.
- Profiles the main thread of a program launched by the profiler, not arbitrary existing PIDs, child processes or all threads. Use ordinary CPU-bound single-threaded targets that exit normally; job-control signals and complex signal behavior are outside the demo scope.
- GNU nm reads the executable symbol table; our C code performs sampling, unwinding and aggregation. Shared libraries and unresolved addresses are grouped as unknown. This is not a DWARF unwinder; optimized or partially constructed frames can yield incomplete or inaccurate traces.
- Samples estimate wall-time residency, not exact CPU time; blocked functions may be sampled. Sampling pauses the target and adds overhead. The sample interval is approximate, not a real-time guarantee.
- Fixed limits: 4096 symbols, 4096 unique stacks and 32 frames per stack. Overflowed unique stacks are counted separately; function aggregation continues. Identical resolved name-ID sequences are aggregated, not exact instruction sequences.
- Jitter is a simple uniform random interval variation (roughly ±50%) to reduce phase locking; it does not guarantee unbiased results.
