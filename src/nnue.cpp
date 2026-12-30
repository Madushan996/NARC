#include "nnue.h"
#include "board.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>
#include <algorithm>
#include <type_traits>

#ifdef __AVX2__
#include <immintrin.h>
#endif
#include "plus_compat.h"

Network net;
bool nnLoaded = false;
static int netGeneration = 0;   // bumped on every load, so caches know when they are stale


#ifdef NN_EMBED
// net gets baked into the exe, see makefile
#ifndef NN_UNIVERSAL   // there tools/universal_main.cpp has it, once for all versions
asm(".section .rodata\n"
    ".balign 64\n"
    ".global embeddedNet\n"
    "embeddedNet:\n"
    ".incbin \"" NN_EMBED "\"\n"
    ".global embeddedNetEnd\n"
    "embeddedNetEnd:\n"
    ".text\n");
#endif
extern "C" const unsigned char embeddedNet[];
extern "C" const unsigned char embeddedNetEnd[];
#endif

// rank 1 and 2 every square has its own bucket, after that file pairs
const int kingBucket[64] = {
     0,  1,  2,  3,  3,  2,  1,  0,
     4,  5,  6,  7,  7,  6,  5,  4,
     8,  8,  9,  9,  9,  9,  8,  8,
    10, 10, 11, 11, 11, 11, 10, 10,
    12, 12, 13, 13, 13, 13, 12, 12,
    12, 12, 13, 13, 13, 13, 12, 12,
    14, 14, 15, 15, 15, 15, 14, 14,
    14, 14, 15, 15, 15, 15, 14, 14,
};

static std::vector<int16_t> netMem;

static bool loadSentinelFromMemory(const unsigned char *p, size_t len)
{
    if (len < 60 || memcmp(p, "DRNNUE08", 8)) {
        printf("info string not a DRNNUE08 net\n");
        return false;
    }
    uint32_t h[13];
    memcpy(h, p + 8, sizeof(h));
    // inputs hidden buckets kb qa qb scale shared pawnunits pawnft classes kpunits kpft
    if (h[0] != 768 * NN_KB || h[1] != NN_HIDDEN || h[2] != NN_BUCKETS || h[3] != NN_KB
        || h[4] != NN_QA || h[5] != NN_QB || h[6] != NN_SCALE || h[7] != NN_SHARED
        || h[8] != NN_PAWN_UNITS || h[9] != NN_PAWN_FT || h[10] != 4
        || h[11] != NN_KP_UNITS || h[12] != NN_KP_FT) {
        printf("info string net has the wrong shape\n");
        return false;
    }

    const size_t sizes[] = {
        768 * NN_SHARED,
        768 * NN_KB * NN_KLANE,
        NN_HIDDEN,
        NN_PAWN_FT * NN_PAWN_UNITS, NN_PAWN_UNITS,
        NN_KP_FT * NN_KP_UNITS, NN_KP_UNITS,
        NN_BUCKETS * 2 * NN_HIDDEN,
        NN_BUCKETS * 2 * NN_PAWN_UNITS,
        NN_BUCKETS * 2 * NN_KP_UNITS,
    };
    size_t total = 0;
    for (size_t s : sizes) total += s;
    if (len < 60 + total * 2 + 4 * NN_BUCKETS) {
        printf("info string net file too short\n");
        return false;
    }

    // +32 so every table can start on a 64 byte boundry
    netMem.assign(total + 32 * 10, 0);
    int16_t *tables[10];
    int16_t *dst = netMem.data();
    const unsigned char *src = p + 60;
    for (int i = 0; i < 10; i++) {
        while ((uintptr_t)dst & 63) dst++;
        tables[i] = dst;
        memcpy(dst, src, sizes[i] * 2);
        src += sizes[i] * 2;
        dst += sizes[i];
    }
    net.ftShared = tables[0];
    net.ftKing   = tables[1];
    net.ftBias   = tables[2];
    net.pawnW    = tables[3];
    net.pawnB    = tables[4];
    net.kpW      = tables[5];
    net.kpB      = tables[6];
    net.outW     = tables[7];
    net.outPawn  = tables[8];
    net.outKp    = tables[9];
    memcpy(net.outB, src, sizeof(net.outB));

    nnLoaded = true;
    netGeneration++;
    nnPrepareCache(nnMainCache());
    return true;
}

namespace {
constexpr int PLUS_SIDE = NN_HIDDEN + NN_PAWN_UNITS + NN_KP_UNITS;
constexpr int PLUS_INPUT = 2 * PLUS_SIDE;
constexpr int PLUS_WIDTH = 32;
constexpr int PLUS_ACT = 128;
constexpr int PLUS_WEIGHT = 256;
constexpr size_t PLUS_BASE_BYTES = 7763324;

struct PlusBranch {
    // Interleave successive input weights for each output to use vpmaddwd.
    alignas(32) int16_t first[PLUS_INPUT / 2][2 * PLUS_WIDTH];
    alignas(32) int16_t second[PLUS_WIDTH / 2][2 * PLUS_WIDTH];
    alignas(32) int32_t firstBias[PLUS_WIDTH], secondBias[PLUS_WIDTH];
    alignas(32) int16_t output[NN_BUCKETS][PLUS_WIDTH];
};
PlusBranch plus;

template<typename T>
bool plusRange(const T &value, int bound)
{
    if constexpr (std::is_array_v<T>) {
        for (const auto &element : value)
            if (!plusRange(element, bound)) return false;
        return true;
    } else {
        return value >= -bound && value <= bound;
    }
}
}

