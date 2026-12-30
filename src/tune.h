#pragma once
// Search parameters. In a normal build each one is a compile-time constant. Built with -DSPSA they become
// variables that show up as UCI spin options, so an SPSA tuner can set them with setoption.
#ifdef SPSA
#include <vector>
struct TuneParam {
    const char *name;
    int *v;
    int lo, hi;
};
std::vector<TuneParam> &tuneParams();
struct TuneReg {
    TuneReg(const char *n, int *v, int lo, int hi) { tuneParams().push_back({n, v, lo, hi}); }
};
#define SPSA_PARAM(name, val, lo, hi) int name = val; static TuneReg name##_reg(#name, &name, lo, hi);
#else
#define SPSA_PARAM(name, val, lo, hi) constexpr int name = val;
#endif
