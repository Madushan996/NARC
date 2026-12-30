# NARC Genesys

<p align="center"><img src="assets/narc-genesys-banner.png" alt="NARC Genesys" width="640"></p>

<p align="center">
  <img src="https://img.shields.io/badge/Strength-3600%2B-brightgreen" alt="Strength: 3600+ blitz">
  <img src="https://img.shields.io/badge/Homemade-orange" alt="Homemade">
  <a href="https://github.com/Madushan996/NARC/releases/tag/v5.5"><img src="https://img.shields.io/badge/version-5.5-blue.svg" alt="Release"></a>
 <a href="https://github.com/Madushan996/NARC/releases"><img src="https://img.shields.io/github/downloads/Madushan996/NARC/total" alt="Downloads"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPL v3"></a>
</p>

UCI chess engine by Madushan Dissanayake, Sri Lanka

This is the source of NARC Genesys 5.5. It combines long-time-control search fixes for 5.1 with a new NNUE
architecture, Pawn-Lane, trained only on positions labelled by my own engines. See `ReadMe.txt` for the story of the
project. The current version of NARC is on the [main branch](https://github.com/Madushan996/NARC).

## Strength (8+0.08, one thread)

| Test | Result |
|---|---|
| Against NARC Genesys 5.1 (SPRT, 1,396 games) | +11.5 +- 10.0 Elo |
| Gauntlet against nine CCRL-rated engines | 3601 +- 10 CCRL Blitz (5.1: 3608 +- 9) |

At short time controls 5.5 is about as strong as 5.1; the search fixes target long games.

## What's new in 5.5 (compared with 5.1)

### Search (long-time-control fixes)

- **Correction history fixed:** in long games 5.1 could lock its evaluation at 0.00 in endgames it was losing.
  5.5 no longer learns corrections from draw scores, caps each correction at 1.28 pawns (5.1: about 4 pawns),
  and lets old corrections fade after every move.
- **Threefold repetition** is counted with the real game history, not only the current search line.
- **Null-move verification:** deep null-move cutoffs are verified, which guards against zugzwang mistakes.
- **Syzygy endgame tablebases** (UCI option `SyzygyPath`; probing code: Fathom, MIT licence).

### Network: Pawn-Lane (format DRNNUE07)
- **Twin-Lane first layer:** 768 neurons shared by every king position + 256 neurons for 16 king buckets, per side
  (3.7M weights; 5.1's network had 12.6M).
- **Pawn lane (64 neurons):** passed, isolated, doubled, backward and connected pawns, and open files. It depends only
  on the pawns, so it is computed once per pawn structure and cached: almost free during search.
- **32 output buckets** by piece count and pawn formation (closed, semi-closed, open, very open), so piece values
  depend on the pawn structure (5.1: 8 buckets by piece count).
- **No hidden layers**, so it is about as fast as 5.1's network.
- **Training data:** 270M positions, every label from my own engines (5.1: 249M).
- **Training:** until the validation loss stopped improving (16 epochs).

### Other
- **Default `Hash` is 256 MB** (5.1: 16 MB). `bench` always uses 16 MB.

## What's new in 5.1

NARC Genesys 5.1 is a small update, released two days after 5.0. During long time control testing after the 5.0
release, I found that the engine misjudged some positions and lost games because of it, mostly in longer games.
5.1 aims to fix this with a more accurate evaluation and better move ordering. The Elo figures below were
measured at a short time control (8+0.08); results at longer time controls are still being collected.

- **A wider network:** 1024 neurons per perspective instead of 256, trained from scratch on the same 249M positions
  as 5.0, with the same labels from my own engines. It evaluates positions more accurately (validation loss
  0.014254 against 5.0's 0.014808) but runs 25-40% slower; CPUs with a large cache lose the least speed.
- **ThreatHist:** the history that orders quiet moves is kept separately depending on whether the moving piece's
  square and its destination square are attacked, so better moves are tried first (+13.2 +- 12.7 Elo on its own,
  892 games). `setoption name ThreatHist value false` gives the 5.0 search back.

## Build

```bash
./build.sh native build/narc-genesys.exe   # targets: native, avx512, bmi2 (PEXT), avx2, sse42, generic, debug
./release.sh                               # every target into release/NARC-Genesys-5.5/, checked and zipped
```

Requires g++ 12 or newer (MSYS2 UCRT64 on Windows). The network `networks/narc-genesys.nnue` (DRNNUE07, Pawn-Lane,
trained on 270M positions) is embedded in the executable; `NET=<file>` picks another. Every build must give the same
signature: `bench 12` = 1,241,892 nodes.

## Commands

| Command | Purpose |
|---|---|
| `narc-genesys bench [depth]` | fixed-depth search over 12 positions; the node total is the search signature (1,241,892 at depth 12) |
| `narc-genesys perftsuite` | perft on 7 standard positions with known counts (exit code 1 on any mismatch) |
| `narc-genesys perft <depth>` | perft divide from the start position |
| UCI: `d`, `eval`, `perft <depth>`, `bench [depth]` | board and key, evaluation, divide, bench |

## Credits

- **Stockfish** ([official-stockfish/Stockfish](https://github.com/official-stockfish/Stockfish), GPL-3.0): the
  transposition-table replacement scheme (three 10-byte entries per 32-byte bucket, generation ageing) and the
  static exchange evaluation (`see_ge`) follow Stockfish's design. They are re-implemented in my own code. No
  Stockfish source code, network or evaluation scores are used.
- **Training positions.** Every score in the training data was produced by my own engines (mostly NARC Genesys
  during its development, and my earlier engines NEXOR, CeylonDemon and DarkReality). The board positions come
  from these sources:
  - self-play games of NARC Genesys and of my earlier engines;
  - **Lichess open database** ([database.lichess.org](https://database.lichess.org), CC0): filtered, high-quality
    positions from human games. Only the board positions and game results were taken;
  - **Stockfish self-play games published by LAION** (CC-BY-4.0): board positions and the games' results. The
    positions were rescored by my own engine; no Stockfish evaluations are used;
  - **Stoofvlees self-play games** (CC-BY-4.0): board positions only, scored by my own engine;
  - engine games from the CEDR collection, relabelled by NARC Genesys 5.2.
- **Fathom** ([jdart1/Fathom](https://github.com/jdart1/Fathom), MIT licence): Syzygy tablebase probing, in `src/fathom/`.
- The perft reference positions used by `perftsuite` (and by part of `bench`) are from the
  [Chess Programming Wiki](https://www.chessprogramming.org/Perft_Results).
