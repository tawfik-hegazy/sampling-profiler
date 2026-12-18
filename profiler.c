#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include <sys/ptrace.h>
#include <sys/user.h>
#include <sys/wait.h>
#include <time.h>

#define MAX_DEPTH 32
#define MAX_SYMBOLS 4096
#define MAX_STACKS 4096
#define UNKNOWN MAX_SYMBOLS

typedef struct { unsigned long address, size; char name[128]; unsigned self, total; } Symbol;
typedef struct { int frames[MAX_DEPTH], depth; unsigned count; } Stack;
static Symbol symbols[MAX_SYMBOLS+1];
static Stack stacks[MAX_STACKS];
static int nsymbols, nstacks;
static unsigned samples, dropped;

/* Load function names and address ranges using GNU nm, without a shell. */
static int load_symbols(const char *path) {
    int fd[2], status;
    if (pipe(fd) == -1) return -1;
    pid_t child = fork();
    if (child == -1) { close(fd[0]); close(fd[1]); return -1; }
    if (child == 0) {
        close(fd[0]);
        if (dup2(fd[1], STDOUT_FILENO) == -1) _exit(127);
        close(fd[1]);
        execlp("nm", "nm", "-S", "--defined-only", "--", path, (char *)NULL);
        _exit(127);
    }
    close(fd[1]);
    FILE *input = fdopen(fd[0], "r");
    if (!input) { close(fd[0]); waitpid(child, NULL, 0); return -1; }
    char line[512], type, name[128];
    unsigned long address, size;
    while (fgets(line, sizeof line, input)) {
        if (sscanf(line, "%lx %lx %c %127s", &address, &size, &type, name) == 4 &&
            (type == 'T' || type == 't' || type == 'W' || type == 'w') && size && nsymbols < MAX_SYMBOLS) {
            Symbol *s = &symbols[nsymbols++];
            s->address = address; s->size = size;
            snprintf(s->name, sizeof s->name, "%s", name);
        }
    }
    fclose(input);
    if (waitpid(child, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) || !nsymbols) return -1;
    strcpy(symbols[UNKNOWN].name, "[unknown/external]");
    return 0;
}

static int lookup(unsigned long pc) {
    for (int i = 0; i < nsymbols; i++)
        if (pc >= symbols[i].address && pc - symbols[i].address < symbols[i].size) return i;
    return UNKNOWN;
}

/* PEEKDATA returns a machine word; -1 may be valid data, so check errno. */
static int read_word(pid_t pid, unsigned long address, unsigned long *value) {
    errno = 0;
    long word = ptrace(PTRACE_PEEKDATA, pid, (void *)address, NULL);
    if (word == -1 && errno) return -1;
    *value = (unsigned long)word;
    return 0;
}

static int capture(pid_t pid, int frames[]) {
    struct user_regs_struct regs;
    if (ptrace(PTRACE_GETREGS, pid, NULL, &regs) == -1) return 0;
    int depth = 1;
    frames[0] = lookup(regs.rip);
    unsigned long bp = regs.rbp, next, ret;
    /* x86-64 frame layout: [rbp] = previous rbp; [rbp+8] = return address. */
    while (depth < MAX_DEPTH && bp >= regs.rsp && bp - regs.rsp < 8UL*1024*1024 && !(bp & 7)) {
        if (read_word(pid, bp, &next) || read_word(pid, bp+8, &ret) || !ret) break;
        frames[depth++] = lookup(ret-1); /* return address follows the call */
        if (next <= bp) break;
        bp = next;
    }
    return depth;
}

static void aggregate(int frames[], int depth) {
    samples++;
    symbols[frames[0]].self++;
    for (int i = 0; i < depth; i++) {
        int seen = 0;
        for (int j = 0; j < i; j++) if (frames[j] == frames[i]) seen = 1;
        if (!seen) symbols[frames[i]].total++;
    }
    for (int i = 0; i < nstacks; i++) {
        if (stacks[i].depth == depth && !memcmp(stacks[i].frames, frames, depth*sizeof(int))) {
            stacks[i].count++; return;
        }
    }
    if (nstacks == MAX_STACKS) { dropped++; return; }
    Stack *s = &stacks[nstacks++];
    memcpy(s->frames, frames, depth*sizeof(int)); s->depth = depth; s->count = 1;
}

