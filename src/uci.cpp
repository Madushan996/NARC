#include "board.h"
#include "search.h"
#include "eval.h"
#include "tt.h"
#include "tune.h"
#include "syzygy.h"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <chrono>

#define STARTPOS "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"

static std::thread searchThread;
static Board board;
static SearchLimits limits;

static void stopSearch()
{
    if (searchThread.joinable()) {
        stopFlag = true;
        searchThread.join();
    }
    stopFlag = false;
}

static void parsePosition(std::istringstream &is)
{
    std::string tok, fen;
    is >> tok;
    if (tok == "startpos") {
        fen = STARTPOS;
        is >> tok;  // "moves" (maybe)
    } else if (tok == "fen") {
        while (is >> tok && tok != "moves")
            fen += tok + " ";
    } else
        return;

    board.setFen(fen);
    while (is >> tok) {
        Move m = parseMove(board, tok);
        if (m == NO_MOVE) {
            printf("info string illegal move %s\n", tok.c_str());
            break;
        }
        board.make(m);
    }
    // very long games would overflow hist[], only the last 'fifty' moves are needed for repetitions anyway
    if (board.hply > 512) {
        int keep = std::min(board.fifty, 200);
        for (int i = 0; i < keep; i++) {
            board.keyHistory[i] = board.keyHistory[board.hply - keep + i];
            board.hist[i] = board.hist[board.hply - keep + i];
        }
        board.hply = keep;
        board.refreshAcc();
    }
}

static void parseGo(std::istringstream &is)
{
    limits.reset();
    std::string tok;
    while (is >> tok) {
        if (tok == "wtime") is >> limits.time[WHITE];
        else if (tok == "btime") is >> limits.time[BLACK];
        else if (tok == "winc") is >> limits.inc[WHITE];
        else if (tok == "binc") is >> limits.inc[BLACK];
        else if (tok == "movestogo") is >> limits.movestogo;
        else if (tok == "movetime") is >> limits.movetime;
        else if (tok == "depth") is >> limits.depth;
        else if (tok == "nodes") is >> limits.nodes;
        else if (tok == "infinite") limits.infinite = true;
        else if (tok == "perft") {
            int d = 1;
            is >> d;
            perftDivide(board, d);
            return;
        }
    }
    if (limits.depth >= MAX_PLY) limits.depth = MAX_PLY - 1;

    searchThread = std::thread([]() {
        Board copy = board;
        Move best = think(copy, limits);
        printf("bestmove %s\n", moveToStr(best).c_str());
        fflush(stdout);
    });
}

static const char *benchFens[] = {
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
    "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
    "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4",
    "2r3k1/pp3ppp/4p3/3pP3/1P1P4/P3K3/5PPP/2R5 b - - 0 1",
    "6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1",
    "r1bq1rk1/pp2bppp/2n1pn2/3p4/2PP4/2N1PN2/PP3PPP/R2QKB1R w KQ - 0 9",
    "8/8/4k3/8/2p5/2P5/3K4/8 w - - 0 1",
    "r2q1rk1/1b2bppp/p2ppn2/1p6/3NP3/1BN1Q3/PPP2PPP/R4RK1 w - - 0 13",
    "4rrk1/pp1n3p/3q2pQ/2p1pb2/2PP4/2P3N1/P2B2PP/4RRK1 b - - 7 19",
    "1r2r1k1/p4p1p/6pB/q7/8/3Q2P1/PbP2PKP/1R3R2 w - - 0 25",
    "8/1p3pp1/7p/5P1P/2k3P1/8/2K2P2/8 w - - 0 1",
    "3r2k1/1p3ppp/2pq4/p1n5/P6P/1P6/1PB2QP1/1K2R3 w - - 0 1",
    "r1b2rk1/2q1b1pp/p2ppn2/1p6/3QP3/1BN1B3/PPP3PP/R4RK1 w - - 0 1",
};