// The Sentinel Plus branch: two hidden layers of 32 on top of the same accumulators,
// added to the plain Sentinel output. Written with AVX2 operations, plus_compat.h
// stands in for them on older CPUs with the same results.
//  - main inputs are packed to u8 and visited in non-zero groups of four, found
//    with a movemask instead of one unpredictable branch per pair
//  - groups whose neighbouring weights sum to at most 127 (absolute) use vpmaddubsw,
//    and two of them share one vpmaddwd: 128*127*2 < 32768, so neither the products
//    nor their sum can overflow. The other groups keep 16 bit weights
//  - the pawn and king-pawn inputs only change with the pawns and kings, so their
//    share of the first layer is cached, the pawn part in the NNPawnEntry and the
//    total in the KpEntry
namespace {
constexpr int PLUS_GROUPS = NN_HIDDEN / 4;   // per side
constexpr int PLUS_LIVE = 24;   // the packer puts the hidden neurons that never fire last
constexpr int PLUS_VECS = PLUS_LIVE / 8;
struct PlusFast {
    alignas(64) int8_t narrow[2][PLUS_GROUPS][4 * PLUS_LIVE];
    alignas(64) int16_t wide[2][PLUS_GROUPS][2][2 * PLUS_LIVE];
    alignas(64) uint32_t wideMask[2][PLUS_GROUPS / 32];
    uint64_t bits[256];   // positions of the set bits, one per byte
};
PlusFast fast;

void plusPrepare()
{
    memset(fast.wideMask, 0, sizeof(fast.wideMask));
    for (int s = 0; s < 2; s++)
        for (int g = 0; g < PLUS_GROUPS; g++)
            for (int k = 0; k < 4; k++)
                for (int o = 0; o < PLUS_LIVE; o++) {
                    // vpackuswb swaps the middle two pairs of groups, the tables follow that
                    const int from = (g & 6) == 2 ? g + 2 : (g & 6) == 4 ? g - 2 : g;
                    int w = plus.first[(s * PLUS_SIDE + 4 * from + k) / 2][2 * o + (k & 1)];
                    fast.narrow[s][g][4 * o + k] = int8_t(w);
                    fast.wide[s][g][k / 2][2 * o + (k & 1)] = int16_t(w);
                    const int other = plus.first[(s * PLUS_SIDE + 4 * from + k) / 2][2 * o + (~k & 1)];
                    if (abs(w) + abs(other) > 127) fast.wideMask[s][g / 32] |= 1u << (g % 32);
                }
    for (int m = 0; m < 256; m++) {
        int n = 0;
        fast.bits[m] = 0;
        for (int i = 0; i < 8; i++)
            if (m >> i & 1) fast.bits[m] |= uint64_t(i) << (8 * n++);
    }
}

}

static bool loadFromMemory(const unsigned char *p, size_t len)
{
    constexpr size_t payloadBytes = sizeof(plus.first) + sizeof(plus.second)
        + sizeof(plus.firstBias) + sizeof(plus.secondBias) + sizeof(plus.output);
    if (len != 8 + PLUS_BASE_BYTES + payloadBytes || memcmp(p, "SPLUS001", 8) != 0) {
        printf("info string invalid Sentinel Plus network header or size\n");
        return false;
    }
    PlusBranch candidate;
    const auto *data = p + 8 + PLUS_BASE_BYTES;
    const auto read = [&data](auto &field) {
        memcpy(&field, data, sizeof(field));
        data += sizeof(field);
    };
    read(candidate.first);
    read(candidate.second);
    read(candidate.firstBias);
    read(candidate.secondBias);
    read(candidate.output);
    if (!plusRange(candidate.first, 2 * PLUS_WEIGHT)
        || !plusRange(candidate.second, 2 * PLUS_WEIGHT)
        || !plusRange(candidate.firstBias, 4 * PLUS_ACT * PLUS_WEIGHT)
        || !plusRange(candidate.secondBias, 4 * PLUS_ACT * PLUS_WEIGHT)
        || !plusRange(candidate.output, 2 * PLUS_WEIGHT)) {
        printf("info string invalid Sentinel Plus branch weights\n");
        return false;
    }
    if (!loadSentinelFromMemory(p + 8, PLUS_BASE_BYTES)) return false;
    plus = candidate;
    plusPrepare();
    return true;
}

bool nnLoadEmbedded()
{
#ifdef NN_EMBED
    return loadFromMemory(embeddedNet, (size_t)(embeddedNetEnd - embeddedNet));
#else
    return false;
#endif
}

bool nnLoad(const char *file)
{
    FILE *f = fopen(file, "rb");
    if (!f) return false;
    std::vector<unsigned char> buf;
    unsigned char tmp[1 << 16];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0)
        buf.insert(buf.end(), tmp, tmp + n);
    fclose(f);
    return loadFromMemory(buf.data(), buf.size());
}

