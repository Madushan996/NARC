// Start of the universal build. The engine is linked in three times, compiled for
// different processors, and this picks one before any engine code runs. Everything in
// this file has to run on every x86-64 CPU.
#include <cstdio>
#include <cstdlib>
#include <cstring>

asm(".section .rdata,\"dr\"\n"
    ".balign 64\n"
    ".globl embeddedNet\n"
    "embeddedNet:\n"
    ".incbin \"" NN_EMBED "\"\n"
    ".globl embeddedNetEnd\n"
    "embeddedNetEnd:\n"
    ".text\n");

extern "C" {
int engine_v3(int, char **);
int engine_v2(int, char **);
int engine_v1(int, char **);
void setup_v3();
void setup_v2();
void setup_v1();
}

int main(int argc, char **argv)
{
    __builtin_cpu_init();
    // this also asks whether Windows saves the AVX registers
    const int best = __builtin_cpu_supports("x86-64-v3") ? 3 : __builtin_cpu_supports("x86-64-v2") ? 2 : 1;
    int level = best;
    // for tests: a slower version can be asked for, never one the CPU cannot run
    if (const char *want = getenv("NARC_SENTRY_CPU")) {
        const int n = !strcmp(want, "avx2") ? 3 : !strcmp(want, "popcnt") ? 2 : !strcmp(want, "x86-64") ? 1 : best;
        if (n < best) level = n;
    }
    if (argc > 1 && !strcmp(argv[1], "cpu")) {
        puts(level == 3 ? "avx2" : level == 2 ? "popcnt" : "x86-64");
        return 0;
    }
    if (level == 3) return setup_v3(), engine_v3(argc, argv);
    if (level == 2) return setup_v2(), engine_v2(argc, argv);
    return setup_v1(), engine_v1(argc, argv);
}
