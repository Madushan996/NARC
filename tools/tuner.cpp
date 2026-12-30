// texel style tuner, build with -DTUNE (see makefile "tuner" target)
// input: one position per line  "<fen> | <target>"  target in 0..1 from white pov

#include "../src/board.h"
#include "../src/eval.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <string>
#include <fstream>
#include <iostream>
#include <chrono>

struct Coef {
    uint16_t idx;
    int16_t val;
};

struct Entry {
    int coefStart;
    uint8_t ncoef;
    uint8_t phase;
    uint8_t scale;
    float target;
    float evalCheck;
};

static std::vector<Coef> coefs;
static std::vector<Entry> data;
static int nParams = 0;

static double params[NTERMS][2];
static double start[NTERMS][2];   // for regularisation
static double lambda = 0;
static double K = 1.0;

static bool quiet(Board &b)
{
    if (b.inCheck()) return false;
    MoveList l;
    genCaptures(b, l);
    for (int i = 0; i < l.count; i++) {
        if (isPromo(l.moves[i])) return false;
        if (b.see(l.moves[i]) > 0) return false;
    }
    return true;
}

static void loadParams()
{
    int k = 0;
    for (int i = 0; i < numParamBlocks; i++)
        for (int j = 0; j < paramLen[i]; j++, k++) {
            params[k][0] = paramBase[i][j].mg;
            params[k][1] = paramBase[i][j].eg;
            start[k][0] = params[k][0];
            start[k][1] = params[k][1];
        }
    nParams = k;
}

static void loadData(const char *file, int maxPos)
{
    std::ifstream in(file);
    std::string line;
    Board b;
    int skipped = 0;
    while (std::getline(in, line) && (int)data.size() < maxPos) {
        size_t bar = line.find('|');
        if (bar == std::string::npos) continue;
        std::string fen = line.substr(0, bar);
        float t = (float)atof(line.c_str() + bar + 1);
        b.setFen(fen);
        if (!quiet(b)) { skipped++; continue; }

        int e = evaluate(b);
        if (b.side == BLACK) e = -e;

        Entry en;
        en.coefStart = (int)coefs.size();
        en.ncoef = 0;
        for (int i = 0; i < nParams; i++) {
            int d = trace.coef[i][WHITE] - trace.coef[i][BLACK];
            if (d) {
                coefs.push_back({ (uint16_t)i, (int16_t)d });
                en.ncoef++;
            }
        }
        en.phase = (uint8_t)trace.phase;
        en.scale = (uint8_t)trace.scale;
        en.target = t;
        en.evalCheck = (float)e;
        data.push_back(en);
        if (data.size() % 200000 == 0) printf("loaded %zu\n", data.size());
    }
    printf("positions: %zu (skipped %d non quiet), coefs %zu\n", data.size(), skipped, coefs.size());
}

static inline double linearEval(const Entry &e, double &mgOut, double &egOut)
{
    double mg = 0, eg = 0;
    for (int i = 0; i < e.ncoef; i++) {
        const Coef &c = coefs[e.coefStart + i];
        mg += params[c.idx][0] * c.val;
        eg += params[c.idx][1] * c.val;
    }
    mgOut = mg;
    egOut = eg;
    return (mg * e.phase + eg * (24 - e.phase) * e.scale / 64.0) / 24.0;
}

static inline double sigmoid(double x) { return 1.0 / (1.0 + pow(10.0, -K * x / 400.0)); }

static double totalError()
{
    double err = 0;
    for (auto &e : data) {
        double mg, eg;
        double s = sigmoid(linearEval(e, mg, eg));
        err += (e.target - s) * (e.target - s);
    }
    return err / data.size();
}

static void findK()
{
    double lo = 0.2, hi = 3.0;
    for (int it = 0; it < 40; it++) {
        double m1 = lo + (hi - lo) / 3, m2 = hi - (hi - lo) / 3;
        K = m1; double e1 = totalError();
        K = m2; double e2 = totalError();
        if (e1 < e2) hi = m2; else lo = m1;
    }
    K = (lo + hi) / 2;
    printf("K = %.4f  error = %.7f\n", K, totalError());
}

static void printParams()
{
    FILE *f = fopen("tuned.txt", "w");
    int k = 0;
    for (int i = 0; i < numParamBlocks; i++) {
        fprintf(f, "%s:", paramName[i]);
        for (int j = 0; j < paramLen[i]; j++, k++)
            fprintf(f, " %d,%d", (int)lround(params[k][0]), (int)lround(params[k][1]));
        fprintf(f, "\n");
    }
    fclose(f);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        printf("usage: tuner <file> [epochs] [maxpos] [lambda]\n");
        return 1;
    }
    int epochs = argc > 2 ? atoi(argv[2]) : 2000;
    int maxPos = argc > 3 ? atoi(argv[3]) : 10000000;
    if (argc > 4) lambda = atof(argv[4]);

    initBitboards();
    initZobrist();
    loadParams();
    printf("%d params\n", nParams);
    loadData(argv[1], maxPos);

    // sanity check, the linear eval should match the real one (rounding aside)
    int bad = 0;
    for (size_t i = 0; i < data.size() && i < 20000; i++) {
        double mg, eg;
        double le = linearEval(data[i], mg, eg);
        if (fabs(le - data[i].evalCheck) > 2.0) bad++;
    }
    printf("linear eval mismatches: %d\n", bad);

    findK();

    static double grad[NTERMS][2], m[NTERMS][2], v[NTERMS][2];
    const double lr = 1.0, b1 = 0.9, b2 = 0.999;
    auto t0 = std::chrono::steady_clock::now();

    for (int ep = 1; ep <= epochs; ep++) {
        memset(grad, 0, sizeof(grad));
        for (auto &e : data) {
            double mg, eg;
            double s = sigmoid(linearEval(e, mg, eg));
            double g = (e.target - s) * s * (1 - s);
            double gm = g * e.phase / 24.0;
            double ge = g * (24 - e.phase) / 24.0 * e.scale / 64.0;
            for (int i = 0; i < e.ncoef; i++) {
                const Coef &c = coefs[e.coefStart + i];
                grad[c.idx][0] += gm * c.val;
                grad[c.idx][1] += ge * c.val;
            }
        }
        double scaleG = -2.0 * K * log(10.0) / 400.0 / data.size();
        for (int i = 0; i < nParams; i++)
            for (int j = 0; j < 2; j++) {
                double gr = grad[i][j] * scaleG + lambda * (params[i][j] - start[i][j]);
                m[i][j] = b1 * m[i][j] + (1 - b1) * gr;
                v[i][j] = b2 * v[i][j] + (1 - b2) * gr * gr;
                double mh = m[i][j] / (1 - pow(b1, ep));
                double vh = v[i][j] / (1 - pow(b2, ep));
                params[i][j] -= lr * mh / (sqrt(vh) + 1e-8);
            }

        if (ep % 50 == 0) {
            double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            printf("epoch %d  error %.7f  (%.0fs)\n", ep, totalError(), secs);
            fflush(stdout);
            printParams();
        }
    }
    printParams();
    return 0;
}
