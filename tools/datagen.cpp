// self play data generation
// usage: datagen <out file> <games> <nodes> <seed> [net]
// run a few of these in parallel with different seeds

#include "../src/board.h"
#include "../src/search.h"
#include "../src/tt.h"
#include "packed.h"
#include <cstdio>
#include <vector>
#include <random>
#include <chrono>

static int legalMoves(Board &b, Move *out)
{
    MoveList ml;
    genMoves(b, ml);
    int n = 0;
    for (int i = 0; i < ml.count; i++) {
        if (b.make(ml.moves[i])) {
            b.unmake(ml.moves[i]);
            out[n++] = ml.moves[i];
        }
    }
    return n;
}

int main(int argc, char **argv)
{
    if (argc < 5) {
        printf("usage: datagen <out> <games> <nodes> <seed> [net]\n");
        return 1;
    }
    const char *outFile = argv[1];
    int games = atoi(argv[2]);
    int nodes = atoi(argv[3]);
    std::mt19937_64 rng(atoll(argv[4]));

    initBitboards();
    initZobrist();
    initSearch();
    TT.resize(16);
    if (argc > 5) {
        if (!nnLoad(argv[5])) { printf("cant load net %s\n", argv[5]); return 1; }
        printf("using net %s\n", argv[5]);
    }

    FILE *f = fopen(outFile, "ab");
    if (!f) { printf("cant open %s\n", outFile); return 1; }

    U64 total = 0;
    auto t0 = std::chrono::steady_clock::now();
    std::vector<PackedPos> buf;
    Move moves[MAX_MOVES];

    for (int g = 0; g < games; g++) {
        Board b;
        b.setFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");

        // random opening, 8 or 9 plies
        int plies = 8 + (int)(rng() % 2);
        bool ok = true;
        for (int i = 0; i < plies; i++) {
            int n = legalMoves(b, moves);
            if (!n) { ok = false; break; }
            b.make(moves[rng() % n]);
        }
        if (!ok || !legalMoves(b, moves)) continue;

        TT.clear();
        clearHistory();

        SearchLimits lim;
        lim.depth = 8;
        think(b, lim, false);
        if (abs(lastSearchScore()) > 400) continue;   // too unbalanced

        buf.clear();
        int result = 1;
        int winPlies = 0, drawPlies = 0;

        for (int ply = 0; ; ply++) {
            int n = legalMoves(b, moves);
            if (!n) {
                if (b.inCheck()) result = b.side == WHITE ? 0 : 2;
                else result = 1;
                break;
            }
            if (b.isDraw(1) || ply >= 300) { result = 1; break; }

            SearchLimits l;
            l.nodes = nodes;
            Move m = think(b, l, false);
            int score = lastSearchScore();
            int ws = b.side == WHITE ? score : -score;

            // was 2000 / ply 80 before, games went on forever in dead endgames
            // and the data was like 40% endings
            if (abs(score) >= 1000) {
                if (++winPlies >= 6) { result = ws > 0 ? 2 : 0; break; }
            } else
                winPlies = 0;

            if (ply > 60 && abs(score) <= 15) {
                if (++drawPlies >= 8) { result = 1; break; }
            } else
                drawPlies = 0;

            if (!b.inCheck() && !isCapture(m) && !isPromo(m) && abs(score) < 1000) {
                PackedPos p;
                packPos(b, ws, p);
                buf.push_back(p);
            }
            b.make(m);
        }

        for (auto &p : buf) p.result = (uint8_t)result;
        fwrite(buf.data(), sizeof(PackedPos), buf.size(), f);
        total += buf.size();

        if ((g + 1) % 50 == 0) {
            fflush(f);
            double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            printf("games %d  positions %llu  (%.0f pos/s)\n", g + 1, (unsigned long long)total, total / s);
            fflush(stdout);
        }
    }
    fclose(f);
    return 0;
}
