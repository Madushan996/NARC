#ifndef EVAL_H
#define EVAL_H

#include "board.h"

struct Score {
    int mg, eg;
};

int unscaledEval(const Board &b);
int clockEval(const Board &b, int value);
int evaluate(const Board &b);
void evalDebug(Board &b);

#ifdef TUNE
#define NTERMS 1200
struct EvalTrace {
    int coef[NTERMS][2];
    int phase;
    int scale;
};
extern EvalTrace trace;
extern Score *paramBase[];
extern int paramLen[];
extern const char *paramName[];
extern int numParamBlocks;
int traceIndex(const Score *s);
#endif

#endif
