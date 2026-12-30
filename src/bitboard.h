#ifndef BITBOARD_H
#define BITBOARD_H

#include "types.h"

extern U64 pawnAttacks[2][64];
extern U64 knightAttacks[64];
extern U64 kingAttacks[64];

extern U64 fileBB[8];
extern U64 rankBB[8];
extern U64 adjFiles[8];
extern U64 passedMask[2][64];
extern U64 forwardMask[2][64];   // squares in front on same file
extern U64 kingZone[2][64];
extern int distTable[64][64];

#define BIT(sq) (1ULL << (sq))

inline int popcount(U64 b) { return __builtin_popcountll(b); }
inline int lsb(U64 b) { return __builtin_ctzll(b); }
inline int msb(U64 b) { return 63 - __builtin_clzll(b); }
inline int popLsb(U64 &b) {
    int s = __builtin_ctzll(b);
    b &= b - 1;
    return s;
}
inline bool moreThanOne(U64 b) { return b & (b - 1); }

U64 bishopAttacks(int sq, U64 occ);
U64 rookAttacks(int sq, U64 occ);
inline U64 queenAttacks(int sq, U64 occ) { return bishopAttacks(sq, occ) | rookAttacks(sq, occ); }

void initBitboards();
void printBB(U64 b);

#endif
