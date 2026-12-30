#include "bitboard.h"
#include "board.h"
#include "search.h"
#include "tt.h"
#include "nnue.h"
#include <cstdio>

void uciLoop(int argc, char **argv);

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    // guis show anything sent before "uci" in their engine log, the protocol says to ignore it
    printf("%s %s by %s, %s\n", ENGINE_NAME, ENGINE_VERSION, ENGINE_AUTHOR, ENGINE_COUNTRY);
    initBitboards();
    initZobrist();
    initSearch();
    TT.resize(64);
    if (!nnLoadEmbedded())
        nnLoad("sentinel-plus.nnue");

    uciLoop(argc, argv);
    return 0;
}
