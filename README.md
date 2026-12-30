# NARC Sentry

<p align="center"><img src="assets/narc-sentry-banner.png" alt="NARC Sentry" width="760"></p>

<p align="center">
  <img src="https://img.shields.io/badge/Homemade-orange" alt="Homemade">
  <a href="https://github.com/Madushan996/NARC/releases"><img src="https://img.shields.io/badge/version-7.5-blue.svg" alt="Version 7.5"></a>
  <a href="https://github.com/Madushan996/NARC/releases"><img src="https://img.shields.io/github/downloads/Madushan996/NARC/total" alt="Downloads"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPL v3"></a>
</p>

NARC Sentry is a UCI chess engine with an NNUE evaluation. It has no board of its own: add it to Arena, Cute Chess,
Banksia, En Croissant or another UCI chess GUI.

**Sentry is a new codebase.** From version 7 the NARC line continues with NARC Sentry, a separate engine with its own
board, move generator, search and inference code. The last version of the previous codebase is
[NARC Singularity 6.1](https://github.com/Madushan996/NARC/tree/v6.1). Its source, and that of the versions before it,
stays available under the [tags](https://github.com/Madushan996/NARC/tags) of this repository.

## Strength

All matches used one thread per engine.

| Match | Time control | Games | Wins / draws / losses | Elo (95% range) |
|---|---|--:|--:|--:|
| 7.5 against NARC Singularity 6.1 | 10+0.1 | 200 | 60 / 105 / 35 | +44 (+20 to +68) |
| 7.5 against 7.3 | 10+0.1 | 300 | 88 / 147 / 65 | +27 (+5 to +48) |
| 7.5 against 7.4 | 3+0.03 | 1,551 | 435 / 727 / 389 | +10 (0 to +21) |
| 7.4 against 7.3 | 3+0.03 | 452 | 147 / 206 / 99 | +37 (+17 to +57) |
| 7.3 against NARC Singularity 6.1 | 10+0.1 | 200 | 64 / 95 / 41 | +40 (+11 to +69) |

- 7.4 against 7.3 passed an SPRT of 0 to +10 Elo. 7.5 against 7.4 was an SPRT stopped by hand before a verdict.
  The match against Singularity 6.1 was planned as 1,500 games and cut to the first 200.
- 7.5 has no CCRL rating yet. It has not been tested at long time controls or with more than one thread.

## What's new since 6.1

- **The Sentinel Plus network.** It keeps the Sentinel design of 6.1 and adds a branch with two hidden layers of 32
  neurons, which corrects the evaluation in each output bucket.
- **A faster way to run it.** Most accumulator values are zero, so the first hidden layer only visits the groups that
  are not. The neurons are ordered so the active ones sit together, and 8 hidden neurons that never matter are left out.
- **A different search**, retuned for this network (7.4 and 7.5).
- **One Windows executable for every x86-64 CPU.** It picks the fastest version the CPU can run when it starts.

## Download

Get the zip for your system from the [releases page](https://github.com/Madushan996/NARC/releases) and unpack it. The
network is inside the engine file, so nothing else is needed.

**Windows zip:** `NARC-Sentry-7.5.exe`, for every 64-bit x86 CPU. It holds three versions of the engine and picks the
fastest one when it starts. `NARC-Sentry-7.5.exe cpu` shows which one runs.

**Linux zip:** three files. Use the one for your CPU:

| Linux file | CPU |
|---|---|
| `narc-sentry-7.5-linux-avx2` | Intel Haswell (2013) or newer, AMD Zen or newer |
| `narc-sentry-7.5-linux-popcnt` | older, with SSE4.2 and POPCNT |
| `narc-sentry-7.5-linux-x86-64` | any other 64-bit x86 CPU |

If the file will not start, make it executable, for example `chmod +x narc-sentry-7.5-linux-avx2`. If it stops with
"Illegal instruction", take the next one down in the table.

All versions play the same; only the speed differs. The ones for older CPUs were tested on newer CPUs, not on old
hardware.

## Build

```bash
make                 # for this computer
make ARCH=avx2       # or popcnt, generic
make release         # the release files: one .exe on Windows, three static binaries on Linux
```

Without make:

```bash
g++ -O3 -march=native -std=c++17 -DNN_EMBED=\"sentinel-plus.nnue\" src/*.cpp -o narc-sentry -lpthread
```

- Needs g++ 11 or newer (MSYS2 UCRT64 on Windows). `make release` on Windows also needs Python 3.
- The inference code is written for x86-64. There is no ARM or macOS build.
- Every build must give the same signature: `narc-sentry bench` = 500195 nodes.
- The network `sentinel-plus.nnue` is embedded in the executable. `EvalFile` loads another one. The networks of
  6.1 and older, and of Sentry 7.2 and older, do not load.

## UCI options

| Option | Default | Meaning |
|---|---|---|
| Hash | 64 | Transposition table size in MB |
| Threads | 1 | Search threads: set it to your core count |
| Move Overhead | 50 | Time in ms kept back for each move |
| EvalFile | `<embedded>` | Another network file |
| SyzygyPath | `<empty>` | Folders with Syzygy tablebases |
| SyzygyProbeLimit | 7 | Most pieces on the board to probe with |

Extra commands: `d` (print the board), `eval`, `perft <depth>`, `bench [depth]`.

## How it works

**Search**
- Iterative deepening, aspiration windows and principal variation search, with a shared hash table for several threads
  (Lazy SMP) and a vote on the final move
- Null move with verification, reverse futility, razoring, ProbCut, late move reductions and pruning, futility, SEE and
  history pruning, internal iterative reduction, singular extensions
- Histories split by attacked squares, pawn structure and earlier moves; killers and countermoves
- Correction history for the evaluation, which also tells the search how far to trust it
- Early detection of repetitions, Syzygy tablebases
- Time management that follows how stable the best move is, how many nodes it took and whether the score is falling

**Evaluation: Sentinel Plus**

<p align="center"><img src="assets/sentinel-plus-architecture.png" alt="Sentinel Plus: the main, pawn and king-pawn lanes of both sides give 2,240 activations. They feed the direct output and a branch of two hidden layers of 32 neurons that corrects it. Piece count and pawn formation choose one of 32 output buckets." width="760"></p>

- 12,288 inputs (16 king buckets, mirrored) and 1,024 neurons per side: 768 shared by every king position and 256 for
  the king buckets
- A pawn network and a king-pawn network, cached by pawn structure
- 32 output buckets by piece count and pawn formation
- The Plus branch: two hidden layers of 32 neurons on the same inputs, with a correction for each bucket

The older handcrafted evaluation is still in `src/eval.cpp`. It is not used for play.

## Originality

- **Code:** written from scratch with AI assistance. Ideas and some code came from my earlier engines, NARC Singularity
  and AngrySanta. The tablebase code is Fathom.
- **Network:** my own architecture and trainer. Sentinel Plus was not started from random weights: training continued
  from the Sentinel network of NARC Singularity 6.1, which was trained from scratch.
- **Training data:** 1.29 billion positions.

| Source | Positions | Evaluations by |
|---|--:|---|
| My engines' own data (self-play, engine games and Lichess games) | 269.9M | NARC and my other engines |
| Lichess games, from the Lichess fishnet evaluations (CC0) | 1,000.0M | **Stockfish**, rescaled |
| Leela Chess Zero self-play, test80 and test91 (ODbL) | 15.1M | **Leela Chess Zero** |
| Self-play games of my engine CeylonDemon | 5.2M | CeylonDemon itself |

So most of the positions carry Stockfish evaluations.

## Versions

| Engine | CCRL Blitz (my estimate) | CCRL 40/15 |
|---|---|---|
| NARC Engine | 2950 | not submitted |
| NARC NEXT 4.1 | 3400 | 3320 |
| NARC Atlas 4.5 | 3500 | private version |
| NARC Genesys 5.1 | 3608 | 3419 (provisional) |
| NARC Singularity 6.1 | 3643 | not rated yet |
| NARC Sentry 7.5 | not measured yet | not rated yet |

The [6.1 README](https://github.com/Madushan996/NARC/blob/v6.1/README.md) has the changes up to 6.1 and the
tournament between the NARC versions and their derivatives.

## Credits

- [Fathom](https://github.com/jdart1/Fathom) by Ronald de Man, basil00 and Jon Dart (MIT), in `src/fathom`
- [Stockfish](https://github.com/official-stockfish/Stockfish) (GPL-3.0), for the evaluations in the Lichess data
- [Lichess](https://database.lichess.org/) for its games and evaluations (CC0)
- [Leela Chess Zero](https://lczero.org/) for its training data (ODbL 1.0)
- Marcel van Kervinck for the cuckoo repetition tables
- PeSTO piece-square tables by Ronald Friederich, in the handcrafted evaluation
- [Chess Programming Wiki](https://www.chessprogramming.org/)

## License

NARC Sentry is free software under the GNU General Public License v3. See [LICENSE](LICENSE).
