#include "tune.h"
#include "eval.h"
#include <cstdio>
#include <cstdlib>

// psqt started from PeSTO (Ronald Friederich), everything here is retuned with tools/tuner.cpp
// so dont expect the numbers to look nice

Score material[6] = { {82, 94}, {337, 281}, {365, 297}, {477, 512}, {1025, 936}, {0, 0} };

#define _S(a, b) {a, b}

Score psqt[6][64] = {
  { // pawn
    _S(0,0), _S(0,0), _S(0,0), _S(0,0), _S(0,0), _S(0,0), _S(0,0), _S(0,0),
    _S(98,178), _S(134,173), _S(61,158), _S(95,134), _S(68,147), _S(126,132), _S(34,165), _S(-11,187),
    _S(-6,94), _S(7,100), _S(26,85), _S(31,67), _S(65,56), _S(56,53), _S(25,82), _S(-20,84),
    _S(-14,32), _S(13,24), _S(6,13), _S(21,5), _S(23,-2), _S(12,4), _S(17,17), _S(-23,17),
    _S(-27,13), _S(-2,9), _S(-5,-3), _S(12,-7), _S(17,-7), _S(6,-8), _S(10,3), _S(-25,-1),
    _S(-26,4), _S(-4,7), _S(-4,-6), _S(-10,1), _S(3,0), _S(3,-5), _S(33,-1), _S(-12,-8),
    _S(-35,13), _S(-1,8), _S(-20,8), _S(-23,10), _S(-15,13), _S(24,0), _S(38,2), _S(-22,-7),
    _S(0,0), _S(0,0), _S(0,0), _S(0,0), _S(0,0), _S(0,0), _S(0,0), _S(0,0),
  },
  { // knight
    _S(-167,-58), _S(-89,-38), _S(-34,-13), _S(-49,-28), _S(61,-31), _S(-97,-27), _S(-15,-63), _S(-107,-99),
    _S(-73,-25), _S(-41,-8), _S(72,-25), _S(36,-2), _S(23,-9), _S(62,-25), _S(7,-24), _S(-17,-52),
    _S(-47,-24), _S(60,-20), _S(37,10), _S(65,9), _S(84,-1), _S(129,-9), _S(73,-19), _S(44,-41),
    _S(-9,-17), _S(17,3), _S(19,22), _S(53,22), _S(37,22), _S(69,11), _S(18,8), _S(22,-18),
    _S(-13,-18), _S(4,-6), _S(16,16), _S(13,25), _S(28,16), _S(19,17), _S(21,4), _S(-8,-18),
    _S(-23,-23), _S(-9,-3), _S(12,-1), _S(10,15), _S(19,10), _S(17,-3), _S(25,-20), _S(-16,-22),
    _S(-29,-42), _S(-53,-20), _S(-12,-10), _S(-3,-5), _S(-1,-2), _S(18,-20), _S(-14,-23), _S(-19,-44),
    _S(-105,-29), _S(-21,-51), _S(-58,-23), _S(-33,-15), _S(-17,-22), _S(-28,-18), _S(-19,-50), _S(-23,-64),
  },
  { // bishop
    _S(-29,-14), _S(4,-21), _S(-82,-11), _S(-37,-8), _S(-25,-7), _S(-42,-9), _S(7,-17), _S(-8,-24),
    _S(-26,-8), _S(16,-4), _S(-18,7), _S(-13,-12), _S(30,-3), _S(59,-13), _S(18,-4), _S(-47,-14),
    _S(-16,2), _S(37,-8), _S(43,0), _S(40,-1), _S(35,-2), _S(50,6), _S(37,0), _S(-2,4),
    _S(-4,-3), _S(5,9), _S(19,12), _S(50,9), _S(37,14), _S(37,10), _S(7,3), _S(-2,2),
    _S(-6,-6), _S(13,3), _S(13,13), _S(26,19), _S(34,7), _S(12,10), _S(10,-3), _S(4,-9),
    _S(0,-12), _S(15,-3), _S(15,8), _S(15,10), _S(14,13), _S(27,3), _S(18,-7), _S(10,-15),
    _S(4,-14), _S(15,-18), _S(16,-7), _S(0,-1), _S(7,4), _S(21,-9), _S(33,-15), _S(1,-27),
    _S(-33,-23), _S(-3,-9), _S(-14,-23), _S(-21,-5), _S(-13,-9), _S(-12,-16), _S(-39,-5), _S(-21,-17),
  },
  { // rook
    _S(32,13), _S(42,10), _S(32,18), _S(51,15), _S(63,12), _S(9,12), _S(31,8), _S(43,5),
    _S(27,11), _S(32,13), _S(58,13), _S(62,11), _S(80,-3), _S(67,3), _S(26,8), _S(44,3),
    _S(-5,7), _S(19,7), _S(26,7), _S(36,5), _S(17,4), _S(45,-3), _S(61,-5), _S(16,-3),
    _S(-24,4), _S(-11,3), _S(7,13), _S(26,1), _S(24,2), _S(35,1), _S(-8,-1), _S(-20,2),
    _S(-36,3), _S(-26,5), _S(-12,8), _S(-1,4), _S(9,-5), _S(-7,-6), _S(6,-8), _S(-23,-11),
    _S(-45,-4), _S(-25,0), _S(-16,-5), _S(-17,-1), _S(3,-7), _S(0,-12), _S(-5,-8), _S(-33,-16),
    _S(-44,-6), _S(-16,-6), _S(-20,0), _S(-9,2), _S(-1,-9), _S(11,-9), _S(-6,-11), _S(-71,-3),
    _S(-19,-9), _S(-13,2), _S(1,3), _S(17,-1), _S(16,-5), _S(7,-13), _S(-37,4), _S(-26,-20),
  },
  { // queen
    _S(-28,-9), _S(0,22), _S(29,22), _S(12,27), _S(59,27), _S(44,19), _S(43,10), _S(45,20),
    _S(-24,-17), _S(-39,20), _S(-5,32), _S(1,41), _S(-16,58), _S(57,25), _S(28,30), _S(54,0),
    _S(-13,-20), _S(-17,6), _S(7,9), _S(8,49), _S(29,47), _S(56,35), _S(47,19), _S(57,9),
    _S(-27,3), _S(-27,22), _S(-16,24), _S(-16,45), _S(-1,57), _S(17,40), _S(-2,57), _S(1,36),
    _S(-9,-18), _S(-26,28), _S(-9,19), _S(-10,47), _S(-2,31), _S(-4,34), _S(3,39), _S(-3,23),
    _S(-14,-16), _S(2,-27), _S(-11,15), _S(-2,6), _S(-5,9), _S(2,17), _S(14,10), _S(5,5),
    _S(-35,-22), _S(-8,-23), _S(11,-30), _S(2,-16), _S(8,-16), _S(15,-23), _S(-3,-36), _S(1,-32),
    _S(-1,-33), _S(-18,-28), _S(-9,-22), _S(10,-43), _S(-15,-5), _S(-25,-32), _S(-31,-20), _S(-50,-41),
  },
  { // king
    _S(-65,-74), _S(23,-35), _S(16,-18), _S(-15,-18), _S(-56,-11), _S(-34,15), _S(2,4), _S(13,-17),
    _S(29,-12), _S(-1,17), _S(-20,14), _S(-7,17), _S(-8,17), _S(-4,38), _S(-38,23), _S(-29,11),
    _S(-9,10), _S(24,17), _S(2,23), _S(-16,15), _S(-20,20), _S(6,45), _S(22,44), _S(-22,13),
    _S(-17,-8), _S(-20,22), _S(-12,24), _S(-27,27), _S(-30,26), _S(-25,33), _S(-14,26), _S(-36,3),
    _S(-49,-18), _S(-1,-4), _S(-27,21), _S(-39,24), _S(-46,27), _S(-44,23), _S(-33,9), _S(-51,-11),
    _S(-14,-19), _S(-14,-3), _S(-22,11), _S(-46,21), _S(-44,23), _S(-30,16), _S(-15,7), _S(-27,-9),
    _S(1,-27), _S(7,-11), _S(-8,4), _S(-64,13), _S(-43,14), _S(-16,4), _S(9,-5), _S(8,-17),
    _S(-15,-53), _S(36,-34), _S(12,-21), _S(-54,-11), _S(8,-28), _S(-28,-14), _S(24,-24), _S(14,-43),
  },
};

