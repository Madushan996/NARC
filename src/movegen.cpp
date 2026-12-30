#include "board.h"

static inline void addPromos(MoveList &list, int from, int to, bool cap)
{
    int base = cap ? PROMO_NC : PROMO_N;
    list.add(makeMove(from, to, base + 3));
    list.add(makeMove(from, to, base));
    list.add(makeMove(from, to, base + 2));
    list.add(makeMove(from, to, base + 1));
}

static void pawnMoves(const Board &b, MoveList &list, bool quiets)
{
    int us = b.side, them = us ^ 1;
    U64 pawns = b.bb(us, PAWN);
    U64 empty = ~b.occ[BOTH];
    U64 enemy = b.occ[them];
    U64 promoRank = us == WHITE ? rankBB[7] : rankBB[0];
    U64 thirdRank = us == WHITE ? rankBB[2] : rankBB[5];
    int up = us == WHITE ? 8 : -8;

    U64 single = us == WHITE ? (pawns << 8) & empty : (pawns >> 8) & empty;
    U64 dbl = us == WHITE ? ((single & thirdRank) << 8) & empty : ((single & thirdRank) >> 8) & empty;

    U64 promo = single & promoRank;
    while (promo) {
        int to = popLsb(promo);
        if (quiets) addPromos(list, to - up, to, false);
        else list.add(makeMove(to - up, to, PROMO_Q));
    }
    if (quiets) {
        U64 s = single & ~promoRank;
        while (s) {
            int to = popLsb(s);
            list.add(makeMove(to - up, to, QUIET));
        }
        while (dbl) {
            int to = popLsb(dbl);
            list.add(makeMove(to - 2 * up, to, DOUBLE_PUSH));
        }
    }

    U64 p = pawns;
    while (p) {
        int from = popLsb(p);
        U64 att = pawnAttacks[us][from] & enemy;
        while (att) {
            int to = popLsb(att);
            if (BIT(to) & promoRank) {
                if (quiets) addPromos(list, from, to, true);
                else list.add(makeMove(from, to, PROMO_QC));
            }
            else list.add(makeMove(from, to, CAPTURE));
        }
        if (b.ep != NO_SQ && (pawnAttacks[us][from] & BIT(b.ep)))
            list.add(makeMove(from, b.ep, EP_CAPTURE));
    }
}

static void pieceMoves(const Board &b, MoveList &list, bool quiets)
{
    int us = b.side;
    U64 enemy = b.occ[us ^ 1];
    U64 targets = quiets ? ~b.occ[us] : enemy;

    for (int pt = KNIGHT; pt <= KING; pt++) {
        U64 pcs = b.bb(us, pt);
        while (pcs) {
            int from = popLsb(pcs);
            U64 att;
            switch (pt) {
                case KNIGHT: att = knightAttacks[from]; break;
                case BISHOP: att = bishopAttacks(from, b.occ[BOTH]); break;
                case ROOK:   att = rookAttacks(from, b.occ[BOTH]); break;
                case QUEEN:  att = queenAttacks(from, b.occ[BOTH]); break;
                default:     att = kingAttacks[from]; break;
            }
            att &= targets;
            while (att) {
                int to = popLsb(att);
                list.add(makeMove(from, to, (BIT(to) & enemy) ? CAPTURE : QUIET));
            }
        }
    }
}

static void castleMoves(const Board &b, MoveList &list)
{
    U64 o = b.occ[BOTH];
    if (b.side == WHITE) {
        if ((b.castle & WKCA) && !(o & (BIT(F1) | BIT(G1)))
            && !b.attacked(E1, BLACK) && !b.attacked(F1, BLACK))
            list.add(makeMove(E1, G1, KING_CASTLE));
        if ((b.castle & WQCA) && !(o & (BIT(B1) | BIT(C1) | BIT(D1)))
            && !b.attacked(E1, BLACK) && !b.attacked(D1, BLACK))
            list.add(makeMove(E1, C1, QUEEN_CASTLE));
    } else {
        if ((b.castle & BKCA) && !(o & (BIT(F8) | BIT(G8)))
            && !b.attacked(E8, WHITE) && !b.attacked(F8, WHITE))
            list.add(makeMove(E8, G8, KING_CASTLE));
        if ((b.castle & BQCA) && !(o & (BIT(B8) | BIT(C8) | BIT(D8)))
            && !b.attacked(E8, WHITE) && !b.attacked(D8, WHITE))
            list.add(makeMove(E8, C8, QUEEN_CASTLE));
    }
}

void genMoves(const Board &b, MoveList &list)
{
    list.count = 0;
    pawnMoves(b, list, true);
    pieceMoves(b, list, true);
    castleMoves(b, list);
}

