#include "search.h"
#include "eval.h"
#include "tt.h"
#include "tune.h"
#include "syzygy.h"
#include <cstdio>
#include <cmath>
#include <chrono>
#include <algorithm>
#include <thread>
#include <vector>

std::atomic<bool> stopFlag(false);
int moveOverhead = 50;

// Keep late search bounds separate without changing the repetition key.
static inline U64 searchKey(const Board &b)
{
    return b.fifty < 80 ? b.key : b.key ^ (0x9e3779b97f4a7c15ULL * b.fifty);
}

struct Stack {
    int staticEval;
    Move move;
    int pieceTo;      // piece*64+to of the move made at this ply, -1 for null
    Move killers[2];
    Move excluded;
    U64 threats;      // squares the other side attacks
    int reduction;    // how much the move being searched from here was reduced
    int cutoffs;      // beta cutoffs found by the children of this ply
    int doubleExt;    // double (or more) extensions on the way here
    int moveCount;    // legal moves tried so far at this ply
    int ply;
};

// set up by think() before any thread starts, read only after that
static bool timeLimited;
static long long startTime, softLimit, hardLimit;
static U64 nodeLimit;
static std::atomic<bool> searchDone(false);   // main thread is finished, helpers stop too

static int lmr_table[64][64];

#ifdef SPSA
std::vector<TuneParam> &tuneParams()
{
    static std::vector<TuneParam> p;
    return p;
}
#endif
// 2026-12-21: ordering, search and time ideas from AngrySanta and Singularity (pawn history,
// threat escape ordering, cuckoo repetitions, eval uncertainty, hindsight depth, deeper/shallower
// re-search, triple extension, falling score time). vs the old search: +23.5 +/- 14.7 Elo,
// 680 games at 5+0.05, LLR 2.03 of 2.94 when it was stopped and accepted. bench 417263
//
// 2026-12-21 later: capture futility, capture history in ordering + the good capture test,
// qsearch fail-soft and evasion limit (AngrySanta). +7.2 +/- 8.9 over 1,600 games on modal
// (+11 over 160 at home), LLR 1.12 of 2.94, stopped and accepted. then syzygy and smp voting,
// which dont change the 1 thread search without tables. bench 414594
//
// then (7.1): low clock time safety, null move only at cut nodes with an eval gate, steeper
// malus, deeper bonus on big cutoffs, eval kept in the tt, tt cutoff rules, king-pawn
// correction. +3.9 +/- 8.9 over 1,600 games on modal, no time losses. bench 430721
//
// tried after 7.1 and dropped: finer lmr (1/1024 ply, capture table, AngrySanta extras), exact
// see with promotions and pins, RootWatch, three small ones. together -20.4 +/- 13.4 in 800
// games, saved in tools/var/p7. without the lmr part (tools/var/p8): -2.7 +/- 9.7 over
// 1,408 games, so the lmr was the -20 and the rest is no gain untuned. all of it left out
//
// defaults from SPSA, 2026-12-13: 6,400 pairs at 5+0.05 on UHO openings;
// SPRT vs the old values: +3.8 +/- 4.6 Elo over 6,144 games (budget ran out before a verdict)
SPSA_PARAM(rfpMargin, 70, 30, 120)
SPSA_PARAM(rfpImp, 20, 0, 120)
SPSA_PARAM(razBase, 218, 80, 400)
SPSA_PARAM(razMul, 229, 80, 400)
SPSA_PARAM(nmpEvalDiv, 192, 80, 400)
SPSA_PARAM(pcMargin, 188, 80, 320)
SPSA_PARAM(pcImp, 58, 0, 120)
SPSA_PARAM(futBase, 110, 40, 220)
SPSA_PARAM(futMul, 92, 40, 180)
SPSA_PARAM(histPrune, 2032, 500, 4500)
SPSA_PARAM(seeQuiet, 57, 20, 120)
SPSA_PARAM(seeCap, 36, 8, 64)
SPSA_PARAM(seDouble, 24, 5, 60)
SPSA_PARAM(seMul, 34, 12, 64)        // singular beta = ttScore - depth * seMul / 16
SPSA_PARAM(lmrBase, 74, 30, 130)     // lmr = lmrBase/100 + ln(d) ln(m) / (lmrDiv/100)
SPSA_PARAM(lmrDiv, 297, 200, 450)
SPSA_PARAM(lmrHistDiv, 5092, 2000, 12000)
SPSA_PARAM(bonusMul, 174, 80, 300)
SPSA_PARAM(bonusSub, 79, 0, 200)
SPSA_PARAM(bonusMax, 1717, 800, 3000)
// the moves that didnt cut get their own, steeper malus, AngrySanta's ratio to the bonus
SPSA_PARAM(malusMul, 290, 80, 350)
SPSA_PARAM(malusSub, 50, 0, 200)
SPSA_PARAM(malusMax, 1480, 600, 3000)
SPSA_PARAM(aspDelta, 12, 5, 30)
SPSA_PARAM(qsFut, 185, 60, 320)
SPSA_PARAM(cfutBase, 210, 80, 400)   // capture futility, from AngrySanta, untuned
SPSA_PARAM(cfutMul, 215, 100, 350)
// 7.4: retuned for Sentinel Plus with factorial screening (every switch random in every game
// pair, two rounds of 3,000 games at 8k nodes). changed from 7.3: rfpImp 61->20, seeCap 28->36,
// malusMul 220->260, razDepth 3->5, seMin 6->5, redPrune and ttSure on. vs 7.3: +37 (+17 to +57),
// 452 games at 3+0.03, SPRT [0, 10] passed. bench 452042
// the switches that are still off lost or showed nothing: swingHist -22, raiseCut 2 -18, iirOld -14
// 7.5: a third round from the 7.4 settings. changed from 7.4: lmpBase 3->4, pcRed 4->5, corrMul 16->20,
// malusMul 260->290, seMin 5->4, seMul 30->34. vs 7.4: +10 (0 to +21), 1551 games at 3+0.03,
// SPRT [0, 10] stopped without a verdict. bench 500195
SPSA_PARAM(chkExt, 0, 0, 2)          // check extension: 0 always, 1 only when see >= 0, 2 never
SPSA_PARAM(redPrune, 1, 0, 1)        // prune quiets by the depth they would be reduced to
SPSA_PARAM(rpFutBase, 130, 20, 300)
SPSA_PARAM(rpFutMul, 110, 40, 220)
SPSA_PARAM(rpSee, 32, 8, 60)
SPSA_PARAM(lmrMin, 3, 2, 4)
SPSA_PARAM(nmpBase, 3, 2, 6)
SPSA_PARAM(nmpAll, 0, 0, 1)          // null move at expected all nodes too
SPSA_PARAM(qsLate, 0, 0, 8)          // qsearch: captures looked at before the rest is skipped, 0 = all
SPSA_PARAM(swingHist, 0, 0, 64)      // history for the move that led here, from the eval swing
SPSA_PARAM(pvEase, 0, 0, 2)          // less reduction where a deep hash entry was on the pv
SPSA_PARAM(seMin, 4, 4, 8)
SPSA_PARAM(corrMul, 20, 0, 40)
SPSA_PARAM(tmSoft, 100, 50, 200)
SPSA_PARAM(rfpDepth, 8, 5, 14)
SPSA_PARAM(rfpWorse, 0, 0, 60)       // smaller margin when the last move made things worse for the other side
SPSA_PARAM(razDepth, 5, 1, 8)
SPSA_PARAM(lmpBase, 4, 1, 8)
SPSA_PARAM(ttSure, 350, 0, 800)        // trust a slightly too shallow hash bound that beats beta by this, 0 = off
SPSA_PARAM(iirOld, 0, 0, 1)          // a much shallower hash move doesnt count as having one
SPSA_PARAM(raiseCut, 1, 0, 3)        // plies taken off after a new best move in a pv node
SPSA_PARAM(qsDelta, 0, 0, 600)       // qsearch: skip a capture when even its victim + this misses alpha, 0 = off
SPSA_PARAM(rootHist, 0, 0, 8)        // weight of the quiet history kept for the first plies only
SPSA_PARAM(capLmr, 50, 20, 100)      // captures get this much of the quiet reduction, in %
SPSA_PARAM(cutR, 1, 0, 3)
SPSA_PARAM(killEase, 2, 0, 3)
SPSA_PARAM(negExt, 2, 1, 4)
SPSA_PARAM(pcRed, 5, 3, 6)
SPSA_PARAM(hindDn, 160, 40, 300)
const int CORR_MAX = 128 * 16;