Score knightMob[9] = {
    _S(-30,-40), _S(-15,-25), _S(-5,-10), _S(0,0), _S(5,5), _S(10,10), _S(15,12), _S(18,14), _S(20,15) };
Score bishopMob[14] = {
    _S(-30,-45), _S(-18,-30), _S(-8,-15), _S(-2,-5), _S(3,3), _S(8,10), _S(12,15), _S(15,19),
    _S(18,22), _S(20,24), _S(22,26), _S(25,27), _S(27,28), _S(30,30) };
Score rookMob[15] = {
    _S(-25,-45), _S(-15,-28), _S(-10,-15), _S(-6,-5), _S(-3,3), _S(0,10), _S(3,16), _S(6,22),
    _S(9,27), _S(11,31), _S(13,35), _S(15,38), _S(17,40), _S(19,42), _S(20,43) };
Score queenMob[28] = {
    _S(-20,-40), _S(-15,-30), _S(-10,-20), _S(-7,-12), _S(-4,-6), _S(-2,-1), _S(0,4), _S(2,8),
    _S(4,12), _S(5,15), _S(6,18), _S(7,20), _S(8,22), _S(9,24), _S(10,26), _S(11,27),
    _S(12,28), _S(13,29), _S(14,30), _S(15,31), _S(16,32), _S(17,33), _S(18,34), _S(19,35),
    _S(20,36), _S(21,37), _S(22,38), _S(23,39) };

