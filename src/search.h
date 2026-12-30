#ifndef SEARCH_H
#define SEARCH_H

#include "board.h"
#include <atomic>

struct SearchLimits {
    int time[2];
    int inc[2];
    int movestogo;
    int movetime;
    int depth;
    U64 nodes;
    bool infinite;

    SearchLimits() { reset(); }
    void reset() {
        time[0] = time[1] = -1;
        inc[0] = inc[1] = 0;
        movestogo = 0;
        movetime = -1;
        depth = MAX_PLY - 1;
        nodes = 0;
        infinite = false;
    }
};

extern std::atomic<bool> stopFlag;
extern int moveOverhead;

void initSearch();
void clearHistory();
void setThreads(int n);   // lazy smp, 1 = the plain single thread search
Move think(Board &b, const SearchLimits &lim, bool printInfo = true);
U64 lastSearchNodes();
int lastSearchScore();   // stm pov, from the last finished iteration

#endif
