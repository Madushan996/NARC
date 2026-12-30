#include "board.h"
#include <cstdio>
#include <sstream>
#include <iostream>
#include <chrono>
#include <algorithm>

U64 zobPiece[12][64];
U64 zobSide;
U64 zobCastle[16];
U64 zobEp[8];

const int seeValue[6] = { 100, 320, 330, 500, 950, 20000 };

static const char *pieceChars = "PNBRQKpnbrqk.";

static int castleMask[64];

void initZobrist()
{
    U64 s = 1070372ULL;
    auto next = [&]() {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        return s;
    };
    for (int p = 0; p < 12; p++)
        for (int i = 0; i < 64; i++)
            zobPiece[p][i] = next();
    zobSide = next();
    for (int i = 0; i < 16; i++) zobCastle[i] = next();
    for (int i = 0; i < 8; i++) zobEp[i] = next();

    for (int i = 0; i < 64; i++) castleMask[i] = 15;
    castleMask[A1] = 15 & ~WQCA;
    castleMask[H1] = 15 & ~WKCA;
    castleMask[E1] = 15 & ~(WKCA | WQCA);
    castleMask[A8] = 15 & ~BQCA;
    castleMask[H8] = 15 & ~BKCA;
    castleMask[E8] = 15 & ~(BKCA | BQCA);
    initCuckoo();
}

// cuckoo table of every reversible piece move (key difference -> squares), for
// spotting a repetition one move before it happens. Marcel van Kervinck's method,
// AngrySanta does the same. needs the attack tables, so initBitboards() goes first
static U64 cuckooKey[8192];
static int cuckooFrom[8192], cuckooTo[8192];

static inline int cuckoo1(U64 k) { return (int)(k & 8191); }
static inline int cuckoo2(U64 k) { return (int)((k >> 20) & 8191); }

static U64 pieceAttacksEmpty(int pt, int s)
{
    switch (pt) {
    case KNIGHT: return knightAttacks[s];
    case BISHOP: return bishopAttacks(s, 0);
    case ROOK: return rookAttacks(s, 0);
    case QUEEN: return queenAttacks(s, 0);
    default: return kingAttacks[s];
    }
}

void initCuckoo()
{
    memset(cuckooKey, 0, sizeof(cuckooKey));
    int count = 0;
    for (int p = 0; p < 12; p++) {
        if (PTYPE(p) == PAWN) continue;
        for (int a = 0; a < 64; a++)
            for (int b = a + 1; b < 64; b++) {
                if (!(pieceAttacksEmpty(PTYPE(p), a) & BIT(b))) continue;
                U64 k = zobPiece[p][a] ^ zobPiece[p][b] ^ zobSide;
                int from = a, to = b;
                int i = cuckoo1(k);
                while (true) {
                    std::swap(cuckooKey[i], k);
                    std::swap(cuckooFrom[i], from);
                    std::swap(cuckooTo[i], to);
                    if (!k) break;
                    i = i == cuckoo1(k) ? cuckoo2(k) : cuckoo1(k);
                }
                count++;
            }
    }
    (void)count;   // 3668
}

// squares strictly between two squares on a line, 0 if they arent on one
static U64 between(int a, int b)
{
    if (rookAttacks(a, 0) & BIT(b)) return rookAttacks(a, BIT(b)) & rookAttacks(b, BIT(a));
    if (bishopAttacks(a, 0) & BIT(b)) return bishopAttacks(a, BIT(b)) & bishopAttacks(b, BIT(a));
    return 0;
}

// can the side to move get back to a position from earlier in the search with one
// reversible move? then it can force the repetition and this node is worth at least a draw
bool Board::upcomingRepetition(int ply) const
{
    int end = std::min(fifty, ply - 1);
    if (end < 3) return false;
    for (int i = 3; i <= end; i += 2) {
        U64 diff = key ^ keyHistory[hply - i];
        int j = cuckoo1(diff);
        if (cuckooKey[j] != diff) {
            j = cuckoo2(diff);
            if (cuckooKey[j] != diff) continue;
        }
        int a = cuckooFrom[j], b = cuckooTo[j];
        if (between(a, b) & occ[BOTH]) continue;
        int p = sq[a] != EMPTY ? sq[a] : sq[b];
        if (p != EMPTY && PCOLOR(p) == side) return true;
    }
    return false;
}

