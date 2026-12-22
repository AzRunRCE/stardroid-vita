#pragma once
// Containers for the short path search, pathfinder_find_short_path (prepare.py
// fast_short_paths): half of a battle's game step. They give the search the same
// answers as the engine's own containers, without allocating, and with less copying.
// Only what the search uses; iterators are pointers. The game runs on one thread, so
// what they keep from one search to the next is reset at the start of each search.
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace vita_fast {

// A vector with its elements inside it.
template<typename T, size_t N>
struct fixed_vector {
	T items[N] = {};
	size_t count = 0;

	T* begin() { return items; }
	T* end() { return items + count; }
	const T* begin() const { return items; }
	const T* end() const { return items + count; }
	size_t size() const { return count; }
	bool empty() const { return count == 0; }
	T& front() { return items[0]; }
	T& back() { return items[count - 1]; }
	void clear() { count = 0; }

	void push_back(T value) {
		full();
		items[count++] = std::move(value);
	}

	T* insert(T* pos, T value) {
		full();
		for (T* i = end(); i != pos; --i) *i = std::move(i[-1]);
		*pos = std::move(value);
		++count;
		return pos;
	}

	T* erase(T* pos) {
		for (T* i = pos; i + 1 != end(); ++i) *i = std::move(i[1]);
		--count;
		return pos;
	}

private:
	// The search checks its own limits before each insert: never reached.
	void full() const { if (count == N) throw std::length_error("fixed_vector full"); }
};

// The intervals of one visited column. Inserting a column used to move every column after
// it, intervals included; their intervals now stay in a pool and a column only holds the
// number of its slot. A copy gets a slot of its own; a move hands the slot over. Each column
// takes at most one slot, the search makes at most Slots columns, and reset() empties the
// pool for the next search.
template<typename T, size_t N, size_t Slots>
class pooled_vector {
	static inline fixed_vector<T, N> slots[Slots];
	static inline size_t used = 0;
	int slot = -1;  // none while empty

	fixed_vector<T, N>& data() const { return slots[slot]; }
	void take() {
		if (used == Slots) throw std::length_error("pooled_vector full");
		slot = int(used++);
		slots[slot].clear();
	}

public:
	static void reset() { used = 0; }

	pooled_vector() = default;
	pooled_vector(const pooled_vector& other) {
		if (other.slot < 0) return;
		take();
		data() = other.data();
	}
	pooled_vector(pooled_vector&& other) noexcept : slot(other.slot) {}
	pooled_vector& operator=(const pooled_vector& other) {
		if (this == &other) return *this;
		if (other.slot < 0) {
			slot = -1;
			return *this;
		}
		if (slot < 0 || slot == other.slot) take();
		data() = other.data();
		return *this;
	}
	pooled_vector& operator=(pooled_vector&& other) noexcept {
		slot = other.slot;
		return *this;
	}

	T* begin() const { return slot < 0 ? nullptr : data().begin(); }
	T* end() const { return slot < 0 ? nullptr : data().end(); }
	size_t size() const { return slot < 0 ? 0 : data().size(); }

	T* insert(T* pos, T value) {
		if (slot < 0) {
			take();
			pos = data().begin();
		}
		return data().insert(pos, std::move(value));
	}
	T* erase(T* pos) { return data().erase(pos); }
};

// The nodes of a search by position, in place of a walk through all of them. Each
// position has one node (the search only adds a node for a new position), so the
// answer is the one the walk found. A table entry counts only for the current search.
template<typename Node, size_t Size>
class position_table {
	struct Entry {
		uint32_t search = 0;
		int x = 0, y = 0;
		Node* node = nullptr;
	};
	static_assert((Size & (Size - 1)) == 0, "a power of two");
	Entry entries[Size];
	uint32_t search = 0;

	static size_t hash(int x, int y) { return (uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u) & (Size - 1); }

public:
	void reset() {
		if (++search == 0) {  // wrapped: forget every old entry
			for (auto& e : entries) e.search = 0;
			search = 1;
		}
	}

	Node* find(int x, int y) const {
		for (size_t i = hash(x, y);; i = (i + 1) & (Size - 1)) {
			const Entry& e = entries[i];
			if (e.search != search) return nullptr;
			if (e.x == x && e.y == y) return e.node;
		}
	}

	// Size must exceed the most nodes a search makes, so a free entry always remains.
	void add(int x, int y, Node* node) {
		size_t i = hash(x, y);
		while (entries[i].search == search) i = (i + 1) & (Size - 1);
		entries[i] = {search, x, y, node};
	}
};

}  // namespace vita_fast
