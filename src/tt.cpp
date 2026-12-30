#include "tt.h"
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <malloc.h>
#endif
#include <cstdio>

TransTable TT;

static void *allocAligned(size_t n)
{
#ifdef _WIN32
	return _aligned_malloc(n, 64);
#else
	return aligned_alloc(64, n);
#endif
}

static void freeAligned(void *p)
{
#ifdef _WIN32
	_aligned_free(p);
#else
	free(p);
#endif
}

TransTable::~TransTable()
{
	freeAligned(table);
}

void TransTable::resize(int mb)
{
	freeAligned(table);
	count = (((U64)mb << 20) / sizeof(TTBucket)) & ~1ULL;
	table = (TTBucket *)allocAligned(count * sizeof(TTBucket));
	if (!table) {
		printf("info string failed to allocate %d MB hash, using 1MB\n", mb);
		count = (1 << 20) / sizeof(TTBucket);
		table = (TTBucket *)allocAligned(count * sizeof(TTBucket));
	}
	clear();
}

void TransTable::clear()
{
	memset(table, 0, count * sizeof(TTBucket));
	age = 1;
}

// all search threads share the table without locks. a torn read can give a
// wrong entry now and then, the search checks the move is legal before using
// it and a bad score once in a million nodes doesnt matter

// the index uses the high bits of the key, so the low 16 are free for checking
bool TransTable::probe(U64 key, TTEntry &out)
{
	TTBucket &b = table[index(key)];
	uint16_t k = (uint16_t)key;
	for (int i = 0; i < 3; i++) {
		TTEntry &e = b.e[i];
		if (e.key16 == k && e.flags) {   // can be just an eval (TT_NONE), callers check the bound
			e.flags = (uint8_t)((e.flags & 7) | (age << 3));   // still useful, refresh the age
			out = e;
			return true;
		}
	}
	return false;
}

void TransTable::store(U64 key, Move m, int score, int eval, int depth, int flag, int ply, bool pv)
{
	TTBucket &b = table[index(key)];
	uint16_t k = (uint16_t)key;

	// same position if its there, otherwise kick out the least valuable one
	TTEntry *e = nullptr;
	for (int i = 0; i < 3 && !e; i++)
		if (b.e[i].key16 == k && b.e[i].flags) e = &b.e[i];
	if (!e) {
		e = &b.e[0];
		for (int i = 1; i < 3; i++)
			if (worth(b.e[i]) < worth(*e)) e = &b.e[i];
	}

	bool sameKey = e->key16 == k && e->flags;
	if (sameKey && flag == TT_NONE) return;   // just an eval, whatever is there already is better
	if (m != NO_MOVE || !sameKey)
		e->move = m;
	if (!sameKey || flag == TT_EXACT || ttBound(*e) == TT_NONE || depth + 4 + 2 * pv > e->depth || (e->flags >> 3) != age) {
		e->key16 = k;
		e->score = (int16_t)scoreToTT(score, ply);
		e->eval = (int16_t)eval;
		e->depth = (uint8_t)(depth < 0 ? 0 : depth);
		e->flags = (uint8_t)(flag | (pv ? 4 : 0) | (age << 3));
	}
}

// empty slots go first, then ones holding only an eval, then shallow and old ones
int TransTable::worth(const TTEntry &e) const
{
	if (!e.flags) return -1000;
	int old = (31 + age - (e.flags >> 3)) % 31;
	return e.depth - 8 * old - (ttBound(e) == TT_NONE ? 300 : 0);
}

int TransTable::hashfull() const
{
	int n = 0;
	for (int i = 0; i < 333; i++)
		for (int j = 0; j < 3; j++)
			if (ttBound(table[i].e[j]) != TT_NONE && (table[i].e[j].flags >> 3) == age)
				n++;
	return n * 1000 / 999;
}

int scoreToTT(int score, int ply)
{
	if (score >= MATE_IN_MAX) return score + ply;
	if (score <= -MATE_IN_MAX) return score - ply;
	return score;
}

int scoreFromTT(int score, int ply)
{
	if (score >= MATE_IN_MAX) return score - ply;
	if (score <= -MATE_IN_MAX) return score + ply;
	return score;
}