Score passedRank[8] = {
    _S(0,0), _S(-5,5), _S(-8,10), _S(-2,25), _S(15,45), _S(40,85), _S(70,140), _S(0,0) };
Score passedFree[8] = {
    _S(0,0), _S(0,0), _S(0,2), _S(0,5), _S(2,12), _S(5,25), _S(10,45), _S(0,0) };
Score passedOwnKing = _S(0,-4);
Score passedEnemyKing = _S(0,8);
Score phalanx[8] = {
    _S(0,0), _S(2,0), _S(4,2), _S(8,5), _S(15,12), _S(30,25), _S(50,50), _S(0,0) };
Score pawnSupported = _S(8,6);
Score doubledPawn = _S(-8,-18);
Score isolatedPawn = _S(-10,-12);
Score backwardPawn = _S(-6,-4);

Score bishopPair = _S(25,55);
Score rookOpen = _S(28,8);
Score rookSemi = _S(12,6);
Score knightOutpost = _S(22,12);
Score bishopOutpost = _S(12,6);

Score kingAttack[6] = {
    _S(0,0), _S(10,0), _S(8,0), _S(12,0), _S(16,0), _S(0,0) };
Score safeCheck[6] = {
    _S(0,0), _S(40,5), _S(25,5), _S(45,5), _S(35,5), _S(0,0) };
Score kingShield = _S(14,-2);
Score kingOpenFile = _S(-22,0);
Score kingSemiFile = _S(-10,0);

Score pawnThreat = _S(45,30);
Score minorOnMajor = _S(30,20);
Score rookOnQueen = _S(25,15);
Score hanging = _S(20,12);

Score tempo = _S(16,6);

#ifdef TUNE
EvalTrace trace;
Score *paramBase[] = { material, &psqt[0][0], knightMob, bishopMob, rookMob, queenMob,
    passedRank, passedFree, &passedOwnKing, &passedEnemyKing, phalanx, &pawnSupported,
    &doubledPawn, &isolatedPawn, &backwardPawn, &bishopPair, &rookOpen, &rookSemi,
    &knightOutpost, &bishopOutpost, kingAttack, safeCheck, &kingShield, &kingOpenFile,
    &kingSemiFile, &pawnThreat, &minorOnMajor, &rookOnQueen, &hanging, &tempo };