void Board::clear()
{
    memset(pieces, 0, sizeof(pieces));
    memset(occ, 0, sizeof(occ));
    for (int i = 0; i < 64; i++) sq[i] = EMPTY;
    side = WHITE;
    castle = 0;
    ep = NO_SQ;
    fifty = 0;
    key = pawnKey = minorKey = npKey[0] = npKey[1] = 0;
    hply = 0;
    nnUpdate = false;
}

inline void Board::subKeys(int p, U64 z)
{
    int t = PTYPE(p);
    if (t == PAWN) {
        pawnKey ^= z;
        return;
    }
    npKey[PCOLOR(p)] ^= z;
    if (t == KNIGHT || t == BISHOP || t == KING) minorKey ^= z;
}

void Board::addPiece(int p, int s)
{
    pieces[p] |= BIT(s);
    occ[PCOLOR(p)] |= BIT(s);
    occ[BOTH] |= BIT(s);
    sq[s] = p;
    key ^= zobPiece[p][s];
    subKeys(p, zobPiece[p][s]);
    if (nnUpdate) {
        NNDirty &d = dirty[hply];
        d.pc[d.n] = p; d.from[d.n] = NO_SQ; d.to[d.n] = s; d.n++;
    }
}

void Board::removePiece(int p, int s)
{
    pieces[p] ^= BIT(s);
    occ[PCOLOR(p)] ^= BIT(s);
    occ[BOTH] ^= BIT(s);
    sq[s] = EMPTY;
    key ^= zobPiece[p][s];
    subKeys(p, zobPiece[p][s]);
    if (nnUpdate) {
        NNDirty &d = dirty[hply];
        d.pc[d.n] = p; d.from[d.n] = s; d.to[d.n] = NO_SQ; d.n++;
    }
}

void Board::movePiece(int p, int from, int to)
{
    U64 ft = BIT(from) | BIT(to);
    pieces[p] ^= ft;
    occ[PCOLOR(p)] ^= ft;
    occ[BOTH] ^= ft;
    sq[from] = EMPTY;
    sq[to] = p;
    key ^= zobPiece[p][from] ^ zobPiece[p][to];
    subKeys(p, zobPiece[p][from] ^ zobPiece[p][to]);
    if (nnUpdate) {
        NNDirty &d = dirty[hply];
        d.pc[d.n] = p; d.from[d.n] = from; d.to[d.n] = to; d.n++;
    }
}

U64 Board::computeKey() const
{
    U64 k = 0;
    for (int i = 0; i < 64; i++)
        if (sq[i] != EMPTY) k ^= zobPiece[sq[i]][i];
    if (side == BLACK) k ^= zobSide;
    k ^= zobCastle[castle];
    if (ep != NO_SQ) k ^= zobEp[FILE_OF(ep)];
    return k;
}

