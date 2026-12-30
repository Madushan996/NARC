#ifndef NNUE_H
#define NNUE_H

#include "types.h"

// net format is "DRNNUE08" (the sentinel net from my NARC engine)
//  - first layer 768 x 16 king buckets, files e-h mirrored. 768 of the 1024 units are shared
//    by all king buckets, the last 256 are per bucket
//  - pawn lane (792 pawn structure features -> 64), king-pawn lane (704 -> 32)
//  - 32 output buckets = 8 piece count x 4 pawn formation, screlu, no hidden layers
// the draw head in the file is skipped, never used it in play

#define NN_HIDDEN 1024
#define NN_SHARED 768
#define NN_KLANE (NN_HIDDEN - NN_SHARED)
#define NN_KB 16
#define NN_BUCKETS 32
#define NN_PAWN_FT 792
#define NN_PAWN_UNITS 64
#define NN_KP_FT 704
#define NN_KP_UNITS 32
#define NN_QA 255
#define NN_QB 64
#define NN_SCALE 400

struct Accumulator {
    alignas(64) int16_t v[2][NN_HIDDEN];
};

struct Network {
    int16_t *ftShared;    // [768][NN_SHARED]
    int16_t *ftKing;      // [768 * NN_KB][NN_KLANE]
    int16_t *ftBias;      // [NN_HIDDEN]
    int16_t *pawnW;       // [NN_PAWN_FT][NN_PAWN_UNITS]
    int16_t *pawnB;
    int16_t *kpW;         // [NN_KP_FT][NN_KP_UNITS]
    int16_t *kpB;
    int16_t *outW;        // [NN_BUCKETS][2][NN_HIDDEN]
    int16_t *outPawn;     // [NN_BUCKETS][2][NN_PAWN_UNITS]
    int16_t *outKp;       // [NN_BUCKETS][2][NN_KP_UNITS]
    int32_t outB[NN_BUCKETS];
};

// which block of the king lane a perspective uses + how squares get flipped
struct NNView {
    int base;   // bucket * 768
    int flip;   // ^56 for black, ^7 when king is on e-h
    int key;    // bucket*2 + mirror, when this changes we need a refresh
};

extern Network net;
extern bool nnLoaded;

bool nnLoad(const char *file);
bool nnLoadEmbedded();

extern const int kingBucket[64];

inline NNView nnView(int persp, int ksq)
{
    int f = persp == BLACK ? 56 : 0;
    int rel = ksq ^ f;
    int mir = (rel & 7) >= 4 ? 7 : 0;
    int b = kingBucket[rel ^ mir];
    NNView v = { b * 768, f ^ mir, b * 2 + (mir ? 1 : 0) };
    return v;
}

inline int nnLocal(int persp, const NNView &v, int piece, int sq)
{
    int c = piece >= 6, t = piece % 6;
    return (c != persp ? 384 : 0) + t * 64 + (sq ^ v.flip);
}

inline void nnRowAdd(int16_t *a, const int16_t *s, const int16_t *k)
{
    for (int i = 0; i < NN_SHARED; i++) a[i] += s[i];
    for (int i = 0; i < NN_KLANE; i++) a[NN_SHARED + i] += k[i];
}

inline void nnRowSub(int16_t *a, const int16_t *s, const int16_t *k)
{
    for (int i = 0; i < NN_SHARED; i++) a[i] -= s[i];
    for (int i = 0; i < NN_KLANE; i++) a[NN_SHARED + i] -= k[i];
}

// one feature row, the shared part and the king bucket part
struct NNRow {
    const int16_t *s, *k;
};

inline NNRow nnRow(int persp, const NNView &v, int piece, int sq)
{
    int l = nnLocal(persp, v, piece, sq);
    NNRow r = { net.ftShared + l * NN_SHARED, net.ftKing + (v.base + l) * NN_KLANE };
    return r;
}

// what changed in one move, from/to = NO_SQ when a piece appears / dissapears
struct NNDirty {
    int n;
    int pc[4], from[4], to[4];
};

// dst = src + adds - subs, dst and src can be the same
void nnApply(int16_t *dst, const int16_t *src, const NNRow *adds, int na, const NNRow *subs, int ns);
// the refresh table and the pawn lane caches. every search thread needs its own,
// a Board points at the one it should use (the main one unless told otherwise)
struct NNCache;
NNCache *nnMainCache();
NNCache *nnNewCache();
void nnFreeCache(NNCache *c);
void nnPrepareCache(NNCache *c);   // empties it if it was filled with another net

// rebuild one side using the per bucket cache, only applies the difference
void nnRefreshCached(NNCache &c, Accumulator &a, int persp, const U64 *pieces, int ksq);
void nnRefreshSide(Accumulator &a, int persp, const int *squares, int ksq);
void nnRefresh(Accumulator &a, const int *squares);

class Board;
int nnEvaluate(const Board &b, const Accumulator &a);

#endif