struct CorrIdx {
    int pawn, np[2], minor, kp;
    int16_t *cont;
};

// one search thread. lazy smp: all of them search the same root with their own
// histories and only share the hash table, the main one (id 0) does the clock
// and gives the move
struct Worker {
    int id = 0;
    U64 nodes = 0;
    U64 tbHits = 0;
    int seldepth = 0;
    bool stopped = false;
    NNCache *nnc = nullptr;   // own eval caches, helpers only (main uses the boards)

    int history[2][2][2][64][64];   // [side][from attacked][to attacked][from][to]
    int16_t contHist[12 * 64][12 * 64];
    Move counterMove[12][64];
    int16_t capHist[12][64][6];     // [moved piece][to][captured type]
    int16_t nearRoot[4][4096];      // quiets by [ply][from, to], for this search only
    int16_t pawnHist[1024][12 * 64];   // quiets by pawn structure, [pawn key][piece*64+to]

    // static eval correction, in 1/16 cp. one table keyed by the pawns, one per
    // side by that sides pieces, one by minors+kings and one by the last two moves.
    // and one by pawns + both kings: Sentinel has a king-pawn side net, its mistakes
    // probably go by the same thing (idea from the Singularity plan, untested there)
    int16_t pawnCorr[2][16384];
    int16_t kpCorr[2][16384];
    int16_t npCorr[2][2][16384];
    int16_t minorCorr[2][16384];
    int16_t contCorr[12 * 64][12 * 64];

    Move pvTable[MAX_PLY + 1][MAX_PLY + 1];
    int pvLen[MAX_PLY + 1];

    Move rootBest;
    Move doneMove;       // best move, score and depth of the last finished iteration
    int doneScore, doneDepth;
    U64 rootNodes[64][64];
    int rootDepth;
    int escapeCount;
    int rootScore;
    int nmpMinPly;

    ~Worker() { if (nnc) nnFreeCache(nnc); }
    void clear();
    void checkTime();
    int16_t &capEntry(const Board &b, Move m);
    CorrIdx corrIdx(const Board &b, Stack *ss);
    int corrected(const Board &b, const CorrIdx &c, int raw) const;
    void updateCorr(const Board &b, const CorrIdx &c, int depth, int diff);
    int &histEntry(int side, U64 threats, Move m);
    int quietScore(const Board &b, Stack *ss, Move m);
    void scoreQuiets(const Board &b, Stack *ss, MoveList &list);
    void scoreNoisy(const Board &b, MoveList &list, Move ttMove);
    void updateQuiets(const Board &b, Stack *ss, Move best, Move *quiets, int nQuiets, int bonus, int malus);
    int qsearch(Board &b, int alpha, int beta, int ply, Stack *ss);
    int search(Board &b, int alpha, int beta, int depth, int ply, Stack *ss, bool cutNode);
    void printInfo(int depth, int score);
    Move iterate(Board &b, const SearchLimits &lim, bool verbose);
};

static std::vector<Worker *> workers;

static U64 totalNodes()
{
    U64 n = 0;
    for (Worker *w : workers) n += w->nodes;
    return n;
}

static long long now()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

void initSearch()
{
    for (int d = 1; d < 64; d++)
        for (int m = 1; m < 64; m++)
            lmr_table[d][m] = (int)(lmrBase / 100.0 + log(d) * log(m) / (lmrDiv / 100.0));
}

void Worker::clear()
{
    memset(history, 0, sizeof(history));
    memset(contHist, 0, sizeof(contHist));
    memset(counterMove, 0, sizeof(counterMove));
    memset(pawnCorr, 0, sizeof(pawnCorr));
    memset(kpCorr, 0, sizeof(kpCorr));
    memset(npCorr, 0, sizeof(npCorr));
    memset(minorCorr, 0, sizeof(minorCorr));
    memset(contCorr, 0, sizeof(contCorr));
    memset(capHist, 0, sizeof(capHist));
    memset(pawnHist, 0, sizeof(pawnHist));
    memset(nearRoot, 0, sizeof(nearRoot));
}

void setThreads(int n)
{
    n = std::max(1, std::min(n, 256));
    while ((int)workers.size() > n) {
        delete workers.back();
        workers.pop_back();
    }
    while ((int)workers.size() < n) {
        Worker *w = new Worker;
        w->id = (int)workers.size();
        if (w->id > 0) w->nnc = nnNewCache();
        w->clear();
        workers.push_back(w);
    }
}

void clearHistory()
{
    if (workers.empty()) setThreads(1);
    for (Worker *w : workers) w->clear();
}

inline int16_t &Worker::capEntry(const Board &b, Move m)
{
    int victim = moveFlag(m) == EP_CAPTURE ? PAWN : PTYPE(b.sq[toSq(m)]);
    return capHist[b.sq[fromSq(m)]][toSq(m)][victim];
}

CorrIdx Worker::corrIdx(const Board &b, Stack *ss)
{
    CorrIdx c;
    c.pawn = (int)(b.pawnKey >> 50);
    c.np[WHITE] = (int)(b.npKey[WHITE] >> 50);
    c.np[BLACK] = (int)(b.npKey[BLACK] >> 50);
    c.minor = (int)(b.minorKey >> 50);
    c.kp = (int)((b.pawnKey ^ zobPiece[WK][b.kingSq(WHITE)] ^ zobPiece[BK][b.kingSq(BLACK)]) >> 50);
    c.cont = ((ss - 1)->pieceTo >= 0 && (ss - 2)->pieceTo >= 0) ? &contCorr[(ss - 2)->pieceTo][(ss - 1)->pieceTo] : nullptr;
    return c;
}

// Scale estimates only, never a searched mate or tablebase result.
// Follow Sentry's normal taper to 60 halfmoves, then reach zero at 100.
static int searchEval(const Board &b, int value)
{
    if (b.fifty <= 60) return clockEval(b, value);
    return value * std::max(0, 100 - b.fifty) * 7 / 400;
}

inline int Worker::corrected(const Board &b, const CorrIdx &c, int raw) const
{
    int us = b.side;
    int sum = 48 * pawnCorr[us][c.pawn] + 32 * npCorr[us][0][c.np[0]] + 32 * npCorr[us][1][c.np[1]]
            + 24 * minorCorr[us][c.minor] + 24 * kpCorr[us][c.kp] + (c.cont ? 24 * *c.cont : 0);
    int v = raw + sum / 16 * corrMul / (128 * 16);
    return std::max(-MATE_IN_MAX + 1, std::min(MATE_IN_MAX - 1, v));
}

void Worker::updateCorr(const Board &b, const CorrIdx &c, int depth, int diff)
{
    int target = std::max(-CORR_MAX, std::min(CORR_MAX, diff * 16));
    int w = std::min(depth * depth + 2 * depth + 1, 128);
    auto upd = [&](int16_t &e) { e = (int16_t)std::max(-CORR_MAX, std::min(CORR_MAX, (e * (512 - w) + target * w) / 512)); };
    int us = b.side;
    upd(pawnCorr[us][c.pawn]);
    upd(npCorr[us][0][c.np[0]]);
    upd(npCorr[us][1][c.np[1]]);
    upd(minorCorr[us][c.minor]);
    upd(kpCorr[us][c.kp]);
    if (c.cont) upd(*c.cont);
}

