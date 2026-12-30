#ifndef TT_H
#define TT_H

#include "types.h"

// TT_NONE on a used entry: only the static eval is in there, no search result
enum { TT_NONE, TT_ALPHA, TT_BETA, TT_EXACT };

// 10 bytes, 3 of them in a 32 byte bucket
struct TTEntry {
	uint16_t key16;
	Move move;
	int16_t score;
	int16_t eval;
	uint8_t depth;
	uint8_t flags;   // bits 0-1 bound, bit 2 was pv, rest age (1-31). 0 = empty slot
};

struct TTBucket {
	TTEntry e[3];
	char pad[2];
};

static_assert(sizeof(TTEntry) == 10, "tt entry size");
static_assert(sizeof(TTBucket) == 32, "tt bucket size");

inline int ttBound(const TTEntry &e) { return e.flags & 3; }
inline bool ttPv(const TTEntry &e) { return (e.flags >> 2) & 1; }

class TransTable {
public:
	TransTable() : table(nullptr), count(0), age(1) {}
	~TransTable();
	void resize(int mb);
	void clear();
	// age never gets to 0, so anything stored has flags != 0, even an eval with no bound
	void newSearch() { age = age % 31 + 1; }
	bool probe(U64 key, TTEntry &out);
	void store(U64 key, Move m, int score, int eval, int depth, int flag, int ply, bool pv);
	int hashfull() const;
	void prefetch(U64 key) const {
		__builtin_prefetch(&table[index(key)]);
	}

private:
	TTBucket *table;
	U64 count;
	int age;
	int worth(const TTEntry &e) const;
	inline U64 index(U64 key) const { return (U64)(((unsigned __int128)key * count) >> 64); }
};

extern TransTable TT;

int scoreToTT(int score, int ply);
int scoreFromTT(int score, int ply);

#endif