int paramLen[] = { 6, 384, 9, 14, 15, 28, 8, 8, 1, 1, 8, 1, 1, 1, 1, 1, 1, 1, 1, 1, 6, 6, 1, 1, 1,
    1, 1, 1, 1, 1 };
const char *paramName[] = { "material", "psqt", "knightMob", "bishopMob", "rookMob", "queenMob",
    "passedRank", "passedFree", "passedOwnKing", "passedEnemyKing", "phalanx", "pawnSupported",
    "doubledPawn", "isolatedPawn", "backwardPawn", "bishopPair", "rookOpen", "rookSemi",
    "knightOutpost", "bishopOutpost", "kingAttack", "safeCheck", "kingShield", "kingOpenFile",
    "kingSemiFile", "pawnThreat", "minorOnMajor", "rookOnQueen", "hanging", "tempo" };
int numParamBlocks = sizeof(paramLen) / sizeof(int);

int traceIndex(const Score *s)
{
    int base = 0;
    for (int i = 0; i < numParamBlocks; i++) {
        if (s >= paramBase[i] && s < paramBase[i] + paramLen[i])
            return base + (int)(s - paramBase[i]);
        base += paramLen[i];
    }
    printf("traceIndex: unknown param!\n");
    exit(1);
}
#define TRACE(c, s, n) trace.coef[traceIndex(&(s))][c] += (n)
#else
#define TRACE(c, s, n)
#endif

static const int phaseInc[6] = { 0, 1, 1, 2, 4, 0 };

struct EvalInfo {
    int mg[2], eg[2];
    U64 attacked[2];
    U64 attackedBy[2][6];
    U64 attacked2[2];
    U64 mobArea[2];
    U64 kz[2];
};

static inline void add(EvalInfo &ei, int c, const Score &s, int n = 1)
{
    ei.mg[c] += s.mg * n;
    ei.eg[c] += s.eg * n;
}

#define ADD(c, s, n) do { add(ei, c, s, n); TRACE(c, s, n); } while (0)

static inline int relRank(int c, int s) { return c == WHITE ? RANK_OF(s) : 7 - RANK_OF(s); }

static void evalPawns(const Board &b, EvalInfo &ei, int c)
{
    int them = c ^ 1;
    U64 mine = b.bb(c, PAWN), theirs = b.bb(them, PAWN);
    U64 p = mine;
    int ownKing = b.kingSq(c), enemyKing = b.kingSq(them);

    while (p) {
        int s = popLsb(p);
        int f = FILE_OF(s), r = relRank(c, s);
        int stop = c == WHITE ? s + 8 : s - 8;

        if (forwardMask[c][s] & mine)
            ADD(c, doubledPawn, 1);

        bool supported = pawnAttacks[them][s] & mine;
        if (supported)
            ADD(c, pawnSupported, 1);

        if (!(adjFiles[f] & mine))
            ADD(c, isolatedPawn, 1);
        else if (!supported && !(passedMask[them][stop] & adjFiles[f] & mine)
                 && (pawnAttacks[c][stop] & theirs))
            ADD(c, backwardPawn, 1);   // no friendly pawn can come to help and stop square is covered

        U64 side = 0;
        if (f > 0) side |= BIT(s - 1);
        if (f < 7) side |= BIT(s + 1);
        if (side & mine)
            ADD(c, phalanx[r], 1);

        if (!(passedMask[c][s] & theirs)) {
            ADD(c, passedRank[r], 1);
            if (!(forwardMask[c][s] & b.occ[BOTH]))
                ADD(c, passedFree[r], 1);
            // king distances only matter for advanced passers
            if (r >= 3) {
                int w = r - 2;
                ADD(c, passedOwnKing, distTable[ownKing][stop] * w);
                ADD(c, passedEnemyKing, distTable[enemyKing][stop] * w);
            }
        }
    }
}