bool Board::setFen(const std::string &fen)
{
    clear();
    std::istringstream ss(fen);
    std::string placement, stm, cas, eps;
    int halfm = 0, fullm = 1;
    ss >> placement >> stm >> cas >> eps;
    if (!(ss >> halfm)) halfm = 0;
    ss >> fullm;

    int r = 7, f = 0;
    for (char c : placement) {
        if (c == '/') { r--; f = 0; }
        else if (c >= '1' && c <= '8') f += c - '0';
        else {
            const char *p = strchr(pieceChars, c);
            if (!p || f > 7 || r < 0) return false;
            addPiece((int)(p - pieceChars), r * 8 + f);
            f++;
        }
    }
    side = (stm == "b") ? BLACK : WHITE;
    for (char c : cas) {
        if (c == 'K') castle |= WKCA;
        else if (c == 'Q') castle |= WQCA;
        else if (c == 'k') castle |= BKCA;
        else if (c == 'q') castle |= BQCA;
    }
    if (eps.size() == 2 && eps[0] >= 'a' && eps[0] <= 'h')
        ep = (eps[1] - '1') * 8 + (eps[0] - 'a');
    // only keep ep square if a capture is actually possible
    if (ep != NO_SQ && !(pawnAttacks[side ^ 1][ep] & bb(side, PAWN)))
        ep = NO_SQ;
    fifty = halfm;
    key = computeKey();
    refreshAcc();
    return true;
}

std::string Board::getFen() const
{
    std::string s;
    for (int r = 7; r >= 0; r--) {
        int empty = 0;
        for (int f = 0; f < 8; f++) {
            int p = sq[r * 8 + f];
            if (p == EMPTY) empty++;
            else {
                if (empty) { s += char('0' + empty); empty = 0; }
                s += pieceChars[p];
            }
        }
        if (empty) s += char('0' + empty);
        if (r) s += '/';
    }
    s += side == WHITE ? " w " : " b ";
    if (!castle) s += "-";
    if (castle & WKCA) s += "K";
    if (castle & WQCA) s += "Q";
    if (castle & BKCA) s += "k";
    if (castle & BQCA) s += "q";
    s += " ";
    if (ep == NO_SQ) s += "-";
    else { s += char('a' + FILE_OF(ep)); s += char('1' + RANK_OF(ep)); }
    s += " " + std::to_string(fifty) + " 1";
    return s;
}

void Board::print() const
{
    for (int r = 7; r >= 0; r--) {
        printf("%d  ", r + 1);
        for (int f = 0; f < 8; f++)
            printf("%c ", pieceChars[sq[r * 8 + f]]);
        printf("\n");
    }
    printf("\n   a b c d e f g h\n\n");
    printf("fen: %s\n", getFen().c_str());
    printf("key: %016llx\n", (unsigned long long)key);
}

bool Board::attacked(int s, int by) const
{
    if (pawnAttacks[by ^ 1][s] & bb(by, PAWN)) return true;
    if (knightAttacks[s] & bb(by, KNIGHT)) return true;
    if (kingAttacks[s] & bb(by, KING)) return true;
    U64 bq = bb(by, BISHOP) | bb(by, QUEEN);
    if (bq && (bishopAttacks(s, occ[BOTH]) & bq)) return true;
    U64 rq = bb(by, ROOK) | bb(by, QUEEN);
    if (rq && (rookAttacks(s, occ[BOTH]) & rq)) return true;
    return false;
}

U64 Board::attackersTo(int s, U64 o) const
{
    return (pawnAttacks[BLACK][s] & pieces[WP])
         | (pawnAttacks[WHITE][s] & pieces[BP])
         | (knightAttacks[s] & (pieces[WN] | pieces[BN]))
         | (kingAttacks[s] & (pieces[WK] | pieces[BK]))
         | (bishopAttacks(s, o) & (pieces[WB] | pieces[BB] | pieces[WQ] | pieces[BQ]))
         | (rookAttacks(s, o) & (pieces[WR] | pieces[BR] | pieces[WQ] | pieces[BQ]));
}

void Board::refreshAcc()
{
    nnUpdate = nnLoaded;
    if (!nnLoaded) return;
    nnRefresh(acc[hply], sq);
    accOk[hply][0] = accOk[hply][1] = true;
}

