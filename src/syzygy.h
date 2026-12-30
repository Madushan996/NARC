#ifndef SYZYGY_H
#define SYZYGY_H

#include "board.h"
#include <string>

// syzygy tablebases, through Fathom (src/fathom). in the search a WDL probe right
// after a capture or pawn move (fathom wants the fifty move counter at 0 for that),
// at the root a DTZ probe that picks a move which keeps the result and makes progress.
// cursed wins and blessed losses (only won/lost without the 50 move rule) are draws

enum { WDL_FAIL = -1, WDL_LOSS = 0, WDL_BLESSED = 1, WDL_DRAW = 2, WDL_CURSED = 3, WDL_WIN = 4 };

int tbInit(const std::string &path);   // ";" between folders on windows. returns the biggest piece count found
int tbLargest();
extern int tbProbeLimit;               // SyzygyProbeLimit, no probing with more pieces than this

bool tbInRange(const Board &b);
int tbProbeWdl(const Board &b);
bool tbProbeRoot(Board &b, Move &m, int &score);

#endif