static U64 threatsOn(const Board &b)
{
    int them = b.side ^ 1;
    const U64 *p = b.pieces + them * 6;
    U64 occ = b.occ[BOTH], t = 0, x;
    x = p[PAWN];   while (x) t |= pawnAttacks[them][popLsb(x)];
    x = p[KNIGHT]; while (x) t |= knightAttacks[popLsb(x)];
    x = p[BISHOP] | p[QUEEN]; while (x) t |= bishopAttacks(popLsb(x), occ);
    x = p[ROOK] | p[QUEEN];   while (x) t |= rookAttacks(popLsb(x), occ);
    return t | kingAttacks[lsb(p[KING])];
}

// only worked out when a quiet move needs it, lots of nodes cut before that
static inline U64 threatsOf(const Board &b, Stack *ss)
{
    if (ss->threats == ~0ULL) ss->threats = threatsOn(b);
    return ss->threats;
}

inline int &Worker::histEntry(int side, U64 threats, Move m)
{
    int from = fromSq(m), to = toSq(m);
    return history[side][(threats >> from) & 1][(threats >> to) & 1][from][to];
}

static inline int statBonus(int depth) { return std::min(bonusMul * depth - bonusSub, bonusMax); }
static inline int statMalus(int depth) { return std::min(malusMul * depth - malusSub, malusMax); }

U64 lastSearchNodes() { return totalNodes(); }
int lastSearchScore() { return workers[0]->rootScore; }

void Worker::checkTime()
{
    if (stopFlag || searchDone) { stopped = true; return; }
    if (id > 0) return;   // the clock is the main threads job
    if (nodeLimit && totalNodes() >= nodeLimit) { stopped = true; return; }
    if (timeLimited && now() - startTime >= hardLimit)
        stopped = true;
}

static inline void updateStat(int &v, int bonus)
{
    v += bonus - v * abs(bonus) / 16384;
}
static inline void updateStat16(int16_t &v, int bonus)
{
    int x = v;
    x += bonus - x * abs(bonus) / 16384;
    v = (int16_t)x;
}

inline int Worker::quietScore(const Board &b, Stack *ss, Move m)
{
    int from = fromSq(m), to = toSq(m);
    int pt = b.sq[from] * 64 + to;
    int s = histEntry(b.side, threatsOf(b, ss), m);
    if ((ss - 1)->pieceTo >= 0) s += contHist[(ss - 1)->pieceTo][pt];
    if ((ss - 2)->pieceTo >= 0) s += contHist[(ss - 2)->pieceTo][pt];
    if ((ss - 4)->pieceTo >= 0) s += contHist[(ss - 4)->pieceTo][pt] / 2;
    return s;
}

static inline int pawnIdx(const Board &b) { return (int)(b.pawnKey & 1023); }

// ordering of the quiets. the histories (main one and last move counted twice), plus two
// things they are slow to learn: getting a piece away from a cheaper attacker (or
// not putting it on one) and checks. idea from AngrySanta
void Worker::scoreQuiets(const Board &b, Stack *ss, MoveList &list)
{
    int them = b.side ^ 1;
    U64 occ = b.occ[BOTH], x;
    U64 byPawn = 0;
    x = b.bb(them, PAWN); while (x) byPawn |= pawnAttacks[them][popLsb(x)];
    U64 byMinor = byPawn;
    x = b.bb(them, KNIGHT); while (x) byMinor |= knightAttacks[popLsb(x)];
    x = b.bb(them, BISHOP); while (x) byMinor |= bishopAttacks(popLsb(x), occ);
    U64 byRook = byMinor;
    x = b.bb(them, ROOK); while (x) byRook |= rookAttacks(popLsb(x), occ);

    int ksq = b.kingSq(them);
    U64 diag = bishopAttacks(ksq, occ), straight = rookAttacks(ksq, occ);
    U64 checks[6] = { pawnAttacks[them][ksq], knightAttacks[ksq], diag, straight, diag | straight, 0 };
    int ph = pawnIdx(b);
    U64 threats = threatsOf(b, ss);

    for (int i = 0; i < list.count; i++) {
        Move m = list.moves[i];
        int from = fromSq(m), to = toSq(m);
        int p = b.sq[from], pt = p * 64 + to, type = PTYPE(p);
        int s = 2 * histEntry(b.side, threats, m) + pawnHist[ph][pt];
        if ((ss - 1)->pieceTo >= 0) s += 2 * contHist[(ss - 1)->pieceTo][pt];
        if ((ss - 2)->pieceTo >= 0) s += contHist[(ss - 2)->pieceTo][pt];
        if ((ss - 4)->pieceTo >= 0) s += contHist[(ss - 4)->pieceTo][pt];
        if ((ss - 6)->pieceTo >= 0) s += contHist[(ss - 6)->pieceTo][pt] / 2;

        U64 danger = type == QUEEN ? byRook : type == ROOK ? byMinor : type == KNIGHT || type == BISHOP ? byPawn : 0;
        int value = type == QUEEN ? 18000 : type == ROOK ? 14000 : 10000;
        if (danger & BIT(from)) s += value;
        if (danger & BIT(to)) s -= value;
        if (checks[type] & BIT(to)) s += 7000;
        if (rootHist && ss->ply < 4) s += rootHist * nearRoot[ss->ply][m & 4095];
        list.scores[i] = s;
    }
}

// a quiet move made a cutoff: reward it in every table and punish the quiets tried
// before it. the later ones were tried with less hope, so they get a bit less
void Worker::updateQuiets(const Board &b, Stack *ss, Move best, Move *quiets, int nQuiets, int bonus, int malus)
{
    U64 threats = threatsOf(b, ss);
    int ph = pawnIdx(b);
    auto upd = [&](Move m, int v) {
        int pt = b.sq[fromSq(m)] * 64 + toSq(m);
        updateStat(histEntry(b.side, threats, m), v);
        updateStat16(pawnHist[ph][pt], v);
        if (ss->ply < 4) updateStat16(nearRoot[ss->ply][m & 4095], v);
        if ((ss - 1)->pieceTo >= 0) updateStat16(contHist[(ss - 1)->pieceTo][pt], v);
        if ((ss - 2)->pieceTo >= 0) updateStat16(contHist[(ss - 2)->pieceTo][pt], v);
        if ((ss - 4)->pieceTo >= 0) updateStat16(contHist[(ss - 4)->pieceTo][pt], v / 2);
        if ((ss - 6)->pieceTo >= 0) updateStat16(contHist[(ss - 6)->pieceTo][pt], v / 2);
    };
    upd(best, bonus);
    for (int q = 0; q < nQuiets; q++)
        upd(quiets[q], -malus * 1024 / (1024 + 96 * q));
}

// staged move picker. tt move first (before generating anything), then
// captures by mvv + capture history with see done only when we get there,
// then quiets, then the losing captures. most cut nodes never generate quiets
enum { ST_TT, ST_GEN_CAPS, ST_CAPS, ST_GEN_QUIETS, ST_QUIETS, ST_BAD, ST_UNDER, ST_DONE };

struct MovePicker {
    Worker &w;
    const Board &b;
    Stack *ss;
    Move tt, counter;
    int stage;
    MoveList caps, quiets;
    Move bad[64];
    int badScore[64];
    int ci, qi, nBad;
    bool skipQuiets;
    bool lastBad;    // last move given out was a losing capture

    MovePicker(Worker &wk, const Board &bd, Stack *s, Move ttm, Move cm)
        : w(wk), b(bd), ss(s), tt(ttm), counter(cm), stage(ST_TT), ci(0), qi(0), nBad(0), skipQuiets(false), lastBad(false) {}

    Move next();
};

static inline int bestIdx(const MoveList &l, int from)
{
    int best = from;
    for (int i = from + 1; i < l.count; i++)
        if (l.scores[i] > l.scores[best]) best = i;
    return best;
}