void nnApply(int16_t *dst, const int16_t *src, const NNRow *adds, int na, const NNRow *subs, int ns)
{
#ifdef __AVX2__
    // 256 values at a time in 16 registers, so dst only gets written once
    for (int t = 0; t < NN_HIDDEN; t += 256) {
        __m256i r[16];
        for (int k = 0; k < 16; k++) r[k] = _mm256_load_si256((const __m256i *)(src + t) + k);
        for (int a = 0; a < na; a++) {
            const __m256i *w = (const __m256i *)(t < NN_SHARED ? adds[a].s + t : adds[a].k + (t - NN_SHARED));
            for (int k = 0; k < 16; k++) r[k] = _mm256_add_epi16(r[k], _mm256_load_si256(w + k));
        }
        for (int a = 0; a < ns; a++) {
            const __m256i *w = (const __m256i *)(t < NN_SHARED ? subs[a].s + t : subs[a].k + (t - NN_SHARED));
            for (int k = 0; k < 16; k++) r[k] = _mm256_sub_epi16(r[k], _mm256_load_si256(w + k));
        }
        for (int k = 0; k < 16; k++) _mm256_store_si256((__m256i *)(dst + t) + k, r[k]);
    }
#else
    // the same with the 16 registers of 8 values that SSE2 has
    for (int t = 0; t < NN_HIDDEN; t += 128) {
        __m128i r[16];
        for (int k = 0; k < 16; k++) r[k] = _mm_load_si128((const __m128i *)(src + t) + k);
        for (int a = 0; a < na; a++) {
            const __m128i *w = (const __m128i *)(t < NN_SHARED ? adds[a].s + t : adds[a].k + (t - NN_SHARED));
            for (int k = 0; k < 16; k++) r[k] = _mm_add_epi16(r[k], _mm_load_si128(w + k));
        }
        for (int a = 0; a < ns; a++) {
            const __m128i *w = (const __m128i *)(t < NN_SHARED ? subs[a].s + t : subs[a].k + (t - NN_SHARED));
            for (int k = 0; k < 16; k++) r[k] = _mm_sub_epi16(r[k], _mm_load_si128(w + k));
        }
        for (int k = 0; k < 16; k++) _mm_store_si128((__m128i *)(dst + t) + k, r[k]);
    }
#endif
}

// "finny table": for every side and king bucket keep the last accumulator we
// built there + what the board looked like, then a refresh is just the diff
struct RefreshEntry {
    alignas(64) int16_t v[NN_HIDDEN];
    U64 pcs[12];
};


void nnRefreshSide(Accumulator &a, int persp, const int *squares, int ksq)
{
    NNView v = nnView(persp, ksq);
    int16_t *acc = a.v[persp];
    memcpy(acc, net.ftBias, sizeof(int16_t) * NN_HIDDEN);
    for (int s = 0; s < 64; s++) {
        if (squares[s] == EMPTY) continue;
        int l = nnLocal(persp, v, squares[s], s);
        nnRowAdd(acc, net.ftShared + l * NN_SHARED, net.ftKing + (v.base + l) * NN_KLANE);
    }
}

void nnRefresh(Accumulator &a, const int *squares)
{
    int wk = -1, bk = -1;
    for (int s = 0; s < 64; s++) {
        if (squares[s] == WK) wk = s;
        if (squares[s] == BK) bk = s;
    }
    if (wk < 0 || bk < 0) return;   // half set up board, nothing to do
    nnRefreshSide(a, WHITE, squares, wk);
    nnRefreshSide(a, BLACK, squares, bk);
}

// ---------------- pawn lane ----------------

static inline U64 aboveRank(int r) { return r >= 7 ? 0 : ~0ULL << (8 * (r + 1)); }
static inline U64 belowRank(int r) { return r <= 0 ? 0 : ~0ULL >> (8 * (8 - r)); }

// own pawns go up the board. feature = 128*kind + 64*owner + sq
// kinds: pawn, passed, isolated, doubled, backward, connected. then the open file stuff at 768+
static int pawnFeatures(U64 own, U64 opp, uint16_t *out)
{
    int n = 0;
    for (int o = 0; o < 2; o++) {
        U64 us = o ? opp : own, them = o ? own : opp;
        U64 b = us;
        while (b) {
            int s = popLsb(b), f = s & 7, r = s >> 3;
            U64 fm = fileBB[f], am = adjFiles[f];
            U64 ahead = o ? belowRank(r) : aboveRank(r);
            U64 behindOrLevel = o ? ~belowRank(r) : ~aboveRank(r);
            bool passed = !(them & (fm | am) & ahead);
            bool isolated = !(us & am);
            bool doubled = (us & fm & ahead) != 0;
            bool support = (us & am & behindOrLevel) != 0;
            int stop2 = o ? r - 2 : r + 2;
            bool stopHit = stop2 >= 0 && stop2 <= 7 && (them & am & rankBB[stop2]);
            int back = o ? r + 1 : r - 1;
            bool connected = (us & am & rankBB[r]) || (back >= 0 && back <= 7 && (us & am & rankBB[back]));

            int base = 64 * o + s;
            out[n++] = base;
            if (passed)              out[n++] = 128 + base;
            if (isolated)            out[n++] = 256 + base;
            if (doubled)             out[n++] = 384 + base;
            if (!support && stopHit) out[n++] = 512 + base;
            if (connected)           out[n++] = 640 + base;
        }
    }
    for (int f = 0; f < 8; f++) {
        bool a = own & fileBB[f], e = opp & fileBB[f];
        if (!a && !e) out[n++] = 768 + f;
        if (!a && e)  out[n++] = 776 + f;
        if (a && !e)  out[n++] = 784 + f;
    }
    return n;
}

