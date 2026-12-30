#ifndef TYPES_H
#define TYPES_H

#include <cstdint>
#include <cstring>

typedef uint64_t U64;
typedef uint16_t Move;

#define ENGINE_NAME "NARC Sentry"
#define ENGINE_VERSION "7.5"
#define ENGINE_AUTHOR "Madushan Dissanayake"
#define ENGINE_COUNTRY "Sri Lanka"

#define MAX_PLY 128
#define MAX_MOVES 256
#define MAX_GAME 1024

#define INF 32000
#define MATE 31000
#define MATE_IN_MAX (MATE - MAX_PLY)
// tablebase wins, below every mate and above every real eval. less the ply or the dtz
#define TB_WIN_SCORE (MATE_IN_MAX - 1)
#define TB_WIN_IN_MAX (TB_WIN_SCORE - MAX_PLY)

enum { WHITE, BLACK, BOTH };
enum { PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };
enum { WP, WN, WB, WR, WQ, WK, BP, BN, BB, BR, BQ, BK, EMPTY };

enum {
    A1, B1, C1, D1, E1, F1, G1, H1,
    A2, B2, C2, D2, E2, F2, G2, H2,
    A3, B3, C3, D3, E3, F3, G3, H3,
    A4, B4, C4, D4, E4, F4, G4, H4,
    A5, B5, C5, D5, E5, F5, G5, H5,
    A6, B6, C6, D6, E6, F6, G6, H6,
    A7, B7, C7, D7, E7, F7, G7, H7,
    A8, B8, C8, D8, E8, F8, G8, H8, NO_SQ
};

// castle rights
#define WKCA 1
#define WQCA 2
#define BKCA 4
#define BQCA 8

// move flags (upper 4 bits)
enum {
    QUIET = 0, DOUBLE_PUSH = 1, KING_CASTLE = 2, QUEEN_CASTLE = 3,
    CAPTURE = 4, EP_CAPTURE = 5,
    PROMO_N = 8, PROMO_B = 9, PROMO_R = 10, PROMO_Q = 11,
    PROMO_NC = 12, PROMO_BC = 13, PROMO_RC = 14, PROMO_QC = 15
};

#define NO_MOVE 0

inline int fromSq(Move m) { return m & 63; }
inline int toSq(Move m) { return (m >> 6) & 63; }
inline int moveFlag(Move m) { return m >> 12; }
inline bool isCapture(Move m) { return (m >> 12) & 4; }
inline bool isPromo(Move m) { return (m >> 12) & 8; }
inline int promoPiece(Move m) { return ((m >> 12) & 3) + KNIGHT; }
inline Move makeMove(int from, int to, int flag) { return (Move)(from | (to << 6) | (flag << 12)); }

#define FILE_OF(sq) ((sq) & 7)
#define RANK_OF(sq) ((sq) >> 3)
#define PTYPE(p) ((p) % 6)
#define PCOLOR(p) ((p) / 6)

#endif