Move MovePicker::next()
{
    lastBad = false;
    switch (stage) {
    case ST_TT:
        stage = ST_GEN_CAPS;
        if (tt != NO_MOVE && pseudoLegal(b, tt)) return tt;
        // fallthrough
    case ST_GEN_CAPS:
        genCaptures(b, caps);
        w.scoreNoisy(b, caps, NO_MOVE);
        for (int i = 0; i < caps.count; i++)
            if (!isCapture(caps.moves[i])) caps.scores[i] = -100000;   // queen push, after the good captures
        stage = ST_CAPS;
        // fallthrough
    case ST_CAPS:
        while (ci < caps.count) {
            int bi = bestIdx(caps, ci);
            std::swap(caps.moves[ci], caps.moves[bi]);
            std::swap(caps.scores[ci], caps.scores[bi]);
            Move m = caps.moves[ci];
            int sc = caps.scores[ci++];
            if (m == tt) continue;
            // a capture that has worked a lot before can lose a bit of material and still go early
            if (isCapture(m) && b.see(m) < -w.capEntry(b, m) / 64) {
                if (nBad < 64) { bad[nBad] = m; badScore[nBad++] = sc; }
                continue;
            }
            return m;
        }
        stage = ST_GEN_QUIETS;
        // fallthrough
    case ST_GEN_QUIETS:
        if (skipQuiets) {
            stage = ST_BAD;
            return next();
        }
        genQuiets(b, quiets);
        w.scoreQuiets(b, ss, quiets);
        for (int i = 0; i < quiets.count; i++) {
            Move m = quiets.moves[i];
            int &sc = quiets.scores[i];
            if (isPromo(m)) sc = -2000000;
            else if (m == ss->killers[0]) sc = 1000000;
            else if (m == ss->killers[1]) sc = 999000;
            else if (m == counter) sc = 998000;
        }
        stage = ST_QUIETS;
        // fallthrough
    case ST_QUIETS:
        while (!skipQuiets && qi < quiets.count) {
            int bi = bestIdx(quiets, qi);
            if (quiets.scores[bi] <= -1500000) break;   // only underpromotions left
            std::swap(quiets.moves[qi], quiets.moves[bi]);
            std::swap(quiets.scores[qi], quiets.scores[bi]);
            Move m = quiets.moves[qi++];
            if (m == tt) continue;
            return m;
        }
        stage = ST_BAD;
        // fallthrough
    case ST_BAD:
        while (nBad > 0) {
            int bi = 0;
            for (int i = 1; i < nBad; i++)
                if (badScore[i] > badScore[bi]) bi = i;
            Move m = bad[bi];
            bad[bi] = bad[--nBad];
            badScore[bi] = badScore[nBad];
            lastBad = true;
            return m;
        }
        stage = ST_UNDER;
        // fallthrough
    case ST_UNDER:
        while (!skipQuiets && qi < quiets.count) {
            Move m = quiets.moves[qi++];
            if (m == tt) continue;
            return m;
        }
        stage = ST_DONE;
        // fallthrough
    default:
        return NO_MOVE;
    }
}

// captures by victim and capture history. the history used to be a tie break (/32),
// with half weight it can move a capture that keeps working ahead of a bigger victim
void Worker::scoreNoisy(const Board &b, MoveList &list, Move ttMove)
{
    for (int i = 0; i < list.count; i++) {
        Move m = list.moves[i];
        if (m == ttMove) { list.scores[i] = 1000000; continue; }
        if (!isCapture(m) && !isPromo(m)) { list.scores[i] = 0; continue; }   // check evasions
        int score = 0;
        if (isCapture(m)) {
            int victim = moveFlag(m) == EP_CAPTURE ? PAWN : PTYPE(b.sq[toSq(m)]);
            score = seeValue[victim] * 16 + capEntry(b, m) / 2;
        }
        if (isPromo(m)) score += promoPiece(m) == QUEEN ? 16000 : -20000;
        list.scores[i] = score;
    }
}

static inline Move pickMove(MoveList &list, int idx)
{
    int best = idx;
    for (int i = idx + 1; i < list.count; i++)
        if (list.scores[i] > list.scores[best]) best = i;
    std::swap(list.moves[idx], list.moves[best]);
    std::swap(list.scores[idx], list.scores[best]);
    return list.moves[idx];
}

int Worker::qsearch(Board &b, int alpha, int beta, int ply, Stack *ss)
{
    if ((nodes & 2047) == 0) checkTime();
    if (stopped) return 0;
    nodes++;
    if (ply > seldepth) seldepth = ply;

    if (b.isDraw(ply)) return 0;
    bool inCheck = b.inCheck();
    if (ply >= MAX_PLY - 1) return inCheck ? 0 : evaluate(b);

    TTEntry te;
    bool hit = TT.probe(searchKey(b), te);
    Move ttMove = NO_MOVE;
    if (hit) {
        int s = scoreFromTT(te.score, ply);
        int flag = ttBound(te);
        if ((flag == TT_EXACT) || (flag == TT_BETA && s >= beta) || (flag == TT_ALPHA && s <= alpha))
            return s;
        ttMove = te.move;
    }

    int best = -INF, standPat = -INF, raw = 0;
    if (!inCheck) {
        raw = hit ? te.eval : unscaledEval(b);
        standPat = searchEval(b, corrected(b, corrIdx(b, ss), raw));
        if (hit) {
            int s = scoreFromTT(te.score, ply), flag = ttBound(te);
            if (flag == TT_EXACT || (flag == TT_BETA && s > standPat) || (flag == TT_ALPHA && s < standPat))
                standPat = s;
        }
        best = standPat;
        if (best >= beta) {
            if (!hit || ttBound(te) == TT_NONE) TT.store(searchKey(b), NO_MOVE, best, raw, 0, TT_BETA, ply, false);
            // stand pat is a guess, dont let it claim more than it's worth
            return abs(best) < TB_WIN_IN_MAX ? (best + beta) / 2 : best;
        }
        if (best > alpha) alpha = best;
    }

    MoveList list;
    if (inCheck) {
        genMoves(b, list);
    } else {
        genCaptures(b, list);
    }
    scoreNoisy(b, list, ttMove);

    Move bestMove = NO_MOVE;
    int legal = 0;
    for (int i = 0; i < list.count; i++) {
        if (qsLate && !inCheck && legal >= qsLate) break;
        Move m = pickMove(list, i);
        // already out of check with a sane score, more quiet evasions rarely change it
        if (inCheck && best > -MATE_IN_MAX && legal >= 2 && !isCapture(m))
            continue;
        if (!inCheck) {
            int sv = b.see(m);
            if (sv < 0) continue;
            if (qsDelta && isCapture(m) && !isPromo(m) && best > -MATE_IN_MAX) {
                int most = standPat + qsDelta + seeValue[moveFlag(m) == EP_CAPTURE ? PAWN : PTYPE(b.sq[toSq(m)])];
                if (most <= alpha) { best = std::max(best, most); continue; }
            }
            // even winning the piece doesnt get us to alpha
            if (!isPromo(m) && standPat + qsFut <= alpha && sv < 1) {
                best = std::max(best, standPat + qsFut);
                continue;
            }
        }
        int movedPiece = b.sq[fromSq(m)];
        if (!b.make(m)) continue;
        TT.prefetch(searchKey(b));
        legal++;
        ss->move = m;
        ss->pieceTo = movedPiece * 64 + toSq(m);
        int score = -qsearch(b, -beta, -alpha, ply + 1, ss + 1);
        b.unmake(m);
        if (stopped) return 0;

        if (score > best) {
            best = score;
            if (score > alpha) {
                alpha = score;
                bestMove = m;
                if (score >= beta) {
                    if (isCapture(m)) updateStat16(capEntry(b, m), statBonus(1));
                    break;
                }
            }
        }
    }

    if (inCheck && legal == 0)
        return -MATE + ply;

    TT.store(searchKey(b), bestMove, best, raw, 0, best >= beta ? TT_BETA : TT_ALPHA, ply, false);
    if (best >= beta && abs(best) < TB_WIN_IN_MAX)
        best = (best + beta) / 2;
    return best;
}

