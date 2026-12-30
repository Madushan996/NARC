Fathom, Syzygy tablebase probing. MIT licence, the full text is at the top of each file.
Ronald de Man (the probing code), basil00, Jon Dart (https://github.com/jdart1/Fathom).

Copied from NARC Singularity's tree with one change: tbprobe.h includes "tbconfig.h"
with quotes, so no -I flag is needed. Sentry compiles it as C++ through src/fathom.cpp
(plain g++ src/*.cpp still builds everything) and uses it from syzygy.cpp.