// accumulators are lazy, make() only writes down what moved. here we go back
// to the last ply that was done and apply everything since then
void Board::updateAcc() const
{
    for (int c = 0; c < 2; c++) {
        if (accOk[hply][c]) continue;
        int ksq = kingSq(c);
        int kpc = c == WHITE ? WK : BK;
        NNView v = nnView(c, ksq);

        int j = hply;
        bool full = false;
        while (!full && !accOk[j][c]) {
            const NNDirty &d = dirty[j];
            for (int k = 0; k < d.n; k++)
                if (d.pc[k] == kpc && (nnView(c, d.from[k]).key != v.key || nnView(c, d.to[k]).key != v.key))
                    full = true;   // king changed bucket somewhere on the way
            if (--j < 0) full = true;
        }
        if (full) {
            nnRefreshCached(*nnc, acc[hply], c, pieces, ksq);
            accOk[hply][c] = true;
            continue;
        }

        NNRow adds[64], subs[64];
        int na = 0, ns = 0, nap = 0, nsp = 0;
        for (int i = j + 1; i <= hply && na < 60 && ns < 60; i++) {
            if (i == hply) nap = na, nsp = ns;
            const NNDirty &d = dirty[i];
            for (int k = 0; k < d.n; k++) {
                if (d.from[k] != NO_SQ) subs[ns++] = nnRow(c, v, d.pc[k], d.from[k]);
                if (d.to[k] != NO_SQ) adds[na++] = nnRow(c, v, d.pc[k], d.to[k]);
            }
        }
        if (na >= 60 || ns >= 60)   // really long way back, cant happen in search but whatever
            nnRefreshCached(*nnc, acc[hply], c, pieces, ksq);
        else if (j < hply - 1 && nap) {
            // the parent was skipped, its other children need it too
            nnApply(acc[hply - 1].v[c], acc[j].v[c], adds, nap, subs, nsp);
            nnApply(acc[hply].v[c], acc[hply - 1].v[c], adds + nap, na - nap, subs + nsp, ns - nsp);
            accOk[hply - 1][c] = true;
        } else
            nnApply(acc[hply].v[c], acc[j].v[c], adds, na, subs, ns);
        accOk[hply][c] = true;
    }
}

bool Board::make(Move m)
{
    int from = fromSq(m), to = toSq(m), flag = moveFlag(m);
    int p = sq[from];

    Undo &u = hist[hply];
    u.castle = castle;
    u.ep = ep;
    u.fifty = fifty;
    u.key = key;
    u.captured = EMPTY;
    keyHistory[hply] = key;
    hply++;
    dirty[hply].n = 0;
    accOk[hply][0] = accOk[hply][1] = false;

    if (ep != NO_SQ) key ^= zobEp[FILE_OF(ep)];
    ep = NO_SQ;
    fifty++;

    if (flag == EP_CAPTURE) {
        u.captured = side == WHITE ? BP : WP;
        removePiece(u.captured, side == WHITE ? to - 8 : to + 8);
    } else if (isCapture(m)) {
        u.captured = sq[to];
        removePiece(u.captured, to);
        fifty = 0;
    }

    if (isPromo(m)) {
        removePiece(p, from);
        addPiece(side * 6 + promoPiece(m), to);
    } else
        movePiece(p, from, to);

    if (PTYPE(p) == PAWN) {
        fifty = 0;
        if (flag == DOUBLE_PUSH) {
            int e = side == WHITE ? from + 8 : from - 8;
            if (pawnAttacks[side][e] & bb(side ^ 1, PAWN)) {
                ep = e;
                key ^= zobEp[FILE_OF(ep)];
            }
        }
    }
    else if (flag == KING_CASTLE) {
        if (side == WHITE) movePiece(WR, H1, F1);
        else movePiece(BR, H8, F8);
    }
    else if (flag == QUEEN_CASTLE) {
        if (side == WHITE) movePiece(WR, A1, D1);
        else movePiece(BR, A8, D8);
    }

    key ^= zobCastle[castle];
    castle &= castleMask[from] & castleMask[to];
    key ^= zobCastle[castle];

    side ^= 1;
    key ^= zobSide;

    // assert(key == computeKey());
    if (attacked(kingSq(side ^ 1), side)) {
        unmake(m);
        return false;
    }
    return true;
}