static void evalPieces(const Board &b, EvalInfo &ei, int c)
{
    int them = c ^ 1;
    U64 occAll = b.occ[BOTH];
    U64 ownPawns = b.bb(c, PAWN), enemyPawns = b.bb(them, PAWN);

    for (int pt = KNIGHT; pt <= QUEEN; pt++) {
        U64 pcs = b.bb(c, pt);
        while (pcs) {
            int s = popLsb(pcs);
            U64 att;
            if (pt == KNIGHT) att = knightAttacks[s];
            else if (pt == BISHOP) att = bishopAttacks(s, occAll ^ b.bb(c, QUEEN));
            else if (pt == ROOK) att = rookAttacks(s, occAll ^ b.bb(c, QUEEN) ^ b.bb(c, ROOK));
            else att = queenAttacks(s, occAll);

            ei.attacked2[c] |= ei.attacked[c] & att;
            ei.attacked[c] |= att;
            ei.attackedBy[c][pt] |= att;

            int mob = popcount(att & ei.mobArea[c]);
            if (pt == KNIGHT) ADD(c, knightMob[mob], 1);
            else if (pt == BISHOP) ADD(c, bishopMob[mob], 1);
            else if (pt == ROOK) ADD(c, rookMob[mob], 1);
            else ADD(c, queenMob[mob], 1);

            int ka = popcount(att & ei.kz[them]);
            if (ka)
                ADD(c, kingAttack[pt], ka);

            if (pt == KNIGHT || pt == BISHOP) {
                int r = relRank(c, s);
                if (r >= 3 && r <= 5 && (pawnAttacks[them][s] & ownPawns)
                    && !(passedMask[c][s] & ~fileBB[FILE_OF(s)] & enemyPawns)) {
                    if (pt == KNIGHT) ADD(c, knightOutpost, 1);
                    else ADD(c, bishopOutpost, 1);
                }
            }
            if (pt == ROOK) {
                U64 file = fileBB[FILE_OF(s)];
                if (!(file & ownPawns)) {
                    if (!(file & enemyPawns)) ADD(c, rookOpen, 1);
                    else ADD(c, rookSemi, 1);
                }
            }
        }
    }

    if (popcount(b.bb(c, BISHOP)) >= 2)
        ADD(c, bishopPair, 1);
}

static void evalKing(const Board &b, EvalInfo &ei, int c)
{
    int them = c ^ 1;
    int ks = b.kingSq(c);
    U64 ownPawns = b.bb(c, PAWN);

    // pawn shelter
    // FIXME this shieldZone thing is ugly
    U64 shieldZone = passedMask[c][ks] & (c == WHITE ? (rankBB[RANK_OF(ks) + 1 > 7 ? 7 : RANK_OF(ks) + 1] | (RANK_OF(ks) + 2 <= 7 ? rankBB[RANK_OF(ks) + 2] : 0))
                                                     : (rankBB[RANK_OF(ks) - 1 < 0 ? 0 : RANK_OF(ks) - 1] | (RANK_OF(ks) - 2 >= 0 ? rankBB[RANK_OF(ks) - 2] : 0)));
    int shield = popcount(shieldZone & ownPawns);
    if (shield) ADD(c, kingShield, shield);

    int kf = FILE_OF(ks);
    for (int f = kf - 1; f <= kf + 1; f++) {
        if (f < 0 || f > 7) continue;
        if (!(fileBB[f] & ownPawns)) {
            if (!(fileBB[f] & b.bb(them, PAWN))) ADD(c, kingOpenFile, 1);
            else ADD(c, kingSemiFile, 1);
        }
    }

    // safe checks by the enemy
    // tried a quadratic king danger like SF but cant tune it with the linear tuner, maybe later
    if (b.bb(them, QUEEN) || popcount(b.occ[them]) > 4) {
        U64 safe = ~ei.attacked[c] & ~b.occ[them];
        U64 occAll = b.occ[BOTH];
        U64 bishopCheck = bishopAttacks(ks, occAll), rookCheck = rookAttacks(ks, occAll);
        int n;
        n = popcount(knightAttacks[ks] & ei.attackedBy[them][KNIGHT] & safe);
        if (n) ADD(them, safeCheck[KNIGHT], n);
        n = popcount(bishopCheck & ei.attackedBy[them][BISHOP] & safe);
        if (n) ADD(them, safeCheck[BISHOP], n);
        n = popcount(rookCheck & ei.attackedBy[them][ROOK] & safe);
        if (n) ADD(them, safeCheck[ROOK], n);
        n = popcount((bishopCheck | rookCheck) & ei.attackedBy[them][QUEEN] & safe);
        if (n) ADD(them, safeCheck[QUEEN], n);
    }
}