// king-pawn lane, for one colour seen from its own side
static int kpFeatures(U64 own, U64 opp, int ksq, int esq, uint16_t *out)
{
    int n = 0;
    int kr = ksq >> 3, kf = ksq & 7, er = esq >> 3, ef = esq & 7;
    int c = std::min(std::max(kf, 1), 6);
    U64 fromKing = ~0ULL << (8 * kr);
    for (int f = c - 1; f <= c + 1; f++) {
        U64 o = own & fileBB[f] & fromKing, e = opp & fileBB[f] & fromKing;
        int vo = o ? (lsb(o) >> 3) : 0;
        int ve = e ? (lsb(e) >> 3) : 0;
        int blocked = ve > 0 && (own & BIT(8 * (ve - 1) + f)) ? 1 : 0;
        out[n++] = 8 * f + vo;
        out[n++] = 64 + 2 * (8 * f + ve) + blocked;
    }
    out[n++] = 192 + 4 * kf + ((own & fileBB[kf]) ? 1 : 0) + ((opp & fileBB[kf]) ? 2 : 0);

    U64 b = own;
    while (b) {
        int s = popLsb(b), f = s & 7, r = s >> 3;
        if (opp & (fileBB[f] | adjFiles[f]) & aboveRank(r)) continue;   // not passed
        int dPawn = r == 1 ? 5 : 7 - r;
        int dDef = std::max(7 - er, abs(ef - f));
        out[n++] = 224 + 8 * r + std::min(std::max(dDef - dPawn, -2), 5) + 2;
        out[n++] = 288 + 8 * r + std::min(7, std::max(abs(kr - r), abs(kf - f)));
    }
    return n;
}

// the lanes only change with the pawns (and kings), so the cache keeps their
// hidden units and their finished share of the output for each side to move and
// piece count bucket. the output part is only worked out for the buckets that
// actually come up (most entries only ever see one or two of the 8)
struct NNPawnEntry {
    U64 wp, bp;
    int cls;
    bool used;
    uint8_t done;   // bit per piece count bucket that out[][] has
    int32_t out[2][8];
    alignas(32) int16_t v[2][NN_PAWN_UNITS];
    uint8_t plusDone;   // bit per side to move that plusSum has
    alignas(32) int32_t plusSum[2][24];
};

struct KpEntry {
    U64 wp, bp;
    int wk, bk;
    bool used;
    uint8_t done;
    int32_t out[2][8];
    alignas(32) int16_t v[2][NN_KP_UNITS];
    uint8_t plusDone;   // bit per side to move that plusSum has
    alignas(32) int32_t plusSum[2][24];
};

static inline int64_t screluDot(const int16_t *x, const int16_t *w, int n);

static int pawnClass(U64 wp, U64 bp)
{
    int locked = popcount(wp & (bp >> 8));
    int open = 0;
    for (int fl = 0; fl < 8; fl++)
        if (!((wp | bp) & fileBB[fl])) open++;
    return locked >= 2 ? 0 : open <= 1 ? 1 : open <= 3 ? 2 : 3;
}

struct NNCache {
    RefreshEntry refresh[2][NN_KB * 2];
    NNPawnEntry pawn[4096];
    KpEntry kp[4096];
    NNPawnEntry *lastPawn;
    KpEntry *lastKp;
    int generation;   // of the net it was filled with
};

NNCache *nnMainCache()
{
    static NNCache *main = nnNewCache();
    return main;
}

NNCache *nnNewCache()
{
    NNCache *c = new NNCache;
    c->generation = -1;
    nnPrepareCache(c);
    return c;
}

void nnFreeCache(NNCache *c)
{
    delete c;
}

void nnPrepareCache(NNCache *c)
{
    if (c->generation == netGeneration || !nnLoaded) return;
    for (int s = 0; s < 2; s++)
        for (int k = 0; k < NN_KB * 2; k++) {
            memcpy(c->refresh[s][k].v, net.ftBias, sizeof(int16_t) * NN_HIDDEN);
            memset(c->refresh[s][k].pcs, 0, sizeof(c->refresh[s][k].pcs));
        }
    for (auto &e : c->pawn) e.used = false;
    for (auto &e : c->kp) e.used = false;
    c->lastPawn = c->pawn;
    c->lastKp = c->kp;
    c->generation = netGeneration;
}

void nnRefreshCached(NNCache &c, Accumulator &a, int persp, const U64 *pieces, int ksq)
{
    NNView v = nnView(persp, ksq);
    RefreshEntry &e = c.refresh[persp][v.key];
    NNRow adds[32], subs[32];
    int na = 0, ns = 0;
    for (int p = 0; p < 12; p++) {
        U64 plus = pieces[p] & ~e.pcs[p], minus = e.pcs[p] & ~pieces[p];
        while (plus) adds[na++] = nnRow(persp, v, p, popLsb(plus));
        while (minus) subs[ns++] = nnRow(persp, v, p, popLsb(minus));
        e.pcs[p] = pieces[p];
    }
    nnApply(e.v, e.v, adds, na, subs, ns);
    memcpy(a.v[persp], e.v, sizeof(e.v));
}

static inline U64 flipBB(U64 b) { return __builtin_bswap64(b); }

// adds the rows of a small lane with the sums kept in registers
template<int Vecs>
static inline void addRows(int16_t *a, const int16_t *table, const uint16_t *f, int n)
{
    __m256i r[Vecs];
    for (int i = 0; i < Vecs; i++) r[i] = _mm256_load_si256((const __m256i *)a + i);
    for (int k = 0; k < n; k++) {
        const __m256i *w = (const __m256i *)(table + f[k] * 16 * Vecs);
        for (int i = 0; i < Vecs; i++) r[i] = _mm256_add_epi16(r[i], _mm256_loadu_si256(w + i));
    }
    for (int i = 0; i < Vecs; i++) _mm256_store_si256((__m256i *)a + i, r[i]);
}

