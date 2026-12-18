CC = gcc
CFLAGS = -Wall -Wextra -std=gnu11 -g
.PHONY: all clean test
all: profiler demo
profiler: profiler.c
	$(CC) $(CFLAGS) -O2 $< -o $@
demo: demo.c
	$(CC) $(CFLAGS) -O0 -fno-omit-frame-pointer -fno-optimize-sibling-calls -no-pie $< -o $@
test: all
	./profiler 10 jitter ./demo
clean:
	rm -f profiler demo report.txt