static void evalThreats(const Board &b, EvalInfo &ei, int c)
{
    int them = c ^ 1;
    U64 enemyNonPawn = b.occ[them] & ~b.bb(them, PAWN) & ~b.bb(them, KING);
    U64 majors = b.bb(them, ROOK) | b.bb(them, QUEEN);

    int n = popcount(ei.attackedBy[c][PAWN] & enemyNonPawn);
    if (n) ADD(c, pawnThreat, n);

    n = popcount((ei.attackedBy[c][KNIGHT] | ei.attackedBy[c][BISHOP]) & majors);
    if (n) ADD(c, minorOnMajor, n);

    n = popcount(ei.attackedBy[c][ROOK] & b.bb(them, QUEEN));
    if (n) ADD(c, rookOnQueen, n);

    n = popcount(enemyNonPawn & ei.attacked[c] & ~ei.attacked[them]);
    if (n) ADD(c, hanging, n);
}

// returns scale out of 64 for the eg part
static int scaleFactor(const Board &b, int egScore)
{
    int strong = egScore > 0 ? WHITE : BLACK;
    int weak = strong ^ 1;
    U64 strongPawns = b.bb(strong, PAWN);

    int npm[2];
    for (int c = 0; c < 2; c++)
        npm[c] = popcount(b.bb(c, KNIGHT)) * 3 + popcount(b.bb(c, BISHOP)) * 3
               + popcount(b.bb(c, ROOK)) * 5 + popcount(b.bb(c, QUEEN)) * 9;

    if (!strongPawns && npm[strong] - npm[weak] <= 3) {
        if (npm[strong] <= 3) return 0;
        return 8;
    }

    // opposite colored bishops
    if (npm[WHITE] == 3 && npm[BLACK] == 3 && popcount(b.bb(WHITE, BISHOP)) == 1
        && popcount(b.bb(BLACK, BISHOP)) == 1) {
        U64 dark = 0xAA55AA55AA55AA55ULL;
        bool wDark = b.bb(WHITE, BISHOP) & dark, bDark = b.bb(BLACK, BISHOP) & dark;
        if (wDark != bDark)
            return 24 + 4 * popcount(strongPawns) > 48 ? 48 : 24 + 4 * popcount(strongPawns);
    }
    return 64;
}

int clockEval(const Board &b, int value)
{
#ifndef TUNE
    if (nnLoaded) return value * (200 - b.fifty) / 200;
#endif
    return value;
}

int evaluate(const Board &b)
{
    return clockEval(b, unscaledEval(b));
}

SPSA_PARAM(evMat, 0, 0, 500)