static void bench(int depth)
{
    U64 total = 0;
    auto t0 = std::chrono::steady_clock::now();
    for (const char *f : benchFens) {
        Board b;
        b.setFen(f);
        SearchLimits l;
        l.depth = depth;
        TT.clear();
        clearHistory();
        think(b, l, false);
        total += lastSearchNodes();
    }
    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("%llu nodes %d nps\n", (unsigned long long)total, (int)(total / std::max(s, 0.001)));
    fflush(stdout);
}

void uciLoop(int argc, char **argv)
{
    board.setFen(STARTPOS);

    if (argc > 1 && std::string(argv[1]) == "bench") {
        bench(argc > 2 ? atoi(argv[2]) : 12);
        return;
    }

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream is(line);
        std::string cmd;
        is >> cmd;

        if (cmd == "uci") {
            printf("id name %s %s\n", ENGINE_NAME, ENGINE_VERSION);
            printf("id author %s\n", ENGINE_AUTHOR);
            printf("option name Hash type spin default 64 min 1 max 4096\n");
            printf("option name Threads type spin default 1 min 1 max 256\n");
            printf("option name Move Overhead type spin default 50 min 0 max 5000\n");
            printf("option name EvalFile type string default <embedded>\n");
            printf("option name SyzygyPath type string default <empty>\n");
            printf("option name SyzygyProbeLimit type spin default 7 min 0 max 7\n");
#ifdef SPSA
            for (const TuneParam &t : tuneParams())
                printf("option name %s type spin default %d min %d max %d\n", t.name, *t.v, t.lo, t.hi);
#endif
            printf("uciok\n");
        }
        else if (cmd == "isready") printf("readyok\n");
        else if (cmd == "ucinewgame") {
            stopSearch();
            TT.clear();
            clearHistory();
        }
        else if (cmd == "position") {
            stopSearch();
            parsePosition(is);
        }
        else if (cmd == "go") {
            stopSearch();
            parseGo(is);
        }
        else if (cmd == "stop") stopSearch();
        else if (cmd == "quit") { stopSearch(); break; }
        else if (cmd == "setoption") {
            std::string tok, name, value;
            is >> tok;  // name
            while (is >> tok && tok != "value") name += (name.empty() ? "" : " ") + tok;
            std::getline(is >> std::ws, value);
            if (name == "Hash") {
                stopSearch();
                TT.resize(std::max(1, atoi(value.c_str())));
            }
            else if (name == "Threads") {
                stopSearch();
                setThreads(atoi(value.c_str()));
            }
            else if (name == "Move Overhead") moveOverhead = atoi(value.c_str());
            else if (name == "SyzygyPath") {
                stopSearch();
                int n = tbInit(value);
                if (n) printf("info string found %d-piece tablebases in %s\n", n, value.c_str());
                else if (value != "<empty>" && !value.empty()) printf("info string no tablebases found in %s\n", value.c_str());
            }
            else if (name == "SyzygyProbeLimit") tbProbeLimit = std::max(0, std::min(7, atoi(value.c_str())));
#ifdef SPSA
            else if (name != "EvalFile") {
                for (const TuneParam &t : tuneParams())
                    if (name == t.name) *t.v = std::max(t.lo, std::min(t.hi, atoi(value.c_str())));
                initSearch();   // the lmr table depends on lmrBase and lmrDiv
            }
#endif
            else if (name == "EvalFile") {
                stopSearch();
                bool ok = (value == "<embedded>") ? nnLoadEmbedded() : nnLoad(value.c_str());
                printf("info string %s %s\n", ok ? "loaded" : "could not load", value.c_str());
                board.refreshAcc();
            }
        }
        // non uci stuff, for debugging
        else if (cmd == "d") board.print();
        else if (cmd == "eval") evalDebug(board);
        else if (cmd == "perft") {
            int d = 5;
            is >> d;
            perftDivide(board, d);
        }
        else if (cmd == "bench") {
            int d = 12;
            is >> d;
            bench(d);
        }
        fflush(stdout);
    }
    stopSearch();
}