static int compare_symbols(const void *a, const void *b) {
    unsigned x = symbols[*(const int *)a].self, y = symbols[*(const int *)b].self;
    return (y > x) - (y < x);
}
static int compare_stacks(const void *a, const void *b) {
    unsigned x = ((const Stack *)a)->count, y = ((const Stack *)b)->count;
    return (y > x) - (y < x);
}
static void report(FILE *out) {
    int order[MAX_SYMBOLS+1], n = 0;
    for (int i = 0; i < nsymbols; i++) if (symbols[i].total) order[n++] = i;
    if (symbols[UNKNOWN].total) order[n++] = UNKNOWN;
    qsort(order, n, sizeof(int), compare_symbols);
    fprintf(out, "\nSampling profiler | successful samples: %u | unrecorded stacks: %u\n", samples, dropped);
    fprintf(out, "%-28s %8s %9s %10s\n", "Function", "Self", "Self %", "Inclusive");
    for (int i = 0; i < n; i++) {
        Symbol *s = &symbols[order[i]];
        fprintf(out, "%-28s %8u %8.2f%% %10u\n", s->name, s->self, 100.0*s->self/samples, s->total);
    }
    fprintf(out, "\nMost frequent stacks (caller -> callee):\n");
    for (int i = 0; i < nstacks && i < 10; i++) {
        fprintf(out, "%5u  ", stacks[i].count);
        for (int j = stacks[i].depth-1; j >= 0; j--)
            fprintf(out, "%s%s", symbols[stacks[i].frames[j]].name, j ? " -> " : "\n");
    }
}
static int wait_child(pid_t pid, int *status) {
    pid_t result;
    do { result = waitpid(pid, status, 0); } while (result < 0 && errno == EINTR);
    return result == pid ? 0 : -1;
}
static void sleep_ms(int ms) {
    struct timespec t = {ms/1000, (ms%1000)*1000000L};
    while (nanosleep(&t, &t) == -1 && errno == EINTR) {}
}

int main(int argc, char **argv) {
    if (argc < 4 || (strcmp(argv[2], "fixed") && strcmp(argv[2], "jitter"))) {
        fprintf(stderr, "Usage: %s interval_ms fixed|jitter ./target [args...]\n", argv[0]); return 1;
    }
    char *end; errno = 0;
    long ms = strtol(argv[1], &end, 10);
    if (errno || end == argv[1] || *end || ms < 2 || ms > 1000) { fprintf(stderr, "Interval must be 2..1000 ms\n"); return 1; }
    /* Only non-PIE ELF64 x86-64 executables: symbol addresses must be absolute. */
    FILE *binary = fopen(argv[3], "rb");
    unsigned char hdr[20];
    if (!binary) { perror("target"); return 1; }
    size_t bytes = fread(hdr, 1, sizeof hdr, binary); fclose(binary);
    if (bytes != sizeof hdr || memcmp(hdr, "\177ELF", 4) || hdr[4]!=2 || hdr[5]!=1 || hdr[16]!=2 || hdr[17]!=0 || hdr[18]!=62 || hdr[19]!=0) {
        fprintf(stderr, "Target must be non-PIE x86-64 ELF; compile with -no-pie\n"); return 1;
    }
    if (load_symbols(argv[3])) { fprintf(stderr, "Cannot load symbols (install binutils; use an unstripped target)\n"); return 1; }
    srand((unsigned)time(NULL));
    pid_t pid = fork();
    if (pid < 0) { perror("fork"); return 1; }
    if (pid == 0) {
        if (ptrace(PTRACE_TRACEME, 0, NULL, NULL) == -1) { perror("TRACEME"); _exit(1); }
        execv(argv[3], &argv[3]); perror("execv"); _exit(127);
    }
    int status, deliver = 0, failed = 0;
    if (wait_child(pid, &status) || !WIFSTOPPED(status)) { fprintf(stderr, "Target failed to start under tracing\n"); return 1; }
    if (ptrace(PTRACE_SETOPTIONS, pid, NULL, (void *)(uintptr_t)PTRACE_O_EXITKILL) == -1) { perror("SETOPTIONS"); failed = 1; goto finish; }
    printf("Profiling PID %d (%ld ms, %s)\n", pid, ms, argv[2]); fflush(stdout);
    for (;;) {
        if (ptrace(PTRACE_CONT, pid, NULL, (void *)(intptr_t)deliver) == -1) { perror("CONT"); failed = 1; break; }
        int delay = (int)ms;
        if (!strcmp(argv[2], "jitter")) delay += rand() % (int)(ms+1) - (int)(ms/2);
        sleep_ms(delay);
        if (kill(pid, SIGSTOP) == -1 && errno != ESRCH) { perror("SIGSTOP"); failed = 1; break; }
        if (wait_child(pid, &status)) { perror("waitpid"); failed = 1; break; }
        if (WIFEXITED(status) || WIFSIGNALED(status)) break;
        if (!WIFSTOPPED(status)) continue;
        deliver = WSTOPSIG(status);
        if (deliver == SIGSTOP) {
            int frames[MAX_DEPTH], depth = capture(pid, frames);
            if (depth) aggregate(frames, depth);
            deliver = 0; /* suppress our sampling stop */
        }
    }
finish:
    if (failed) { kill(pid, SIGKILL); wait_child(pid, &status); }
    qsort(stacks, nstacks, sizeof(Stack), compare_stacks);
    report(stdout);
    FILE *out = fopen("report.txt", "w");
    if (!out) { perror("report.txt"); return 1; }
    report(out);
    int io_error = ferror(out);
    if (fclose(out) || io_error) { perror("report write"); return 1; }
    return failed || !samples || !WIFEXITED(status) || WEXITSTATUS(status) ? 1 : 0;
}