// captures + queen promos only (qsearch)
// underpromotions are ignored here, should be fine
void genCaptures(const Board &b, MoveList &list)
{
    list.count = 0;
    pawnMoves(b, list, false);
    pieceMoves(b, list, false);
}

// everything genCaptures doesnt give: quiet moves, castling, underpromotions
void genQuiets(const Board &b, MoveList &list)
{
    list.count = 0;
    int us = b.side;
    U64 pawns = b.bb(us, PAWN);
    U64 empty = ~b.occ[BOTH];
    U64 promoRank = us == WHITE ? rankBB[7] : rankBB[0];
    U64 thirdRank = us == WHITE ? rankBB[2] : rankBB[5];
    int up = us == WHITE ? 8 : -8;

    U64 single = us == WHITE ? (pawns << 8) & empty : (pawns >> 8) & empty;
    U64 dbl = us == WHITE ? ((single & thirdRank) << 8) & empty : ((single & thirdRank) >> 8) & empty;
    U64 s = single & ~promoRank;
    while (s) {
        int to = popLsb(s);
        list.add(makeMove(to - up, to, QUIET));
    }
    while (dbl) {
        int to = popLsb(dbl);
        list.add(makeMove(to - 2 * up, to, DOUBLE_PUSH));
    }
    U64 pr = single & promoRank;
    while (pr) {
        int to = popLsb(pr);
        for (int f = PROMO_N; f <= PROMO_R; f++) list.add(makeMove(to - up, to, f));
    }
    U64 p = pawns & (us == WHITE ? rankBB[6] : rankBB[1]);
    while (p) {
        int from = popLsb(p);
        U64 att = pawnAttacks[us][from] & b.occ[us ^ 1];
        while (att) {
            int to = popLsb(att);
            for (int f = PROMO_NC; f <= PROMO_RC; f++) list.add(makeMove(from, to, f));
        }
    }

    for (int pt = KNIGHT; pt <= KING; pt++) {
        U64 pcs = b.bb(us, pt);
        while (pcs) {
            int from = popLsb(pcs);
            U64 att;
            switch (pt) {
                case KNIGHT: att = knightAttacks[from]; break;
                case BISHOP: att = bishopAttacks(from, b.occ[BOTH]); break;
                case ROOK:   att = rookAttacks(from, b.occ[BOTH]); break;
                case QUEEN:  att = queenAttacks(from, b.occ[BOTH]); break;
                default:     att = kingAttacks[from]; break;
            }
            att &= empty;
            while (att) list.add(makeMove(from, popLsb(att), QUIET));
        }
    }
    castleMoves(b, list);
}

// is m a move genMoves could have made here? (for tt moves, which can be
// from a different position with the same 32 bits of key). king safety is
// still checked by make
bool pseudoLegal(const Board &b, Move m)
{
    if (m == NO_MOVE) return false;
    int from = fromSq(m), to = toSq(m), flag = moveFlag(m);
    int pc = b.sq[from], us = b.side;
    if (pc == EMPTY || PCOLOR(pc) != us) return false;

    if (flag == KING_CASTLE || flag == QUEEN_CASTLE) {
        MoveList l;
        l.count = 0;
        castleMoves(b, l);
        for (int i = 0; i < l.count; i++)
            if (l.moves[i] == m) return true;
        return false;
    }
    if (b.occ[us] & BIT(to)) return false;

    int pt = PTYPE(pc);
    if (flag == EP_CAPTURE)
        return pt == PAWN && to == b.ep && (pawnAttacks[us][from] & BIT(to));
    bool cap = isCapture(m);
    if (cap != ((b.occ[us ^ 1] & BIT(to)) != 0)) return false;

    if (pt == PAWN) {
        bool lastRank = BIT(to) & (us == WHITE ? rankBB[7] : rankBB[0]);
        if (isPromo(m) != lastRank) return false;
        int up = us == WHITE ? 8 : -8;
        if (cap) return (pawnAttacks[us][from] & BIT(to)) != 0;
        if (flag == DOUBLE_PUSH)
            return to == from + 2 * up && (BIT(from) & (us == WHITE ? rankBB[1] : rankBB[6]))
                   && !(b.occ[BOTH] & BIT(from + up));
        return to == from + up;
    }
    if (isPromo(m) || flag == DOUBLE_PUSH) return false;

    U64 att;
    switch (pt) {
        case KNIGHT: att = knightAttacks[from]; break;
        case BISHOP: att = bishopAttacks(from, b.occ[BOTH]); break;
        case ROOK:   att = rookAttacks(from, b.occ[BOTH]); break;
        case QUEEN:  att = queenAttacks(from, b.occ[BOTH]); break;
        default:     att = kingAttacks[from]; break;
    }
    return (att & BIT(to)) != 0;
}