int Worker::search(Board &b, int alpha, int beta, int depth, int ply, Stack *ss, bool cutNode)
{
    bool pvNode = beta - alpha > 1;
    bool root = ply == 0;
    pvLen[ply] = ply;
    ss->ply = ply;

    bool inCheck = b.inCheck();
    if (inCheck && depth < 1) depth = 1;
    if (depth <= 0) return qsearch(b, alpha, beta, ply, ss);

    if ((nodes & 2047) == 0) checkTime();
    if (stopped) return 0;
    nodes++;
    if (ply > seldepth) seldepth = ply;

    if (!root) {
        if (b.isDraw(ply)) return 1 - (int)(nodes & 2);
        // we can force a repetition from here, so it's at least a draw
        if (alpha < 0 && b.upcomingRepetition(ply)) {
            alpha = 1 - (int)(nodes & 2);
            if (alpha >= beta) return alpha;
        }
        if (ply >= MAX_PLY - 1) return inCheck ? 0 : evaluate(b);

        alpha = std::max(alpha, -MATE + ply);
        beta = std::min(beta, MATE - ply - 1);
        if (alpha >= beta) return alpha;
    }

    Move excluded = ss->excluded;
    TTEntry te;
    bool hit = !excluded && TT.probe(searchKey(b), te);
    Move ttMove = hit ? te.move : NO_MOVE;
    int ttScore = hit ? scoreFromTT(te.score, ply) : 0;
    int ttFlag = hit ? ttBound(te) : TT_NONE;
    bool wasPv = pvNode || (hit && ttPv(te));

    // no cutoff near the 50 move draw, the stored score doesnt know about it. and a cut node
    // only takes a fail high, an all node a fail low, unless the entry is deep (AngrySanta)
    if (hit && !pvNode && te.depth >= depth && b.fifty < 90 && (cutNode == (ttScore >= beta) || depth > 5)) {
        if (ttFlag == TT_EXACT || (ttFlag == TT_BETA && ttScore >= beta) || (ttFlag == TT_ALPHA && ttScore <= alpha)) {
            // the hash move is what cuts here, the history should know it too
            if (ttScore >= beta && ttMove && !isCapture(ttMove) && !isPromo(ttMove) && pseudoLegal(b, ttMove))
                updateStat(histEntry(b.side, threatsOn(b), ttMove), statBonus(depth) / 2);
            return ttScore;
        }
    }

    // tablebases, right after a capture or pawn move (the WDL probe needs fifty == 0).
    // a win only bounds from below and a loss from above, a draw is exact. in pv nodes
    // the search goes on, with the table result as a floor (win) or ceiling (loss)
    int tbFloor = -INF, tbCeil = INF;
    if (!root && !excluded && b.fifty == 0 && tbInRange(b)) {
        int wdl = tbProbeWdl(b);
        if (wdl != WDL_FAIL) {
            tbHits++;
            int s = wdl == WDL_WIN ? TB_WIN_SCORE - ply : wdl == WDL_LOSS ? -TB_WIN_SCORE + ply : 0;
            int flag = wdl == WDL_WIN ? TT_BETA : wdl == WDL_LOSS ? TT_ALPHA : TT_EXACT;
            if (flag == TT_EXACT || (flag == TT_BETA && s >= beta) || (flag == TT_ALPHA && s <= alpha))
                return s;
            if (pvNode) {
                if (flag == TT_BETA) {
                    tbFloor = s;
                    alpha = std::max(alpha, s);
                } else
                    tbCeil = s;
            }
        }
    }

    CorrIdx ci = corrIdx(b, ss);
    int eval, raw = 0;
    int unc = 0;   // how far the correction history moved the eval. big = the net is often wrong here
    if (inCheck) {
        eval = ss->staticEval = -INF;
    } else if (excluded) {
        eval = ss->staticEval;
    } else {
        raw = hit ? te.eval : unscaledEval(b);
        // keep the eval even if this node returns early (rfp, null move), the net is the slow part
        if (!hit) TT.store(searchKey(b), NO_MOVE, 0, raw, 0, TT_NONE, ply, wasPv);
        const int current = searchEval(b, raw);
        eval = ss->staticEval = searchEval(b, corrected(b, ci, raw));
        unc = abs(eval - current);
        if (hit && (ttFlag == TT_EXACT || (ttFlag == TT_BETA && ttScore > eval) || (ttFlag == TT_ALPHA && ttScore < eval)))
            eval = ttScore;
    }

    int prevEval = (ss - 2)->staticEval != -INF ? (ss - 2)->staticEval : (ss - 4)->staticEval;
    bool improving = !inCheck && ss->staticEval > prevEval;
    (ss + 1)->killers[0] = (ss + 1)->killers[1] = NO_MOVE;
    (ss + 2)->cutoffs = 0;
    bool ttCapture = ttMove && isCapture(ttMove);

    // hindsight: the parent reduced this line but the evals of both sides say it's
    // more interesting than it looked, or the other way round
    if (!root && !inCheck && !excluded && (ss - 1)->staticEval != -INF) {
        int swing = ss->staticEval + (ss - 1)->staticEval;   // > 0: the other side got worse
        if ((ss - 1)->reduction >= 3 && swing <= 2) depth++;
        if ((ss - 1)->reduction >= 2 && depth >= 2 && swing > hindDn) depth--;
    }

    // the quiet move that led here gets credit when it left us worse off than the
    // parent thought, and blame when it helped us
    if (swingHist && !root && !inCheck && !excluded && (ss - 1)->pieceTo >= 0 && (ss - 1)->staticEval != -INF
        && (ss - 1)->threats != ~0ULL && !isCapture((ss - 1)->move) && !isPromo((ss - 1)->move)) {
        int v = std::max(-1200, std::min(1200, -(ss->staticEval + (ss - 1)->staticEval) * swingHist / 4));
        updateStat(histEntry(b.side ^ 1, (ss - 1)->threats, (ss - 1)->move), v);
    }

    if (!pvNode && !inCheck && !excluded) {
        // reverse futility. not when there is a quiet hash move to try, and with a
        // wider margin where the eval is known to be shaky
        const bool worse = (ss - 1)->staticEval != -INF && ss->staticEval + (ss - 1)->staticEval > 0;
        if (depth <= rfpDepth && (!ttMove || ttCapture) && eval < MATE_IN_MAX
            && eval - rfpMargin * depth + rfpImp * improving + rfpWorse * worse - unc / 2 >= beta)
            return (eval + beta) / 2;

        // razoring, small gain
        if (depth <= razDepth && eval + razBase + razMul * depth < alpha) {
            int s = qsearch(b, alpha, alpha + 1, ply, ss);
            if (s <= alpha) return s;
        }

        // null move. deep ones get checked with a search where we cant pass, for zugzwang.
        // only at cut nodes, and the static eval has to be over beta too when shallow
        // (AngrySanta). a capture as hash move means passing gives up a lot, reduce more
        if ((cutNode || nmpAll) && depth >= 3 && eval >= beta && ply >= nmpMinPly && (ss - 1)->pieceTo >= 0
            && ss->staticEval >= beta + std::max(175 - 18 * depth, 0) - 30 * improving
            && beta > -MATE_IN_MAX && b.nonPawnMaterial(b.side)) {
            int R = nmpBase + depth / 3 + std::min((eval - beta) / nmpEvalDiv, 3) + ttCapture;
            ss->move = NO_MOVE;
            ss->pieceTo = -1;
            b.makeNull();
            int s = -search(b, -beta, -beta + 1, depth - R, ply + 1, ss + 1, !cutNode);
            b.unmakeNull();
            if (stopped) return 0;
            if (s >= beta) {
                if (s >= MATE_IN_MAX) s = beta;
                if (nmpMinPly || depth < 16) return s;
                nmpMinPly = ply + 3 * (depth - R) / 4;
                int v = search(b, beta - 1, beta, depth - R, ply, ss, false);
                nmpMinPly = 0;
                if (stopped) return 0;
                if (v >= beta) return s;
            }
        }
    }

    // a hash entry a few plies short of what we need, but far over beta
    if (ttSure && !pvNode && !excluded && hit && ttFlag != TT_ALPHA && ttFlag != TT_NONE && te.depth >= depth - 4
        && b.fifty < 90 && ttScore >= beta + ttSure && abs(beta) < TB_WIN_IN_MAX && abs(ttScore) < TB_WIN_IN_MAX)
        return beta + ttSure;

    // probcut: a good capture that beats beta by a lot with a shallow search
    // will almost surely do it with the full one too
    int pcBeta = beta + pcMargin - pcImp * improving;
    if (!pvNode && !inCheck && !excluded && depth >= 5 && abs(beta) < MATE_IN_MAX
        && !(hit && te.depth >= depth - 3 && ttScore < pcBeta)) {
        MoveList caps;
        genCaptures(b, caps);
        scoreNoisy(b, caps, ttMove);
        for (int i = 0; i < caps.count; i++) {
            Move m = pickMove(caps, i);
            if (b.see(m) < pcBeta - ss->staticEval) continue;
            int movedPiece = b.sq[fromSq(m)];
            if (!b.make(m)) continue;
            TT.prefetch(searchKey(b));
            ss->move = m;
            ss->pieceTo = movedPiece * 64 + toSq(m);
            int s = -qsearch(b, -pcBeta, -pcBeta + 1, ply + 1, ss + 1);
            if (s >= pcBeta)
                s = -search(b, -pcBeta, -pcBeta + 1, depth - pcRed, ply + 1, ss + 1, !cutNode);
            b.unmake(m);
            if (stopped) return 0;
            if (s >= pcBeta) {
                TT.store(searchKey(b), m, s, raw, depth - pcRed + 1, TT_BETA, ply, wasPv);
                return s;
            }
        }
    }

    // IIR
    if (depth >= 4 && (!ttMove || (iirOld && te.depth + 4 <= depth)) && !excluded && (pvNode || cutNode))
        depth--;

    Move counter = NO_MOVE;
    if ((ss - 1)->pieceTo >= 0)
        counter = counterMove[(ss - 1)->pieceTo / 64][(ss - 1)->pieceTo % 64];

    if (!excluded) ss->threats = ~0ULL;   // the singular search keeps the parents
    MovePicker mp(*this, b, ss, ttMove, counter);

    int best = tbFloor;   // -INF unless the tables said this pv node is won
    Move bestMove = NO_MOVE;
    int origAlpha = alpha;
    int legal = 0;
    Move quiets[64], caps[32];
    int nQuiets = 0, nCaps = 0;
    bool skipQuiets = false;

    Move m;
    while ((m = mp.next()) != NO_MOVE) {
        if (m == excluded) continue;

        bool quiet = !isCapture(m) && !isPromo(m);
        if (quiet && skipQuiets) continue;
        int hist = quiet ? quietScore(b, ss, m) : 0;

        if (!root && best > -MATE_IN_MAX && b.nonPawnMaterial(b.side)) {
            if (quiet) {
                if (legal >= (lmpBase + depth * depth) / (2 - improving)) {
                    skipQuiets = mp.skipQuiets = true;
                    continue;
                }
                if (redPrune) {
                    int left = depth - lmr_table[std::min(depth, 63)][std::min(legal + 1, 63)]
                             - !improving + std::max(-2, std::min(2, hist / lmrHistDiv));
                    left = std::max(left, 1);
                    if (!inCheck && left <= 8 && eval + rpFutBase + rpFutMul * left <= alpha) {
                        skipQuiets = mp.skipQuiets = true;
                        continue;
                    }
                    if (depth <= 4 && hist < -histPrune * depth)
                        continue;
                    if (left <= 9 && b.see(m) < -rpSee * left * left)
                        continue;
                } else {
                    if (!inCheck && depth <= 8 && eval + futBase + futMul * depth <= alpha) {
                        skipQuiets = mp.skipQuiets = true;
                        continue;
                    }
                    if (depth <= 4 && hist < -histPrune * depth)
                        continue;
                    if (depth <= 8 && b.see(m) < -seeQuiet * depth)
                        continue;
                }
            } else if (isCapture(m)) {
                int ch = capEntry(b, m);
                // capture futility: even taking the piece and a bit more wont reach alpha
                if (!inCheck && depth <= 7 && !isPromo(m)) {
                    int victim = moveFlag(m) == EP_CAPTURE ? PAWN : PTYPE(b.sq[toSq(m)]);
                    if (ss->staticEval + cfutBase + cfutMul * depth + seeValue[victim] + ch / 32 <= alpha)
                        continue;
                }
                // good captures already passed see; the bad ones get some slack if they used to work
                if (depth <= 8 && mp.lastBad && b.see(m) < -seeCap * depth * depth - ch / 64)
                    continue;
            }
        }

        // singular extension (+20 elo-ish at 10+0.1)
        int ext = 0;
        if (!root && depth >= seMin && m == ttMove && !excluded && te.depth >= depth - 3
            && (ttFlag == TT_BETA || ttFlag == TT_EXACT) && abs(ttScore) < MATE_IN_MAX && ply < 2 * rootDepth) {
            int sBeta = ttScore - depth * seMul / 16;
            ss->excluded = m;
            int s = search(b, sBeta - 1, sBeta, (depth - 1) / 2, ply, ss, cutNode);
            ss->excluded = NO_MOVE;
            if (stopped) return 0;
            if (s < sBeta) {
                ext = 1;
                // a shaky eval needs less proof that the move is forced
                if (!pvNode && s < sBeta - std::max(seDouble - unc / 16, 2) && (ss - 1)->doubleExt < 12) {
                    ext = 2;
                    if (quiet && s < sBeta - std::max(95 - unc / 8, 30)) ext = 3;
                }
            }
            else if (sBeta >= beta)
                return sBeta;
            else if (ttScore >= beta || cutNode)
                ext = -negExt;
            else if (ttScore <= alpha)
                ext = -1;
        }
        ss->doubleExt = (ss - 1)->doubleExt + (ext >= 2);

        int movedPiece = b.sq[fromSq(m)];
        const bool goodCheck = chkExt == 0 || (chkExt == 1 && b.see(m) >= 0);
        if (!b.make(m)) continue;
        TT.prefetch(searchKey(b));
        legal++;
        ss->moveCount = legal;
        ss->move = m;
        ss->pieceTo = movedPiece * 64 + toSq(m);

        bool givesCheck = b.inCheck();
        if (givesCheck && goodCheck && ext == 0 && ply < rootDepth * 2) ext = 1;

        int newDepth = depth - 1 + ext;
        int score;
        U64 nodesBefore = nodes;

        if (depth >= lmrMin && legal > 1 + 2 * root) {
            int R = lmr_table[std::min(depth, 63)][std::min(legal, 63)];
            R += cutNode * cutR;
            R += !wasPv;
            R += !improving;
            R -= givesCheck;
            if (wasPv && hit && te.depth >= depth) R -= pvEase;
            if (m == ss->killers[0] || m == ss->killers[1] || m == counter) R -= killEase;
            R += (ss + 1)->cutoffs > 2;      // the children keep cutting, this is probably an all node
            R += quiet && ttCapture;         // the best move here is likely a capture
            R -= unc >= 40;                  // dont cut a line short on an eval known to be off
            if (quiet) R -= std::max(-3, std::min(3, hist / lmrHistDiv));
            else R = R * capLmr / 100;
            int reduced = std::max(1, std::min(newDepth - R, newDepth));
            ss->reduction = newDepth - reduced;
            score = -search(b, -alpha - 1, -alpha, reduced, ply + 1, ss + 1, true);
            ss->reduction = 0;
            if (score > alpha && reduced < newDepth) {
                // it beat alpha anyway. by a lot: look a ply deeper, only just: a ply less
                newDepth += (score > best + 45 + 2 * newDepth) - (score < best + 10);
                if (newDepth > reduced)
                    score = -search(b, -alpha - 1, -alpha, newDepth, ply + 1, ss + 1, !cutNode);
                // and the continuation history learns what the re-search said
                if (quiet) {
                    int v = score >= beta ? statBonus(depth) : score <= alpha ? -statBonus(depth) : 0;
                    int pt = movedPiece * 64 + toSq(m);
                    if ((ss - 1)->pieceTo >= 0) updateStat16(contHist[(ss - 1)->pieceTo][pt], v);
                    if ((ss - 2)->pieceTo >= 0) updateStat16(contHist[(ss - 2)->pieceTo][pt], v);
                }
            }
        } else if (!pvNode || legal > 1) {
            score = -search(b, -alpha - 1, -alpha, newDepth, ply + 1, ss + 1, !cutNode);
        } else {
            score = alpha + 1;
        }
        // A reduced scout can repeatedly reject a quiet king escape.
        // If it received less than 15% of an equal share of root work,
        // verify its fail-low at full depth with a wider window.
        if (root && escapeCount && rootDepth >= 7 && !stopped && legal > 1
            && quiet && PTYPE(movedPiece) == KING && score <= alpha && abs(alpha) < TB_WIN_IN_MAX
            && (rootNodes[fromSq(m)][toSq(m)] + nodes - nodesBefore) * escapeCount * 100 < nodes * 15) {
            score = -search(b, -alpha - 1, -alpha + 60, rootDepth - 1, ply + 1, ss + 1, false);
            if (score > alpha) newDepth = std::max(newDepth, rootDepth - 1);
        }
        if (pvNode && (legal == 1 || score > alpha))
            score = -search(b, -beta, -alpha, newDepth, ply + 1, ss + 1, false);

        b.unmake(m);
        if (stopped) return 0;
        if (root) rootNodes[fromSq(m)][toSq(m)] += nodes - nodesBefore;

        if (score > best) {
            best = score;
            if (score > alpha) {
                alpha = score;
                bestMove = m;
                pvTable[ply][ply] = m;
                for (int j = ply + 1; j < pvLen[ply + 1]; j++)
                    pvTable[ply][j] = pvTable[ply + 1][j];
                pvLen[ply] = pvLen[ply + 1];
                if (root) rootBest = m;

                if (score < beta) {
                    // we have a good move now, the rest only have to be checked against it
                    if (depth > 2 && depth < 12 && abs(score) < MATE_IN_MAX) depth = std::max(1, depth - raiseCut);
                } else {
                    ss->cutoffs += 1 + !ttMove;
                    // a cutoff by a lot counts like one a ply deeper
                    int d = depth + (score > beta + 85);
                    if (isCapture(m)) updateStat16(capEntry(b, m), statBonus(d));
                    for (int q = 0; q < nCaps; q++)
                        updateStat16(capEntry(b, caps[q]), -statMalus(d));
                    if (quiet) {
                        if (ss->killers[0] != m) {
                            ss->killers[1] = ss->killers[0];
                            ss->killers[0] = m;
                        }
                        if ((ss - 1)->pieceTo >= 0)
                            counterMove[(ss - 1)->pieceTo / 64][(ss - 1)->pieceTo % 64] = m;
                        updateQuiets(b, ss, m, quiets, nQuiets, statBonus(d), statMalus(d));
                    }
                    break;
                }
            }
        }
        if (quiet && nQuiets < 64) quiets[nQuiets++] = m;
        else if (isCapture(m) && nCaps < 32) caps[nCaps++] = m;
    }

    // (with a tablebase floor every move can get pruned, thats not a mate or stalemate)
    if (legal == 0 && best == -INF) {
        if (excluded) return alpha;
        return inCheck ? -MATE + ply : 0;
    }
    if (pvNode) best = std::min(best, tbCeil);

    // nothing worked here, so the move that got us here was probably good for the other side
    if (!excluded && best <= origAlpha && (ss - 1)->pieceTo >= 0) {
        Move pm = (ss - 1)->move;
        if (!isCapture(pm) && !isPromo(pm) && (ss - 1)->threats != ~0ULL) {
            // more so if it was found late in its list, or it left us much worse than we thought
            int scale = 1 + ((ss - 1)->moveCount > 7) + (!inCheck && best <= ss->staticEval - 100);
            int bonus = statBonus(depth) * scale / 2;
            updateStat(histEntry(b.side ^ 1, (ss - 1)->threats, pm), bonus);
            if ((ss - 2)->pieceTo >= 0) updateStat16(contHist[(ss - 2)->pieceTo][(ss - 1)->pieceTo], bonus);
        }
    }

    if (!excluded) {
        // learn how wrong the static eval was. skip draws (0 everywhere would
        // pull the correction towards 0.00 in lost endgames) and mates
        if (!inCheck && (bestMove == NO_MOVE || !isCapture(bestMove)) && abs(best) > 2 && abs(best) < TB_WIN_IN_MAX
            && !(best >= beta && best <= eval) && !(alpha == origAlpha && best >= eval))
            updateCorr(b, ci, depth, best - searchEval(b, raw));

        TT.store(searchKey(b), bestMove, best, inCheck ? 0 : raw, depth,
                 best >= beta ? TT_BETA : (alpha > origAlpha ? TT_EXACT : TT_ALPHA), ply, wasPv);
    }
    return best;
}

