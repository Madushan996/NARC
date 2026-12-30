#ifndef BOARD_H
#define BOARD_H

#include "types.h"
#include "bitboard.h"
#include "nnue.h"
#include <string>
#include <vector>

struct Undo {
    int castle;
    int ep;
    int fifty;
    int captured;
    U64 key;
};

struct MoveList {
    Move moves[MAX_MOVES];
    int scores[MAX_MOVES];
    int count;
    void add(Move m) { moves[count++] = m; }
};

extern U64 zobPiece[12][64];
extern U64 zobSide;
extern U64 zobCastle[16];
extern U64 zobEp[8];

class Board {
public:
    U64 pieces[12];
    U64 occ[3];
    int sq[64];
    int side;
    int castle;
    int ep;
    int fifty;
    U64 key;
    U64 pawnKey, minorKey, npKey[2];   // for the correction history

    int hply;                 // ply counter for history
    Undo hist[MAX_GAME];
    U64 keyHistory[MAX_GAME];

    // nnue stuff, all indexed by hply. acc is only filled in when somebody evaluates
    mutable std::vector<Accumulator> acc;
    mutable bool accOk[MAX_GAME + 2][2];
    NNDirty dirty[MAX_GAME + 2];
    bool nnUpdate;
    NNCache *nnc;             // refresh table + pawn lanes of the thread using this board
    mutable U64 checkKey = 0;
    mutable bool checkVal = false;

    Board() : acc(MAX_GAME + 2), nnc(nnMainCache()) { clear(); }
    void refreshAcc();
    void subKeys(int p, U64 z);
    void updateAcc() const;
    void clear();
    bool setFen(const std::string &fen);
    std::string getFen() const;
    void print() const;

    U64 computeKey() const;

    bool make(Move m);
    void unmake(Move m);
    void makeNull();
    void unmakeNull();

    bool attacked(int s, int by) const;
    U64 attackersTo(int s, U64 occupied) const;
    // asked twice for most positions (gives check? by the parent, in check? by the
    // child) so the last answer is kept with the key it was for
    bool inCheck() const {
        if (checkKey != key) {
            checkKey = key;
            checkVal = attacked(kingSq(side), side ^ 1);
        }
        return checkVal;
    }
    int kingSq(int c) const { return lsb(pieces[c == WHITE ? WK : BK]); }

    bool isRepetition(int ply) const;
    bool isDraw(int ply);
    bool upcomingRepetition(int ply) const;
    bool nonPawnMaterial(int c) const;

    int see(Move m) const;

    U64 bb(int c, int pt) const { return pieces[c * 6 + pt]; }

private:
    void addPiece(int p, int s);
    void removePiece(int p, int s);
    void movePiece(int p, int from, int to);
};

void genMoves(const Board &b, MoveList &list);
void genCaptures(const Board &b, MoveList &list);
void genQuiets(const Board &b, MoveList &list);
bool pseudoLegal(const Board &b, Move m);

std::string moveToStr(Move m);
Move parseMove(Board &b, const std::string &s);

void initZobrist();
void initCuckoo();
U64 perft(Board &b, int depth);
void perftDivide(Board &b, int depth);

extern const int seeValue[6];

#endif
