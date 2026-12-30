CXX ?= g++
EXE = narc-sentry
SRC = $(wildcard src/*.cpp)

CXXFLAGS = -std=c++17 -O3 -Wall -DNDEBUG
LDFLAGS = -lpthread

# native / avx2 / popcnt / generic
ARCH ?= native
ifeq ($(ARCH),native)
	CXXFLAGS += -march=native
else ifeq ($(ARCH),avx2)
	CXXFLAGS += -march=x86-64-v3
else ifeq ($(ARCH),popcnt)
	CXXFLAGS += -march=x86-64-v2
else
	CXXFLAGS += -march=x86-64
endif

# the net is embedded in the binary if it exists
EVALFILE ?= sentinel-plus.nnue
ifneq ($(wildcard $(EVALFILE)),)
	CXXFLAGS += -DNN_EMBED=\"$(EVALFILE)\"
endif

ifeq ($(OS),Windows_NT)
	EXE := $(EXE).exe
	LDFLAGS += -static
	# icon + file properties, skipped if windres isnt there
	ifneq ($(shell windres --version 2>/dev/null),)
		RES = narc-sentry-res.o
	endif
endif

all: $(EXE)

$(EXE): $(SRC) src/*.h src/fathom/* $(wildcard $(EVALFILE)) $(RES)
	$(CXX) $(CXXFLAGS) $(SRC) $(RES) -o $(EXE) $(LDFLAGS)

narc-sentry-res.o: assets/narc-sentry.rc assets/narc-sentry.ico
	windres -O coff -I assets assets/narc-sentry.rc -o $@

debug:
	$(CXX) -std=c++17 -O1 -g -Wall -fsanitize=address,undefined $(SRC) -o $(EXE)_debug

tuner:
	$(CXX) $(CXXFLAGS) -DTUNE tools/tuner.cpp src/board.cpp src/bitboard.cpp src/movegen.cpp src/eval.cpp src/nnue.cpp -o tuner $(LDFLAGS)

DATAGEN_SRC = src/board.cpp src/bitboard.cpp src/movegen.cpp src/eval.cpp src/search.cpp src/tt.cpp src/nnue.cpp \
	src/syzygy.cpp src/fathom.cpp
datagen:
	$(CXX) $(CXXFLAGS) tools/datagen.cpp $(DATAGEN_SRC) -o datagen $(LDFLAGS)

VER = 7.5
PYTHON ?= python
# one windows exe for every x86-64 cpu, it picks avx2, popcnt or plain x86-64 code at startup
universal:
	$(PYTHON) tools/build_universal.py $(EVALFILE) NARC-Sentry-$(VER).exe

ifeq ($(OS),Windows_NT)
release: universal
else
# linux: one static binary for each kind of x86-64 cpu
LINUX = narc-sentry-$(VER)-linux
release: $(LINUX)-avx2 $(LINUX)-popcnt $(LINUX)-x86-64
$(LINUX)-avx2: MARCH = x86-64-v3
$(LINUX)-popcnt: MARCH = x86-64-v2
$(LINUX)-x86-64: MARCH = x86-64
$(LINUX)-%: $(SRC) src/*.h src/fathom/* $(EVALFILE)
	$(CXX) -std=c++17 -O3 -Wall -DNDEBUG -march=$(MARCH) -DNN_EMBED=\"$(EVALFILE)\" $(SRC) -o $@ -static -pthread
endif

clean:
	rm -f $(EXE) $(EXE)_debug narc-sentry-*-linux-* narc-sentry-res.o tuner tuner.exe datagen datagen.exe

.PHONY: all debug tuner datagen universal release clean