void Worker::printInfo(int depth, int score)
{
    U64 nodes = totalNodes();
    long long el = now() - startTime;
    if (el <= 0) el = 1;
    printf("info depth %d seldepth %d ", depth, seldepth);
    if (score >= MATE_IN_MAX) printf("score mate %d ", (MATE - score + 1) / 2);
    else if (score <= -MATE_IN_MAX) printf("score mate %d ", -(MATE + score) / 2);
    // tablebase win: shown as 200 pawns less the distance, like stockfish does
    else if (score >= TB_WIN_IN_MAX) printf("score cp %d ", 20000 - (TB_WIN_SCORE - score));
    else if (score <= -TB_WIN_IN_MAX) printf("score cp %d ", -20000 + (TB_WIN_SCORE + score));
    else printf("score cp %d ", score);
    U64 hits = 0;
    for (Worker *w : workers) hits += w->tbHits;
    printf("nodes %llu nps %llu time %lld hashfull %d tbhits %llu pv",
           (unsigned long long)nodes, (unsigned long long)(nodes * 1000 / el), el, TT.hashfull(),
           (unsigned long long)hits);
    for (int i = 0; i < pvLen[0]; i++)
        printf(" %s", moveToStr(pvTable[0][i]).c_str());
    printf("\n");
    fflush(stdout);
}

