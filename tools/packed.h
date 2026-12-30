#ifndef PACKED_H
#define PACKED_H

// 32 byte position record used by datagen / tuner / trainer

#include "../src/board.h"

struct PackedPos {
    U64 occ;
    uint8_t pcs[16];   // 4 bits per piece, in the order of the occ bits (lsb first)
    int16_t score;     // white pov, from our own search
    uint8_t result;    // 0 = black won, 1 = draw, 2 = white won
    uint8_t stm;
    uint8_t pad[4];
};

static_assert(sizeof(PackedPos) == 32, "PackedPos size");

inline void packPos(const Board &b, int whiteScore, PackedPos &p)
{
    memset(&p, 0, sizeof(p));
    p.occ = b.occ[BOTH];
    U64 o = p.occ;
    int i = 0;
    while (o) {
        int s = popLsb(o);
        p.pcs[i / 2] |= b.sq[s] << ((i & 1) * 4);
        i++;
    }
    p.score = (int16_t)whiteScore;
    p.stm = (uint8_t)b.side;
}

// only fills the board part, castling / ep are lost (dont matter for eval)
inline void unpackPos(const PackedPos &p, Board &b)
{
    b.clear();
    std::string fen;
    int board[64];
    for (int s = 0; s < 64; s++) board[s] = EMPTY;
    U64 o = p.occ;
    int i = 0;
    while (o) {
        int s = popLsb(o);
        board[s] = (p.pcs[i / 2] >> ((i & 1) * 4)) & 15;
        i++;
    }
    const char *chars = "PNBRQKpnbrqk";
    for (int r = 7; r >= 0; r--) {
        int empty = 0;
        for (int f = 0; f < 8; f++) {
            int pc = board[r * 8 + f];
            if (pc == EMPTY) { empty++; continue; }
            if (empty) { fen += char('0' + empty); empty = 0; }
            fen += chars[pc];
        }
        if (empty) fen += char('0' + empty);
        if (r) fen += '/';
    }
    fen += p.stm == WHITE ? " w - - 0 1" : " b - - 0 1";
    b.setFen(fen);
}

#endif