void Board::unmake(Move m)
{
    hply--;
    Undo &u = hist[hply];
    side ^= 1;
    bool nn = nnUpdate;
    nnUpdate = false;    // the accumulator at hply is still the old one

    int from = fromSq(m), to = toSq(m), flag = moveFlag(m);

    if (isPromo(m)) {
        removePiece(sq[to], to);
        addPiece(side * 6 + PAWN, from);
    } else
        movePiece(sq[to], to, from);

    if (flag == EP_CAPTURE)
        addPiece(u.captured, side == WHITE ? to - 8 : to + 8);
    else if (u.captured != EMPTY)
        addPiece(u.captured, to);

    if (flag == KING_CASTLE) {
        if (side == WHITE) movePiece(WR, F1, H1);
        else movePiece(BR, F8, H8);
    } else if (flag == QUEEN_CASTLE) {
        if (side == WHITE) movePiece(WR, D1, A1);
        else movePiece(BR, D8, A8);
    }

    castle = u.castle;
    ep = u.ep;
    fifty = u.fifty;
    key = u.key;
    nnUpdate = nn;
}

void Board::makeNull()
{
    Undo &u = hist[hply];
    u.castle = castle;
    u.ep = ep;
    u.fifty = fifty;
    u.key = key;
    u.captured = EMPTY;
    keyHistory[hply] = key;
    hply++;
    dirty[hply].n = 0;
    accOk[hply][0] = accOk[hply][1] = false;

    if (ep != NO_SQ) key ^= zobEp[FILE_OF(ep)];
    ep = NO_SQ;
    fifty = 0;
    side ^= 1;
    key ^= zobSide;
}

void Board::unmakeNull()
{
    hply--;
    Undo &u = hist[hply];
    side ^= 1;
    ep = u.ep;
    fifty = u.fifty;
    key = u.key;
}

// 2-fold anywhere counts, simpler than checking for 3-fold before the root
// Adapted from NARC Singularity 6.1 Position::is_repetition.
// A null move resets fifty in Sentry. Only collapse cycles strictly inside the tree.
bool Board::isRepetition(int ply) const
{
    int matches = 0;
    const int limit = std::min(hply, fifty);
    for (int back = 4; back <= limit; back += 2) {
        if (keyHistory[hply - back] != key) continue;
        if (back < ply || ++matches == 2) return true;
    }
    return false;
}

bool Board::isDraw(int ply)
{
    if (fifty >= 100 && ply) {
        if (!inCheck()) return true;
        // Checkmate ends the game before the fifty-move claim.
        MoveList replies;
        genMoves(*this, replies);
        for (int i = 0; i < replies.count; ++i) {
            Move m = replies.moves[i];
            if (!make(m)) continue;
            unmake(m);
            return true;
        }
        return false;
    }
    if (isRepetition(ply)) return true;

    // K+B+rook pawn vs K. A wrong-colored bishop cannot evict the
    // defending king from the promotion square. Only count a direct
    // approach when the defender can legally occupy it this turn.
    if ((pieces[WP] | pieces[BP]) && (pieces[WB] | pieces[BB])
        && popcount(occ[BOTH]) == 4) {
        const int us = pieces[WP] ? WHITE : BLACK;
        const int file = lsb(bb(us, PAWN)) & 7;
        if ((file == 0 || file == 7) && bb(us, BISHOP)) {
            const int corner = (us == WHITE ? A8 : A1) + file;
            const int bishop = lsb(bb(us, BISHOP));
            const int diff = corner ^ bishop;
            if ((diff ^ (diff >> 3)) & 1) {
                const int defender = kingSq(us ^ 1);
                if (defender == corner || (side != us &&
                    (kingAttacks[corner] & bb(side, KING)) && !attacked(corner, us)))
                    return true;
            }
        }
    }

    // insufficent material, only the very obvious cases
    if (pieces[WP] | pieces[BP] | pieces[WR] | pieces[BR] | pieces[WQ] | pieces[BQ])
        return false;
    int minors = popcount(occ[BOTH]) - 2;
    return minors <= 1;
}