// lazy smp: which threads move to play. each thread votes for its move, weighted by
// how deep it got and how much better its score is than the worst one. a mate (or
// tablebase win) goes by score instead. idea from AngrySanta
static Move voteMove(Move mainMove)
{
    int minScore = INF;
    for (Worker *w : workers)
        if (w->doneDepth > 0) minScore = std::min(minScore, w->doneScore);

    auto votes = [&](Move m) {
        long long v = 0;
        for (Worker *w : workers)
            if (w->doneDepth > 0 && w->doneMove == m)
                v += (long long)(w->doneScore - minScore + 12) * w->doneDepth;
        return v;
    };

    Worker *pick = nullptr;
    for (Worker *w : workers) {
        if (w->doneDepth == 0 || w->doneMove == NO_MOVE) continue;
        if (!pick) { pick = w; continue; }
        bool decisive = abs(pick->doneScore) >= TB_WIN_IN_MAX || abs(w->doneScore) >= TB_WIN_IN_MAX;
        long long vw = votes(w->doneMove), vp = votes(pick->doneMove);
        if (decisive ? w->doneScore > pick->doneScore
                     : vw > vp || (vw == vp && w->doneDepth > pick->doneDepth))
            pick = w;
    }
    return pick ? pick->doneMove : mainMove;
}

