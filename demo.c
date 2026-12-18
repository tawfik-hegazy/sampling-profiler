#include <stdio.h>
#include <stdint.h>
#include <time.h>

static volatile uint64_t sink = 1;
static double now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
/* Volatile arithmetic prevents the compiler from deleting the work. */
void heavy_task(void) { for (unsigned i=0; i<7500000; i++) sink = sink*3+1; }
void medium_task(void) { for (unsigned i=0; i<2000000; i++) sink = sink*3+1; }
void light_task(void) { for (unsigned i=0; i<500000; i++) sink = sink*3+1; }
void workload(void) { heavy_task(); medium_task(); light_task(); }
int main(void) {
    double start = now();
    while (now()-start < 3.0) workload();
    printf("Demo finished: %llu\n", (unsigned long long)sink);
    return 0;
}
