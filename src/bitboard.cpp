#include "bitboard.h"
#include <cstdio>
#include <cstdlib>

U64 pawnAttacks[2][64];
U64 knightAttacks[64];
U64 kingAttacks[64];
U64 fileBB[8], rankBB[8], adjFiles[8];
U64 passedMask[2][64];
U64 forwardMask[2][64];
U64 kingZone[2][64];
int distTable[64][64];

struct Magic {
    U64 mask;
    U64 magic;
    U64 *attacks;
    int shift;
};

static Magic bishopM[64], rookM[64];
static U64 rookTable[0x19000];
static U64 bishopTable[0x1480];

static const int rookDirs[4][2] = { {1,0}, {-1,0}, {0,1}, {0,-1} };
static const int bishopDirs[4][2] = { {1,1}, {1,-1}, {-1,1}, {-1,-1} };

static U64 slow_slide(int sq, U64 occ, const int dirs[4][2])
{
    U64 att = 0;
    int r0 = sq / 8, f0 = sq % 8;
    for (int i = 0; i < 4; i++) {
        int r = r0 + dirs[i][0], f = f0 + dirs[i][1];
        while (r >= 0 && r < 8 && f >= 0 && f < 8) {
            U64 b = 1ULL << (r * 8 + f);
            att |= b;
            if (occ & b) break;
            r += dirs[i][0];
            f += dirs[i][1];
        }
    }
    return att;
}

static U64 rng_state = 0x2545F4914F6CDD1DULL;
static U64 rand64() {
    rng_state ^= rng_state >> 12;
    rng_state ^= rng_state << 25;
    rng_state ^= rng_state >> 27;
    return rng_state * 2685821657736338717ULL;
}

static void initMagic(int sq, Magic &m, U64 *table, const int dirs[4][2])
{
    U64 edges = ((rankBB[0] | rankBB[7]) & ~rankBB[RANK_OF(sq)]) |
                ((fileBB[0] | fileBB[7]) & ~fileBB[FILE_OF(sq)]);
    m.mask = slow_slide(sq, 0, dirs) & ~edges;
    int bits = popcount(m.mask);
    m.shift = 64 - bits;
    m.attacks = table;

    static U64 occs[4096], atts[4096], used[4096];
    int n = 0;
    U64 sub = 0;
    do {
        occs[n] = sub;
        atts[n] = slow_slide(sq, sub, dirs);
        n++;
        sub = (sub - m.mask) & m.mask;
    } while (sub);

    for (;;) {
        U64 magic = rand64() & rand64() & rand64();
        if (popcount((m.mask * magic) & 0xFF00000000000000ULL) < 6)
            continue;
        memset(used, 0, sizeof(U64) * n);
        bool ok = true;
        for (int i = 0; i < n; i++) {
            unsigned idx = (unsigned)((occs[i] * magic) >> m.shift);
            if (!used[idx])
                used[idx] = atts[i];
            else if (used[idx] != atts[i]) {
                ok = false;
                break;
            }
        }
        if (ok) {
            m.magic = magic;
            for (int i = 0; i < n; i++) table[i] = used[i];
            return;
        }
    }
}

U64 bishopAttacks(int sq, U64 occ) {
    const Magic &m = bishopM[sq];
    return m.attacks[((occ & m.mask) * m.magic) >> m.shift];
}

U64 rookAttacks(int sq, U64 occ) {
    const Magic &m = rookM[sq];
    return m.attacks[((occ & m.mask) * m.magic) >> m.shift];
}

void initBitboards()
{
    for (int i = 0; i < 8; i++) {
        fileBB[i] = 0x0101010101010101ULL << i;
        rankBB[i] = 0xFFULL << (8 * i);
    }
    for (int f = 0; f < 8; f++) {
        adjFiles[f] = 0;
        if (f > 0) adjFiles[f] |= fileBB[f - 1];
        if (f < 7) adjFiles[f] |= fileBB[f + 1];
    }

    for (int sq = 0; sq < 64; sq++) {
        int r = RANK_OF(sq), f = FILE_OF(sq);
        U64 b = BIT(sq);

        pawnAttacks[WHITE][sq] = ((b << 7) & ~fileBB[7]) | ((b << 9) & ~fileBB[0]);
        pawnAttacks[BLACK][sq] = ((b >> 9) & ~fileBB[7]) | ((b >> 7) & ~fileBB[0]);

        knightAttacks[sq] = 0;
        const int kn[8][2] = { {1,2},{2,1},{2,-1},{1,-2},{-1,-2},{-2,-1},{-2,1},{-1,2} };
        for (int i = 0; i < 8; i++) {
            int rr = r + kn[i][0], ff = f + kn[i][1];
            if (rr >= 0 && rr < 8 && ff >= 0 && ff < 8)
                knightAttacks[sq] |= BIT(rr * 8 + ff);
        }
        kingAttacks[sq] = 0;
        for (int dr = -1; dr <= 1; dr++)
            for (int df = -1; df <= 1; df++) {
                if (!dr && !df) continue;
                int rr = r + dr, ff = f + df;
                if (rr >= 0 && rr < 8 && ff >= 0 && ff < 8)
                    kingAttacks[sq] |= BIT(rr * 8 + ff);
            }

        forwardMask[WHITE][sq] = forwardMask[BLACK][sq] = 0;
        for (int rr = r + 1; rr < 8; rr++) forwardMask[WHITE][sq] |= BIT(rr * 8 + f);
        for (int rr = r - 1; rr >= 0; rr--) forwardMask[BLACK][sq] |= BIT(rr * 8 + f);

        passedMask[WHITE][sq] = forwardMask[WHITE][sq];
        passedMask[BLACK][sq] = forwardMask[BLACK][sq];
        if (f > 0) {
            passedMask[WHITE][sq] |= forwardMask[WHITE][sq - 1];
            passedMask[BLACK][sq] |= forwardMask[BLACK][sq - 1];
        }
        if (f < 7) {
            passedMask[WHITE][sq] |= forwardMask[WHITE][sq + 1];
            passedMask[BLACK][sq] |= forwardMask[BLACK][sq + 1];
        }

        for (int s2 = 0; s2 < 64; s2++) {
            int dr = abs(r - RANK_OF(s2)), df = abs(f - FILE_OF(s2));
            distTable[sq][s2] = dr > df ? dr : df;
        }
    }

    for (int sq = 0; sq < 64; sq++) {
        U64 z = kingAttacks[sq] | BIT(sq);
        kingZone[WHITE][sq] = z | (z << 8);
        kingZone[BLACK][sq] = z | (z >> 8);
    }

    U64 *rt = rookTable, *bt = bishopTable;
    for (int sq = 0; sq < 64; sq++) {
        initMagic(sq, rookM[sq], rt, rookDirs);
        rt += 1ULL << (64 - rookM[sq].shift);
        initMagic(sq, bishopM[sq], bt, bishopDirs);
        bt += 1ULL << (64 - bishopM[sq].shift);
    }
}

void printBB(U64 b)
{
    for (int r = 7; r >= 0; r--) {
        for (int f = 0; f < 8; f++)
            printf(" %c", (b >> (r * 8 + f)) & 1 ? 'X' : '.');
        printf("\n");
    }
    printf("\n");
}