Move think(Board &b, const SearchLimits &lim, bool verbose)
{
    if (workers.empty()) setThreads(1);
    startTime = now();
    nodeLimit = lim.nodes;
    timeLimited = false;

    int us = b.side;
    if (lim.movetime > 0) {
        timeLimited = true;
        softLimit = hardLimit = std::max(1, lim.movetime - moveOverhead);
    } else if (lim.time[us] >= 0 && !lim.infinite) {
        timeLimited = true;
        int t = lim.time[us], inc = lim.inc[us];
        int mtg = lim.movestogo > 0 ? std::min(lim.movestogo, 40) : 20;
        int avail = std::max(1, t - moveOverhead);
        // how comfortable the clock is, 1000 once it holds 24 increments (and a second).
        // below that spend less of both the clock and the increment. the old steps let the
        // clock settle around 0.2s at 5+0.05 and one hiccup from the os lost the game, twice
        // in 300 games. this settles around half a second. from AngrySanta
        long long ease = inc ? std::min(1000LL, (long long)t * 1000 / std::max(24 * inc, 1000)) : 1000;
        long long incUse = inc * (100 + 650 * ease / 1000) / 1000;
        softLimit = avail * ease / (mtg * 1000LL) + incUse;
        hardLimit = std::min(avail * (1000 + ease) / 4000, softLimit * (2000 + 2 * ease) / 1000);
        if (lim.movestogo == 1) hardLimit = avail * 4 / 5;
        softLimit = std::min(softLimit, hardLimit);
        softLimit = std::min(softLimit * tmSoft / 100, hardLimit);
        if (softLimit < 1) softLimit = hardLimit = 1;
    }

    TT.newSearch();
    searchDone = false;
    for (Worker *w : workers) {
        w->nodes = 0;
        w->tbHits = 0;
        w->stopped = false;
    }

    // the root is in the tablebases: the dtz move keeps the result and makes progress,
    // nothing to search for
    Move tbMove;
    int tbScore;
    if (tbProbeRoot(b, tbMove, tbScore)) {
        Worker *w = workers[0];
        w->tbHits = 1;
        w->rootScore = tbScore;
        w->seldepth = 1;
        w->pvTable[0][0] = tbMove;
        w->pvLen[0] = 1;
        if (verbose) w->printInfo(1, tbScore);
        while (lim.infinite && !stopFlag)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        return tbMove;
    }

    // helpers get their own board, copied before the main thread starts moving pieces
    std::vector<Board *> boards;
    std::vector<std::thread> helpers;
    for (size_t i = 1; i < workers.size(); i++) {
        Board *copy = new Board(b);
        copy->nnc = workers[i]->nnc;
        nnPrepareCache(copy->nnc);
        boards.push_back(copy);
    }
    for (size_t i = 1; i < workers.size(); i++)
        helpers.emplace_back([&lim, i, &boards]() { workers[i]->iterate(*boards[i - 1], lim, false); });

    nnPrepareCache(b.nnc);
    Move best = workers[0]->iterate(b, lim, verbose);
    searchDone = true;
    for (std::thread &t : helpers) t.join();
    for (Board *copy : boards) delete copy;

    if (workers.size() > 1) {
        Move voted = voteMove(best);
        if (voted != best && verbose) {
            // say where the move came from, guis complain if bestmove isnt the pv move
            Worker *w = nullptr;
            for (Worker *x : workers)
                if (x->doneMove == voted && (!w || x->doneDepth > w->doneDepth)) w = x;
            printf("info depth %d pv %s\n", w->doneDepth, moveToStr(voted).c_str());
            fflush(stdout);
        }
        best = voted;
    }

    // dont send bestmove before stop in infinite mode
    while (lim.infinite && !stopFlag)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    return best;
}

// NARC Singularity 6.1 CorrDecay, extended to the Sentry king-pawn table.
static inline void ageCorrection(int16_t &v) { v = int16_t(v * 3 / 4); }
template<class T, size_t N>
static void ageCorrection(T (&table)[N])
{
    for (auto &entry : table) ageCorrection(entry);
}

Move Worker::iterate(Board &b, const SearchLimits &lim, bool verbose)
{
    nmpMinPly = 0;
    ageCorrection(pawnCorr);
    ageCorrection(kpCorr);
    ageCorrection(npCorr);
    ageCorrection(minorCorr);
    ageCorrection(contCorr);
    memset(rootNodes, 0, sizeof(rootNodes));
    memset(nearRoot, 0, sizeof(nearRoot));

    // offset so ss-1 .. ss-4 dont go out of bounds at the root
    Stack stack[MAX_PLY + 10];
    memset(stack, 0, sizeof(stack));
    for (int i = 0; i < MAX_PLY + 10; i++) {
        stack[i].pieceTo = -1;
        stack[i].staticEval = -INF;
    }
    Stack *ss = stack + 6;

    Move bestMove = NO_MOVE;
    int lastScore = 0;
    rootBest = NO_MOVE;
    int stable = 0;
    int scores[3] = {};
    const int side = b.side;
    const bool canInvest = popcount(b.occ[BOTH]) >= 16 && lim.movestogo != 1
        && lim.time[side] > moveOverhead + std::max(1000LL, 12LL * lim.inc[side]);

    {
        MoveList l;
        genMoves(b, l);
        int legal = 0;
        for (int i = 0; i < l.count; i++)
            if (b.make(l.moves[i])) {
                b.unmake(l.moves[i]);
                if (!legal) bestMove = l.moves[i];
                legal++;
            }
        if (legal == 0) return NO_MOVE;
        const int men = popcount(b.occ[BOTH]);
        escapeCount = men >= 6 && men <= 8 && legal >= 2 && legal <= 8 && b.inCheck() ? legal : 0;
        rootBest = bestMove;
    }
    doneMove = bestMove;
    doneScore = doneDepth = 0;

    for (rootDepth = 1; rootDepth <= lim.depth; rootDepth++) {
        seldepth = 0;
        // helpers start with different windows so they dont all search the same tree
        int alpha = -INF, beta = INF, delta = aspDelta + 3 * (id % 4);
        if (rootDepth >= 5) {
            alpha = std::max(lastScore - delta, -INF);
            beta = std::min(lastScore + delta, INF);
        }
        int score;
        int failHighs = 0;   // after a fail high the re-search can go a bit less deep
        while (true) {
            score = search(b, alpha, beta, std::max(1, rootDepth - failHighs), 0, ss, false);
            if (stopped) break;
            if (score <= alpha) {
                beta = (alpha + beta) / 2;
                alpha = std::max(score - delta, -INF);
                failHighs = 0;
            } else if (score >= beta) {
                beta = std::min(score + delta, INF);
                if (abs(score) < MATE_IN_MAX) failHighs = std::min(failHighs + 1, 3);
            } else
                break;
            delta += delta / 2;
            if (delta > 1000) { alpha = -INF; beta = INF; }
            //printf("info string research %d %d\n", alpha, beta);
        }
        if (stopped && rootDepth > 1) break;

        if (rootBest == bestMove) stable++;
        else stable = 0;
        bestMove = rootBest;
        int prevScore = lastScore;
        lastScore = rootScore = score;
        if (!stopped) {
            doneMove = bestMove;
            doneScore = score;
            doneDepth = rootDepth;
        }
        if (verbose) printInfo(rootDepth, score);

        if (id > 0) continue;   // helpers just keep going until the main thread is done

        if (timeLimited && lim.movetime <= 0) {
            // spend less time if the best move keeps being the same
            double f = stable >= 6 ? 0.55 : stable >= 3 ? 0.8 : stable == 0 ? 1.5 : 1.0;
            // and if most of the nodes went into the best move its probably clear
            if (rootDepth >= 7 && nodes) {
                double frac = (double)rootNodes[fromSq(bestMove)][toSq(bestMove)] / nodes;
                f *= std::max(0.5, (1.5 - frac) * 1.3);
            }
            // a falling score means something is going wrong, look longer while it can
            // still be fixed. a rising one can stop a bit earlier
            if (rootDepth >= 5 && abs(score) < MATE_IN_MAX)
                f *= std::max(0.8, std::min(1.5, 1.0 + (prevScore - score) * 0.012));
            // Use a completed three-iteration trend. A score dip and a change
            // of move can trigger only one bonus. Preserve D's hard deadline.
            int &older = scores[rootDepth % 3];
            if (canInvest && rootDepth >= 8 && abs(score) < TB_WIN_IN_MAX
                && (stable < 2 || (abs(older) < TB_WIN_IN_MAX && older - score >= 30)))
                f = std::max(f, std::min(2.5, 1.20 * f));
            older = score;
            if (now() - startTime > softLimit * f)
                break;
        }
        if (abs(score) >= MATE_IN_MAX && rootDepth > 10 && !lim.infinite && timeLimited)
            break;
    }

    return bestMove;
}