bool Board::nonPawnMaterial(int c) const
{
    return (occ[c] & ~bb(c, PAWN) & ~bb(c, KING)) != 0;
}

// static exchange, swap list version from cpw
// TODO: doesnt handle promotions or pins
int Board::see(Move m) const
{
    int from = fromSq(m), to = toSq(m);
    int gain[32], d = 0;

    if (moveFlag(m) == KING_CASTLE || moveFlag(m) == QUEEN_CASTLE)
        return 0;

    U64 o = occ[BOTH];
    int attacker = PTYPE(sq[from]);
    if (moveFlag(m) == EP_CAPTURE) {
        gain[0] = seeValue[PAWN];
        o ^= BIT(side == WHITE ? to - 8 : to + 8);
    } else
        gain[0] = sq[to] == EMPTY ? 0 : seeValue[PTYPE(sq[to])];

    U64 diag = pieces[WB] | pieces[BB] | pieces[WQ] | pieces[BQ];
    U64 straight = pieces[WR] | pieces[BR] | pieces[WQ] | pieces[BQ];
    U64 attackers = attackersTo(to, o);
    U64 fromBB = BIT(from);
    int stm = side;

    do {
        d++;
        gain[d] = seeValue[attacker] - gain[d - 1];
        if (std::max(-gain[d - 1], gain[d]) < 0)
            break;
        attackers ^= fromBB;
        o ^= fromBB;
        attackers |= (bishopAttacks(to, o) & diag) | (rookAttacks(to, o) & straight);
        attackers &= o;
        stm ^= 1;

        fromBB = 0;
        U64 mine = attackers & occ[stm];
        for (int pt = PAWN; pt <= KING; pt++) {
            U64 x = mine & pieces[stm * 6 + pt];
            if (x) {
                fromBB = x & -x;
                attacker = pt;
                break;
            }
        }
    } while (fromBB);

    while (--d)
        gain[d - 1] = -std::max(-gain[d - 1], gain[d]);
    return gain[0];
}

std::string moveToStr(Move m)
{
    if (m == NO_MOVE) return "0000";
    std::string s;
    s += char('a' + FILE_OF(fromSq(m)));
    s += char('1' + RANK_OF(fromSq(m)));
    s += char('a' + FILE_OF(toSq(m)));
    s += char('1' + RANK_OF(toSq(m)));
    if (isPromo(m)) s += "nbrq"[promoPiece(m) - KNIGHT];
    return s;
}

Move parseMove(Board &b, const std::string &s)
{
    MoveList list;
    list.count = 0;
    genMoves(b, list);
    for (int i = 0; i < list.count; i++)
        if (moveToStr(list.moves[i]) == s)
            return list.moves[i];
    return NO_MOVE;
}

U64 perft(Board &b, int depth)
{
    if (depth == 0) return 1;
    MoveList list;
    list.count = 0;
    genMoves(b, list);
    U64 n = 0;
    for (int i = 0; i < list.count; i++) {
        if (!b.make(list.moves[i])) continue;
        n += perft(b, depth - 1);
        b.unmake(list.moves[i]);
    }
    return n;
}

void perftDivide(Board &b, int depth)
{
    auto t0 = std::chrono::steady_clock::now();
    MoveList list;
    list.count = 0;
    genMoves(b, list);
    U64 total = 0;
    for (int i = 0; i < list.count; i++) {
        if (!b.make(list.moves[i])) continue;
        U64 n = perft(b, depth - 1);
        b.unmake(list.moves[i]);
        printf("%s: %llu\n", moveToStr(list.moves[i]).c_str(), (unsigned long long)n);
        total += n;
    }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    printf("\nNodes: %llu\nTime: %lld ms\n", (unsigned long long)total, (long long)ms);
    fflush(stdout);
}