static NNPawnEntry &pawnEntry(NNCache &c, U64 wp, U64 bp)
{
    // most evals have the same pawns as the one before, skip the table then
    NNPawnEntry *last = c.lastPawn;
    if (last->used && last->wp == wp && last->bp == bp) return *last;
    U64 h = (wp * 0x9E3779B97F4A7C15ULL) ^ (bp * 0xC2B2AE3D27D4EB4FULL);
    NNPawnEntry &e = c.pawn[h >> 52];
    c.lastPawn = &e;
    if (e.used && e.wp == wp && e.bp == bp) return e;

    uint16_t f[NN_PAWN_FT];
    int16_t (*v)[NN_PAWN_UNITS] = e.v;
    for (int c = 0; c < 2; c++) {
        U64 own = c == WHITE ? wp : flipBB(bp);
        U64 opp = c == WHITE ? bp : flipBB(wp);
        int n = pawnFeatures(own, opp, f);
        int16_t *a = v[c];
        memcpy(a, net.pawnB, sizeof(v[c]));
        addRows<NN_PAWN_UNITS / 16>(a, net.pawnW, f, n);
    }
    e.cls = pawnClass(wp, bp);
    e.done = e.plusDone = 0;
    e.wp = wp; e.bp = bp; e.used = true;
    return e;
}

static KpEntry &kpEntry(NNCache &c, U64 wp, U64 bp, int wk, int bk)
{
    KpEntry *last = c.lastKp;
    if (last->used && last->wp == wp && last->bp == bp && last->wk == wk && last->bk == bk) return *last;
    U64 h = (wp * 0x9E3779B97F4A7C15ULL) ^ (bp * 0xC2B2AE3D27D4EB4FULL) ^ ((U64)(wk * 64 + bk) * 0x165667B19E3779F9ULL);
    KpEntry &e = c.kp[h >> 52];
    c.lastKp = &e;
    if (e.used && e.wp == wp && e.bp == bp && e.wk == wk && e.bk == bk) return e;

    uint16_t f[2][96];
    int cnt[2];
    cnt[WHITE] = kpFeatures(wp, bp, wk, bk, f[WHITE]);
    cnt[BLACK] = kpFeatures(flipBB(bp), flipBB(wp), bk ^ 56, wk ^ 56, f[BLACK]);
    int16_t (*v)[NN_KP_UNITS] = e.v;
    for (int persp = 0; persp < 2; persp++) {
        int16_t *a = v[persp];
        memcpy(a, net.kpB, sizeof(v[persp]));
        for (int side = 0; side < 2; side++) {
            int c = side == 0 ? persp : persp ^ 1;
            addRows<NN_KP_UNITS / 16>(a, net.kpW + side * (NN_KP_FT / 2) * NN_KP_UNITS, f[c], cnt[c]);
        }
    }
    e.done = e.plusDone = 0;
    e.wp = wp; e.bp = bp; e.wk = wk; e.bk = bk; e.used = true;
    return e;
}

// ---------------- output ----------------

// sum of clamp(x,0,QA)^2 * w. x*w fits in 16 bits since |w| <= 127
static inline int64_t screluDot(const int16_t *x, const int16_t *w, int n)
{
#ifdef __AVX2__
    if (n % 16 == 0) {
        const __m256i zero = _mm256_setzero_si256(), qa = _mm256_set1_epi16(NN_QA);
        __m256i s = _mm256_setzero_si256();
        for (int i = 0; i < n; i += 16) {
            __m256i v = _mm256_load_si256((const __m256i *)(x + i));
            v = _mm256_min_epi16(_mm256_max_epi16(v, zero), qa);
            __m256i vw = _mm256_mullo_epi16(v, _mm256_load_si256((const __m256i *)(w + i)));
            s = _mm256_add_epi32(s, _mm256_madd_epi16(vw, v));
        }
        alignas(32) int32_t l[8];
        _mm256_store_si256((__m256i *)l, s);
        return (int64_t)l[0] + l[1] + l[2] + l[3] + l[4] + l[5] + l[6] + l[7];
    }
#endif
    int64_t s = 0;
    for (int i = 0; i < n; i++) {
        int v = x[i] < 0 ? 0 : (x[i] > NN_QA ? NN_QA : x[i]);
        s += (int16_t)(v * w[i]) * v;
    }
    return s;
}

