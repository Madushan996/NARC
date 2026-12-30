#include "syzygy.h"
#include "fathom/tbprobe.h"
#include <mutex>

int tbProbeLimit = 7;
static int largest = 0;

int tbInit(const std::string &path)
{
    static std::mutex m;
    std::lock_guard<std::mutex> lock(m);
    if (path.empty() || path == "<empty>") {
        tb_free();
        largest = 0;
        return 0;
    }
    largest = tb_init(path.c_str()) ? (int)TB_LARGEST : 0;
    return largest;
}

int tbLargest() { return largest; }

// fathom cant do castling rights, and theres no point asking about more pieces than we have tables for
bool tbInRange(const Board &b)
{
    return largest > 0 && b.castle == 0 && popcount(b.occ[BOTH]) <= std::min(largest, tbProbeLimit);
}

static unsigned tbEp(const Board &b) { return b.ep == NO_SQ ? 0 : (unsigned)b.ep; }

int tbProbeWdl(const Board &b)
{
    if (!tbInRange(b) || b.fifty != 0) return WDL_FAIL;
    unsigned r = tb_probe_wdl(b.occ[WHITE], b.occ[BLACK],
                              b.pieces[WK] | b.pieces[BK], b.pieces[WQ] | b.pieces[BQ],
                              b.pieces[WR] | b.pieces[BR], b.pieces[WB] | b.pieces[BB],
                              b.pieces[WN] | b.pieces[BN], b.pieces[WP] | b.pieces[BP],
                              0, 0, tbEp(b), b.side == WHITE);
    return r == TB_RESULT_FAILED ? WDL_FAIL : (int)r;
}

// the root move from the tables, it accounts for the 50 move counter. a win
// scores higher the sooner it gets to a capture or pawn move (dtz)
bool tbProbeRoot(Board &b, Move &move, int &score)
{
    if (!tbInRange(b)) return false;
    unsigned r = tb_probe_root(b.occ[WHITE], b.occ[BLACK],
                               b.pieces[WK] | b.pieces[BK], b.pieces[WQ] | b.pieces[BQ],
                               b.pieces[WR] | b.pieces[BR], b.pieces[WB] | b.pieces[BB],
                               b.pieces[WN] | b.pieces[BN], b.pieces[WP] | b.pieces[BP],
                               (unsigned)b.fifty, 0, tbEp(b), b.side == WHITE, nullptr);
    if (r == TB_RESULT_FAILED || r == TB_RESULT_CHECKMATE || r == TB_RESULT_STALEMATE)
        return false;

    int from = TB_GET_FROM(r), to = TB_GET_TO(r);
    // fathom: 1 queen 2 rook 3 bishop 4 knight, 0 none
    static const int promo[5] = { -1, QUEEN, ROOK, BISHOP, KNIGHT };
    int want = promo[TB_GET_PROMOTES(r)];

    MoveList list;
    list.count = 0;
    genMoves(b, list);
    move = NO_MOVE;
    for (int i = 0; i < list.count; i++) {
        Move m = list.moves[i];
        if (fromSq(m) != from || toSq(m) != to) continue;
        if ((isPromo(m) ? promoPiece(m) : -1) != want) continue;
        if (!b.make(m)) continue;
        b.unmake(m);
        move = m;
        break;
    }
    if (move == NO_MOVE) return false;

    int dtz = std::min((int)TB_GET_DTZ(r), MAX_PLY - 1);
    switch (TB_GET_WDL(r)) {
    case TB_WIN:  score = TB_WIN_SCORE - dtz; break;
    case TB_LOSS: score = -TB_WIN_SCORE + dtz; break;
    default:      score = 0; break;
    }
    return true;
}