int unscaledEval(const Board &b)
{
#ifndef TUNE
    if (nnLoaded) {
        b.updateAcc();
#ifdef NNCHECK
        Accumulator chk;
        nnRefresh(chk, b.sq);
        if (memcmp(&chk, &b.acc[b.hply], sizeof(chk))) {
            printf("acc broken! %s\n", b.getFen().c_str());
            exit(1);
        }
#endif
        int v = nnEvaluate(b, b.acc[b.hply]);
        // more material left, more chances to make something of an advantage
        if (evMat) {
            int mat = popcount(b.pieces[WP] | b.pieces[BP]) + 3 * popcount(b.pieces[WN] | b.pieces[BN] | b.pieces[WB] | b.pieces[BB])
                    + 5 * popcount(b.pieces[WR] | b.pieces[BR]) + 9 * popcount(b.pieces[WQ] | b.pieces[BQ]);
            v = v * (1024 + evMat * (mat - 50) / 50) / 1024;
        }
        return v;
    }
#endif
    EvalInfo ei;
    memset(&ei, 0, sizeof(ei));
#ifdef TUNE
    memset(&trace, 0, sizeof(trace));
#endif

    int phase = 0;
    for (int s = 0; s < 64; s++) {
        int p = b.sq[s];
        if (p == EMPTY) continue;
        int c = PCOLOR(p), pt = PTYPE(p);
        ADD(c, material[pt], 1);
        ADD(c, psqt[pt][c == WHITE ? s ^ 56 : s], 1);
        phase += phaseInc[pt];
    }
    if (phase > 24) phase = 24;

    for (int c = 0; c < 2; c++) {
        U64 pawns = b.bb(c, PAWN);
        U64 pa = c == WHITE ? ((pawns << 7) & ~fileBB[7]) | ((pawns << 9) & ~fileBB[0])
                            : ((pawns >> 9) & ~fileBB[7]) | ((pawns >> 7) & ~fileBB[0]);
        ei.attackedBy[c][PAWN] = pa;
        U64 ka = kingAttacks[b.kingSq(c)];
        ei.attackedBy[c][KING] = ka;
        ei.attacked2[c] = pa & ka;
        ei.attacked[c] = pa | ka;
        ei.kz[c] = kingZone[c][b.kingSq(c)];
    }
    for (int c = 0; c < 2; c++) {
        U64 blocked = b.bb(c, PAWN) & (c == WHITE ? b.occ[BOTH] >> 8 : b.occ[BOTH] << 8);
        ei.mobArea[c] = ~(ei.attackedBy[c ^ 1][PAWN] | blocked | b.bb(c, KING) | b.bb(c, QUEEN));
    }

    for (int c = 0; c < 2; c++) {
        evalPawns(b, ei, c);
        evalPieces(b, ei, c);
    }
    for (int c = 0; c < 2; c++) {
        evalKing(b, ei, c);
        evalThreats(b, ei, c);
    }

    ADD(b.side, tempo, 1);

    int mg = ei.mg[WHITE] - ei.mg[BLACK];
    int eg = ei.eg[WHITE] - ei.eg[BLACK];
    int scale = scaleFactor(b, eg);
#ifdef TUNE
    trace.phase = phase;
    trace.scale = scale;
#endif

    int score = (mg * phase + eg * (24 - phase) * scale / 64) / 24;
    return b.side == WHITE ? score : -score;
}

static void flipBoard(const Board &src, Board &dst)
{
    std::string fen = src.getFen();
    // rebuild fen with colors swapped and ranks mirrored
    std::string place = fen.substr(0, fen.find(' '));
    std::string rest = fen.substr(fen.find(' ') + 1);
    std::string ranks[8];
    int r = 0;
    for (char ch : place) {
        if (ch == '/') { r++; continue; }
        if (isalpha(ch)) ch = isupper(ch) ? tolower(ch) : toupper(ch);
        ranks[r] += ch;
    }
    std::string np;
    for (int i = 7; i >= 0; i--) {
        np += ranks[i];
        if (i) np += '/';
    }
    char stm = rest[0] == 'w' ? 'b' : 'w';
    std::string cas = rest.substr(2, rest.find(' ', 2) - 2), ncas;
    for (char ch : cas) {
        if (ch == '-') ncas += ch;
        else ncas += isupper(ch) ? tolower(ch) : toupper(ch);
    }
    std::string nf = np + " " + stm + " " + ncas + " - 0 1";
    dst.setFen(nf);
}

void evalDebug(Board &b)
{
    int e = evaluate(b);
    Board fl;
    flipBoard(b, fl);
    int e2 = evaluate(fl);
    printf("eval (stm): %d   flipped: %d %s\n", e, e2, e == e2 ? "" : "  <-- ASYMETRIC!!");
    if (nnLoaded) {
        b.updateAcc();
        Accumulator fresh;
        nnRefresh(fresh, b.sq);
        bool same = !memcmp(&fresh, &b.acc[b.hply], sizeof(Accumulator));
        printf("nnue: %d (incremental)  %d (refresh)  %s\n", nnEvaluate(b, b.acc[b.hply]),
               nnEvaluate(b, fresh), same ? "ok" : "MISMATCH");
    }
}