// both sides of the big layer in one go, 4 chains so the adds dont wait on each other
static inline int64_t screluDot2(const int16_t *x0, const int16_t *x1, const int16_t *w0, const int16_t *w1)
{
#ifdef __AVX2__
    const __m256i zero = _mm256_setzero_si256(), qa = _mm256_set1_epi16(NN_QA);
    __m256i s0 = zero, s1 = zero, s2 = zero, s3 = zero;
    for (int i = 0; i < NN_HIDDEN; i += 32) {
        __m256i a = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256((const __m256i *)(x0 + i)), zero), qa);
        __m256i b = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256((const __m256i *)(x0 + i + 16)), zero), qa);
        __m256i c = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256((const __m256i *)(x1 + i)), zero), qa);
        __m256i d = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256((const __m256i *)(x1 + i + 16)), zero), qa);
        s0 = _mm256_add_epi32(s0, _mm256_madd_epi16(_mm256_mullo_epi16(a, _mm256_load_si256((const __m256i *)(w0 + i))), a));
        s1 = _mm256_add_epi32(s1, _mm256_madd_epi16(_mm256_mullo_epi16(b, _mm256_load_si256((const __m256i *)(w0 + i + 16))), b));
        s2 = _mm256_add_epi32(s2, _mm256_madd_epi16(_mm256_mullo_epi16(c, _mm256_load_si256((const __m256i *)(w1 + i))), c));
        s3 = _mm256_add_epi32(s3, _mm256_madd_epi16(_mm256_mullo_epi16(d, _mm256_load_si256((const __m256i *)(w1 + i + 16))), d));
    }
    // each chain is 32 products of at most 255*255*127, no overflow
    __m256i lo = _mm256_add_epi64(_mm256_cvtepi32_epi64(_mm256_castsi256_si128(s0)), _mm256_cvtepi32_epi64(_mm256_extracti128_si256(s0, 1)));
    lo = _mm256_add_epi64(lo, _mm256_add_epi64(_mm256_cvtepi32_epi64(_mm256_castsi256_si128(s1)), _mm256_cvtepi32_epi64(_mm256_extracti128_si256(s1, 1))));
    lo = _mm256_add_epi64(lo, _mm256_add_epi64(_mm256_cvtepi32_epi64(_mm256_castsi256_si128(s2)), _mm256_cvtepi32_epi64(_mm256_extracti128_si256(s2, 1))));
    lo = _mm256_add_epi64(lo, _mm256_add_epi64(_mm256_cvtepi32_epi64(_mm256_castsi256_si128(s3)), _mm256_cvtepi32_epi64(_mm256_extracti128_si256(s3, 1))));
    alignas(32) int64_t l[4];
    _mm256_store_si256((__m256i *)l, lo);
    return l[0] + l[1] + l[2] + l[3];
#else
    return screluDot(x0, w0, NN_HIDDEN) + screluDot(x1, w1, NN_HIDDEN);
#endif
}

namespace {
template<int Denominator>
constexpr int roundNearest(int64_t value)
{
    int64_t magnitude = value < 0 ? -value : value;
    int quotient = int(magnitude / Denominator);
    int64_t twice = (magnitude % Denominator) * 2;
    quotient += twice > Denominator || (twice == Denominator && (quotient & 1));
    return value < 0 ? -quotient : quotient;
}

}
namespace {
// round(min(max(v,0),255)^2 * 128 / 65025), checked over every input
inline __m256i plusScale(__m256i v)
{
    return _mm256_mulhi_epu16(_mm256_add_epi16(_mm256_mullo_epi16(v, v), _mm256_set1_epi16(256)), _mm256_set1_epi16(129));
}
inline __m256i plusClamp(__m256i v)
{
    return _mm256_min_epi16(_mm256_max_epi16(v, _mm256_setzero_si256()), _mm256_set1_epi16(NN_QA));
}
inline __m256i plusSquare(__m256i v) { return plusScale(plusClamp(v)); }

template<int Size>
void plusLane(const int16_t *source, int side, int offset, __m256i (&sums)[PLUS_VECS])
{
    alignas(32) int16_t input[Size];
    for (int i = 0; i < Size; i += 16)
        _mm256_store_si256((__m256i *)(input + i), plusSquare(_mm256_load_si256((const __m256i *)(source + i))));
    for (int i = 0; i < Size; i += 2) {
        const auto x = _mm256_set1_epi32(input[i] | input[i + 1] << 16);
        const int16_t *w = plus.first[(side * PLUS_SIDE + offset + i) / 2];
        for (int k = 0; k < PLUS_VECS; k++)
            sums[k] = _mm256_add_epi32(sums[k], _mm256_madd_epi16(x, _mm256_load_si256((const __m256i *)w + k)));
    }
}

// writes the numbers of the set bits of mask + first to list, up to 8 entries too many
inline size_t plusCollect(uint32_t mask, int first, uint8_t *list)
{
    const uint64_t base = 0x0101010101010101ull * uint64_t(first), next = 0x0808080808080808ull;
    const uint64_t v[4] = {fast.bits[mask & 255] + base, fast.bits[mask >> 8 & 255] + base + next,
                           fast.bits[mask >> 16 & 255] + base + 2 * next, fast.bits[mask >> 24] + base + 3 * next};
    memcpy(list, v, 8);
    memcpy(list + _mm_popcnt_u32(mask & 0xff), v + 1, 8);
    memcpy(list + _mm_popcnt_u32(mask & 0xffff), v + 2, 8);
    memcpy(list + _mm_popcnt_u32(mask & 0xffffff), v + 3, 8);
    return size_t(_mm_popcnt_u32(mask));
}

// one side of the main layer
inline int64_t plusMain(const int16_t *source, const int16_t *outW, int side, __m256i (&sums)[PLUS_VECS])
{
    alignas(32) uint8_t input[NN_HIDDEN];
    uint8_t narrow[PLUS_GROUPS + 8], wide[PLUS_GROUPS + 8];
    size_t nn = 0, nw = 0;
    const __m256i zero = _mm256_setzero_si256();
    __m256i d0 = zero, d1 = zero;   // as in screluDot2, 32 products a lane at most
    for (int block = 0; block < PLUS_GROUPS / 32; block++) {
        uint32_t dead = 0;
        for (int j = 0; j < 4; j++) {
            const __m256i *p = (const __m256i *)(source + 128 * block + 32 * j);
            const __m256i *w = (const __m256i *)(outW + 128 * block + 32 * j);
            const __m256i a = plusClamp(_mm256_load_si256(p)), b = plusClamp(_mm256_load_si256(p + 1));
            d0 = _mm256_add_epi32(d0, _mm256_madd_epi16(_mm256_mullo_epi16(a, _mm256_load_si256(w)), a));
            d1 = _mm256_add_epi32(d1, _mm256_madd_epi16(_mm256_mullo_epi16(b, _mm256_load_si256(w + 1)), b));
            __m256i v = _mm256_packus_epi16(plusScale(a), plusScale(b));
            _mm256_store_si256((__m256i *)(input + 128 * block + 32 * j), v);
            dead |= uint32_t(_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpeq_epi32(v, zero)))) << (8 * j);
        }
        const uint32_t wm = fast.wideMask[side][block];
        nn += plusCollect(~dead & ~wm, 32 * block, narrow + nn);
        nw += plusCollect(~dead & wm, 32 * block, wide + nw);
    }
    const auto group = [&](size_t g) {
        int bits;
        memcpy(&bits, input + 4 * g, 4);
        return _mm256_set1_epi32(bits);
    };
    // The empty asm keeps gcc from indexed addresses, those cost an extra micro-op per load.
    const auto narrowWeights = [&](size_t g) {
        const __m256i *w = (const __m256i *)(&fast.narrow[side][0][0] + g * sizeof(fast.narrow[0][0]));
        asm("" : "+r"(w));
        return w;
    };
    const __m256i ones = _mm256_set1_epi16(1);
    __m256i s0 = sums[0], s1 = sums[1], s2 = sums[2];
    if (nn & 1) {
        const __m256i x = group(narrow[--nn]);
        const __m256i *w = narrowWeights(narrow[nn]);
        s0 = _mm256_add_epi32(s0, _mm256_madd_epi16(_mm256_maddubs_epi16(x, w[0]), ones));
        s1 = _mm256_add_epi32(s1, _mm256_madd_epi16(_mm256_maddubs_epi16(x, w[1]), ones));
        s2 = _mm256_add_epi32(s2, _mm256_madd_epi16(_mm256_maddubs_epi16(x, w[2]), ones));
    }
    for (size_t i = 0; i < nn; i += 2) {
        const __m256i x = group(narrow[i]), y = group(narrow[i + 1]);
        const __m256i *w = narrowWeights(narrow[i]), *v = narrowWeights(narrow[i + 1]);
        const auto dot = [&](int k) {
            return _mm256_madd_epi16(_mm256_add_epi16(_mm256_maddubs_epi16(x, w[k]), _mm256_maddubs_epi16(y, v[k])), ones);
        };
        s0 = _mm256_add_epi32(s0, dot(0));
        s1 = _mm256_add_epi32(s1, dot(1));
        s2 = _mm256_add_epi32(s2, dot(2));
    }
    const __m256i low = _mm256_set1_epi32(int(0x80018000)), high = _mm256_set1_epi32(int(0x80038002));
    for (size_t i = 0; i < nw; i++) {
        const size_t g = wide[i];
        const __m256i v = group(g), x = _mm256_shuffle_epi8(v, low), y = _mm256_shuffle_epi8(v, high);
        const __m256i *w = (const __m256i *)((const char *)fast.wide[side] + g * sizeof(fast.wide[0][0]));
        asm("" : "+r"(w));
        s0 = _mm256_add_epi32(s0, _mm256_add_epi32(_mm256_madd_epi16(x, w[0]), _mm256_madd_epi16(y, w[3])));
        s1 = _mm256_add_epi32(s1, _mm256_add_epi32(_mm256_madd_epi16(x, w[1]), _mm256_madd_epi16(y, w[4])));
        s2 = _mm256_add_epi32(s2, _mm256_add_epi32(_mm256_madd_epi16(x, w[2]), _mm256_madd_epi16(y, w[5])));
    }
    sums[0] = s0; sums[1] = s1; sums[2] = s2;
    const auto widen = [](__m256i v) {
        return _mm256_add_epi64(_mm256_cvtepi32_epi64(_mm256_castsi256_si128(v)), _mm256_cvtepi32_epi64(_mm256_extracti128_si256(v, 1)));
    };
    const __m256i t = _mm256_add_epi64(widen(d0), widen(d1));
    const __m128i q = _mm_add_epi64(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1));
    return _mm_cvtsi128_si64(q) + _mm_extract_epi64(q, 1);
}

// clamp to [0,128] after dividing by 256, ties to even. result is 32 int16
template<int Vecs>
inline void plusRound(const __m256i (&sums)[Vecs], int16_t *out)
{
    const __m256i lo = _mm256_setzero_si256(), hi = _mm256_set1_epi32(PLUS_ACT * PLUS_WEIGHT);
    __m256i r[4] = {lo, lo, lo, lo};
    for (int i = 0; i < Vecs; i++) {
        __m256i v = _mm256_min_epi32(_mm256_max_epi32(sums[i], lo), hi);
        __m256i odd = _mm256_and_si256(_mm256_srli_epi32(v, 8), _mm256_set1_epi32(1));
        r[i] = _mm256_srli_epi32(_mm256_add_epi32(v, _mm256_add_epi32(odd, _mm256_set1_epi32(127))), 8);
    }
    for (int i = 0; i < 2; i++)
        _mm256_store_si256((__m256i *)(out + 16 * i),
                           _mm256_permute4x64_epi64(_mm256_packs_epi32(r[2 * i], r[2 * i + 1]), 0xD8));
}

int plusResidual(const Accumulator &a, NNPawnEntry &pawn, KpEntry &kingPawn, int us, int bucket, const int16_t *outW, int64_t &sum)
{
    __m256i sums[PLUS_VECS];
    if (!(kingPawn.plusDone >> us & 1)) {
        if (!(pawn.plusDone >> us & 1)) {
            for (int i = 0; i < PLUS_VECS; i++) sums[i] = _mm256_load_si256((const __m256i *)plus.firstBias + i);
            for (int i = 0; i < 2; i++) plusLane<NN_PAWN_UNITS>(pawn.v[us ^ i], i, NN_HIDDEN, sums);
            for (int i = 0; i < PLUS_VECS; i++) _mm256_store_si256((__m256i *)pawn.plusSum[us] + i, sums[i]);
            pawn.plusDone |= 1 << us;
        } else
            for (int i = 0; i < PLUS_VECS; i++) sums[i] = _mm256_load_si256((const __m256i *)pawn.plusSum[us] + i);
        for (int i = 0; i < 2; i++) plusLane<NN_KP_UNITS>(kingPawn.v[us ^ i], i, NN_HIDDEN + NN_PAWN_UNITS, sums);
        for (int i = 0; i < PLUS_VECS; i++) _mm256_store_si256((__m256i *)kingPawn.plusSum[us] + i, sums[i]);
        kingPawn.plusDone |= 1 << us;
    } else
        for (int i = 0; i < PLUS_VECS; i++) sums[i] = _mm256_load_si256((const __m256i *)kingPawn.plusSum[us] + i);
    sum += plusMain(a.v[us], outW, 0, sums);
    sum += plusMain(a.v[us ^ 1], outW + NN_HIDDEN, 1, sums);

    alignas(32) int16_t first[PLUS_WIDTH], second[PLUS_WIDTH];
    plusRound(sums, first);
    __m256i next[4];
    for (int i = 0; i < 4; i++) next[i] = _mm256_load_si256((const __m256i *)plus.secondBias + i);
    for (int p = 0; p < PLUS_LIVE / 2; p++) {
        const __m256i x = _mm256_set1_epi32(first[2 * p] | first[2 * p + 1] << 16);
        const __m256i *w = (const __m256i *)plus.second[p];
        for (int i = 0; i < 4; i++) next[i] = _mm256_add_epi32(next[i], _mm256_madd_epi16(x, w[i]));
    }
    plusRound(next, second);
    __m256i d = _mm256_add_epi32(
        _mm256_madd_epi16(_mm256_load_si256((const __m256i *)second), _mm256_load_si256((const __m256i *)plus.output[bucket])),
        _mm256_madd_epi16(_mm256_load_si256((const __m256i *)second + 1), _mm256_load_si256((const __m256i *)plus.output[bucket] + 1)));
    __m128i q = _mm_add_epi32(_mm256_castsi256_si128(d), _mm256_extracti128_si256(d, 1));
    q = _mm_add_epi32(q, _mm_shuffle_epi32(q, 0x4E));
    q = _mm_add_epi32(q, _mm_shuffle_epi32(q, 0xB1));
    return roundNearest<512>(int64_t(_mm_cvtsi128_si32(q)) * 255);
}
}

int nnEvaluate(const Board &b, const Accumulator &a)
{
    int us = b.side;
    U64 wp = b.pieces[WP], bp = b.pieces[BP];
    int wk = lsb(b.pieces[WK]), bk = lsb(b.pieces[BK]);

    NNPawnEntry &pe = pawnEntry(*b.nnc, wp, bp);
    KpEntry &ke = kpEntry(*b.nnc, wp, bp, wk, bk);

    int pcs = popcount(b.occ[BOTH]);
    int pc8 = std::min(std::max(pcs - 2, 0) / 4, 7);
    int bucket = pc8 * 4 + pe.cls;
    if (!(pe.done >> pc8 & 1)) {
        const int16_t *w = net.outPawn + bucket * 2 * NN_PAWN_UNITS;
        for (int s = 0; s < 2; s++)
            pe.out[s][pc8] = (int32_t)(screluDot(pe.v[s], w, NN_PAWN_UNITS) + screluDot(pe.v[s ^ 1], w + NN_PAWN_UNITS, NN_PAWN_UNITS));
        pe.done |= 1 << pc8;
    }
    if (!(ke.done >> pc8 & 1)) {
        const int16_t *w = net.outKp + bucket * 2 * NN_KP_UNITS;   // same pawn class as the pawn lane
        for (int s = 0; s < 2; s++)
            ke.out[s][pc8] = (int32_t)(screluDot(ke.v[s], w, NN_KP_UNITS) + screluDot(ke.v[s ^ 1], w + NN_KP_UNITS, NN_KP_UNITS));
        ke.done |= 1 << pc8;
    }

    const int16_t *w = net.outW + bucket * 2 * NN_HIDDEN;
    int64_t sum = 0;
    const int residual = plusResidual(a, pe, ke, us, bucket, w, sum);
    sum += pe.out[us][pc8] + ke.out[us][pc8];

    auto corrected = sum / NN_QA + net.outB[bucket] + residual;
    int64_t units = corrected * NN_SCALE / (NN_QA * NN_QB);
    // net units are about ln(10) times bigger then centipawns
    return (int)(units * 1000 / 2303);
}
