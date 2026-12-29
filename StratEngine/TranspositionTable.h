#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <vector>
#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <limits>
#include <optional>
#include <cstdint>
#include <cstddef>
#include <type_traits>
#include <cassert>
#include "Move.h"
#include "PrefetchTarget.h"
#include "TTStats.h"

#if defined(__linux__)
// Storage for the table. An allocation of at least one 2 MiB huge page is aligned to it and advised
// MADV_HUGEPAGE: under THP `madvise`, the default on most current hosts, it would otherwise fault in
// and TLB-miss 4 KiB at a time. Smaller ones are not rounded up, which would double a small table's
// zero-fill. Throws std::bad_alloc.
void* allocate_table_memory(std::size_t bytes, std::size_t alignment);
void free_table_memory(void* memory) noexcept;

template <class T> struct HugePageAllocator {
	using value_type = T;

	HugePageAllocator() = default;
	template <class U> constexpr HugePageAllocator(const HugePageAllocator<U>&) noexcept {}

	T* allocate(std::size_t n) { return static_cast<T*>(allocate_table_memory(n * sizeof(T), alignof(T))); }
	void deallocate(T* p, std::size_t) noexcept { free_table_memory(p); }

	template <class U> constexpr bool operator==(const HugePageAllocator<U>&) const noexcept { return true; }
};
#endif

enum class BoundType : uint8_t { EXACT = 0, LOWER = 1, UPPER = 2 };

enum class NodeType : uint8_t {
	PV_NODE = 0,  // Principal variation node
	CUT_NODE = 1, // Beta cutoff expected
	ALL_NODE = 2  // All moves must be searched
};

// Which search produced an entry: pvs() (MAIN) or quiescence().
enum class SearchPhase : uint8_t { MAIN, QUIESCENCE };

// The static_eval of an entry whose writer did not evaluate. Evaluate() never returns it: static
// scores stay below Proven_Threshold.
inline constexpr int16_t kNoStaticEval = std::numeric_limits<int16_t>::min();

// A decoded transposition-table entry, as probe() returns it. Node type and age feed the
// replacement ranking; the best move is a move-ordering hint.
struct TTEntry {
	std::uint64_t key = 0;               // Bits 16-63 only; the bucket index stands in for the rest.
	int16_t static_eval = kNoStaticEval; // Side-to-move Evaluate() of the position, if its writer had one.
	int16_t value = 0;
	int16_t depth = 0; // Search remaining when the entry was produced: main-search depth, or
	                   // quiescence budget. Larger always means more search, in both phases.
	SearchPhase phase = SearchPhase::MAIN;
	BoundType bound = BoundType::EXACT;
	NodeType node_type = NodeType::ALL_NODE;
	uint8_t age = 0;
	Move best_move;
};

// Lock-free: probes and stores never block, and every entry access is atomic (see Slot). clear()
// takes a table-wide mutex and needs that nothing stores concurrently. Table and mate
// scores are stored ply-normalised.
class TranspositionTable {
#ifdef STRAT_ENABLE_TEST_ACCESS
	friend class TranspositionTableTestFixture;
#endif

  private:
	// Global mutex for whole-table operations, so they cannot interleave with
	// each other. Only clear() takes it today; there is no resize().
	std::shared_mutex tt_mutex;

	static constexpr size_t BUCKET_SIZE = 4;

	// Only storage is packed; callers receive a decoded value independent of this layout.
	//
	// Word 0 holds key bits 16-63 above a 16-bit static eval. The key's low bits are implied by the
	// bucket index (21 of them at the default Hash, 24 at the cap), so from Hash = 4 MiB a probe still
	// checks all 64 key bits; below it, 48 instead of up to 50. An all-zero key48 reads as empty,
	// which a key hits 2^-48 of the time and which costs that one entry.
	//
	// The 16 bits come from the key because every alternative changes something else: narrowing the
	// payload needs a 5-bit age that wraps after 32 searches instead of 256, plus a range argument for
	// a 14-bit eval; 20-byte entries cost a quarter of the capacity and the two-word Slot; a parallel
	// eval array costs a second cache line per probe.
	struct PackedEntry {
		static constexpr unsigned KEY_SHIFT = 16;
		static constexpr std::uint64_t EVAL_MASK = 0xFFFF;

		std::uint64_t key_eval{static_cast<uint16_t>(kNoStaticEval)};
		int16_t value{0};
		int16_t depth{0};
		Move best_move;
		// MAIN / EXACT / ALL_NODE; upper three bits reserved. A new enumerator in any of the three
		// packed enums must be re-checked against the asserts below: the setters mask, so a value that
		// overruns its field is stored as a different one instead of failing.
		uint8_t metadata{0x10};
		uint8_t age{0};

		static constexpr uint8_t PHASE_MASK = 0x01;
		static constexpr uint8_t BOUND_MASK = 0x06;
		static constexpr uint8_t NODE_MASK = 0x18;
		static constexpr unsigned BOUND_SHIFT = 1;
		static constexpr unsigned NODE_SHIFT = 3;

		constexpr std::uint64_t key48() const noexcept { return key_eval >> KEY_SHIFT; }
		constexpr bool matches(std::uint64_t key) const noexcept { return key48() == key >> KEY_SHIFT; }
		constexpr bool empty() const noexcept { return key48() == 0; }
		constexpr int16_t static_eval() const noexcept { return static_cast<int16_t>(key_eval & EVAL_MASK); }
		constexpr void set_key_eval(std::uint64_t key, int16_t eval) noexcept
		{
			key_eval = (key >> KEY_SHIFT << KEY_SHIFT) | static_cast<uint16_t>(eval);
		}

		constexpr SearchPhase phase() const noexcept { return static_cast<SearchPhase>(metadata & PHASE_MASK); }
		constexpr BoundType bound() const noexcept
		{
			return static_cast<BoundType>((metadata & BOUND_MASK) >> BOUND_SHIFT);
		}
		constexpr NodeType node_type() const noexcept
		{
			return static_cast<NodeType>((metadata & NODE_MASK) >> NODE_SHIFT);
		}

		constexpr void set_phase(SearchPhase phase) noexcept
		{
			metadata = static_cast<uint8_t>((metadata & ~PHASE_MASK) | (static_cast<uint8_t>(phase) & PHASE_MASK));
		}
		constexpr void set_bound(BoundType bound) noexcept
		{
			metadata = static_cast<uint8_t>((metadata & ~BOUND_MASK) |
			                                ((static_cast<uint8_t>(bound) << BOUND_SHIFT) & BOUND_MASK));
		}
		constexpr void set_node_type(NodeType node_type) noexcept
		{
			metadata = static_cast<uint8_t>((metadata & ~NODE_MASK) |
			                                ((static_cast<uint8_t>(node_type) << NODE_SHIFT) & NODE_MASK));
		}

		// Must set every TTEntry field: one left out is not a compile error, it is a default read back
		// from every probe.
		TTEntry unpack() const noexcept
		{
			TTEntry result;
			result.key = key48() << KEY_SHIFT;
			result.static_eval = static_eval();
			result.value = value;
			result.depth = depth;
			result.best_move = best_move;
			result.phase = phase();
			result.bound = bound();
			result.node_type = node_type();
			result.age = age;
			return result;
		}
	};

	static_assert(static_cast<uint8_t>(SearchPhase::MAIN) == 0 && static_cast<uint8_t>(SearchPhase::QUIESCENCE) == 1);
	static_assert(static_cast<uint8_t>(BoundType::EXACT) == 0 && static_cast<uint8_t>(BoundType::LOWER) == 1 &&
	              static_cast<uint8_t>(BoundType::UPPER) == 2);
	static_assert(static_cast<uint8_t>(NodeType::PV_NODE) == 0 && static_cast<uint8_t>(NodeType::CUT_NODE) == 1 &&
	              static_cast<uint8_t>(NodeType::ALL_NODE) == 2);
	// Each enum must still fit the field it is packed into; the widest value is the tripwire.
	static_assert(static_cast<uint8_t>(SearchPhase::QUIESCENCE) <= PackedEntry::PHASE_MASK);
	static_assert(static_cast<uint8_t>(BoundType::UPPER) <= (PackedEntry::BOUND_MASK >> PackedEntry::BOUND_SHIFT));
	static_assert(static_cast<uint8_t>(NodeType::ALL_NODE) <= (PackedEntry::NODE_MASK >> PackedEntry::NODE_SHIFT));
	// Storage size controls capacity and collisions; changing it requires search-change validation.
	// It is also where a new TTEntry field lands: storing one means adding it here and to store(),
	// which this assertion then catches. What nothing catches is adding it here and forgetting the
	// line in unpack() -- every probe would read back its default, silently. See unpack().
	static_assert(sizeof(PackedEntry) == 16, "PackedEntry size change alters capacity and search behaviour; "
	                                         "a new field must also be set in unpack()");
	static_assert(alignof(PackedEntry) == 8 && std::is_standard_layout_v<PackedEntry>);
	static_assert(offsetof(PackedEntry, key_eval) == 0 && offsetof(PackedEntry, value) == 8 &&
	              offsetof(PackedEntry, depth) == 10 && offsetof(PackedEntry, best_move) == 12 &&
	              offsetof(PackedEntry, metadata) == 14 && offsetof(PackedEntry, age) == 15);

	static_assert(std::is_trivially_copyable_v<PackedEntry>, "a Slot converts with std::bit_cast");
	static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

	// One entry as two relaxed atomic words: word 0 (key48 and eval) XOR the payload word times
	// SLOT_MIX, and the payload, which is everything after word 0. A probe accepts the slot only if
	// the words decode to its key. Nothing is published through an entry, so per-word atomicity is
	// all that is needed.
	//
	// Two stores into one slot can interleave and leave one word from each, transiently or until the
	// slot is next written. A pair (A0, B1) decodes to A's key only if the top 48 bits of A1 * K and
	// B1 * K agree, which needs A1 - B1 to be one of the 2^17 - 2 values j * K^-1, 0 < |j| < 2^16.
	// - Deterministic: none of those is a difference in two or fewer of the payload's five fields, so
	//   a pair whose payloads differ in at most two fields -- value-only, depth-only, the value and
	//   depth a re-search changes -- is always rejected. A unit test enumerates them.
	// - Modelled: a pair differing in three or more fields is rejected unless its difference happens
	//   to be one of those values. That assumes real payload differences are uncorrelated with
	//   multiples of K^-1, the same kind of assumption as the random-Zobrist model; it is not a
	//   measured or unconditional probability.
	// A rejected pair decodes to a pseudo-key and costs a lost entry. Plain XOR would not do: B's
	// value lies under A's eval bits, so a value-only difference would decode to A's key.
	static constexpr std::uint64_t SLOT_MIX = 0x9E37'79B9'7F4A'7C15;

	struct Slot {
		std::atomic<std::uint64_t> key_xor_data{encode(PackedEntry{})[0]};
		std::atomic<std::uint64_t> data{encode(PackedEntry{})[1]};
	};

	static_assert(sizeof(Slot) == sizeof(PackedEntry));

	struct alignas(64) Bucket {
		Slot slots[BUCKET_SIZE];
	};

	static_assert(sizeof(Bucket) == BUCKET_SIZE * sizeof(PackedEntry),
	              "Bucket must be exactly BUCKET_SIZE entries with no padding");
	static_assert(sizeof(Bucket) == 64 && alignof(Bucket) == 64);

	// Word 0 is key_eval on either endianness, because it is a whole uint64_t at offset 0.
	static constexpr std::array<std::uint64_t, 2> encode(const PackedEntry& entry) noexcept
	{
		auto words = std::bit_cast<std::array<std::uint64_t, 2>>(entry);
		words[0] ^= words[1] * SLOT_MIX;
		return words;
	}

	static PackedEntry load(const Slot& slot) noexcept
	{
		std::array<std::uint64_t, 2> words{slot.key_xor_data.load(std::memory_order_relaxed),
		                                   slot.data.load(std::memory_order_relaxed)};
		words[0] ^= words[1] * SLOT_MIX;
		return std::bit_cast<PackedEntry>(words);
	}

	static void publish(Slot& slot, const PackedEntry& entry) noexcept
	{
		const auto words = encode(entry);
		slot.key_xor_data.store(words[0], std::memory_order_relaxed);
		slot.data.store(words[1], std::memory_order_relaxed);
	}

#if defined(__linux__)
	std::vector<Bucket, HugePageAllocator<Bucket>> table;
#else
	// Plain storage: Windows huge pages need a privilege, and the allocator-backed type above costs nps
	// in the shipping build even though it allocates identically there.
	std::vector<Bucket> table;
#endif
	size_t index_mask{0};

	// The bucket-index rule probe() and store() use. prefetch_target() hands Board the same rule as a
	// base and mask.
	size_t bucket_index(std::uint64_t key) const noexcept { return static_cast<size_t>(key) & index_mask; }

	std::atomic<uint8_t> current_age{0};

	// Read only by a stats build, to classify evictions; set before any thread of the search stores.
	uint8_t stats_search_start_age{0};

	// What the caller asked for. Kept only so requested_memory_mb() can report
	// it -- it is NOT what was allocated. See memory_mb().
	size_t requested_mb;

	// Set by the first completed store after construction or clear(), so clear() can skip a table
	// holding nothing. A store's read-decide-write is not atomic, so no exact entry count is kept.
	std::atomic<bool> written_since_clear{false};

	// Rounds down to a power of two, and never below one.
	static constexpr size_t floor_pow2(size_t v) noexcept { return std::max<size_t>(1, std::bit_floor(v)); }

  public:
	static constexpr size_t bucket_count_for(size_t mb) noexcept
	{
		return floor_pow2((mb * 1024 * 1024) / sizeof(Bucket));
	}

	// The bucket count is a power of two so probe/store can index with a mask
	// instead of a modulo, and it is rounded DOWN rather than to the nearest
	// power of two. Down is deliberate: the argument is a memory budget, so
	// overshooting it would be the worse failure -- a caller capping the table
	// for a constrained machine must not get a larger one than it asked for.
	//
	// The cost is that the allocation is generally smaller than the request, by
	// up to half. The engine's 192 MiB request rounds down to 2^21 buckets, so
	// 128 MiB of entries.
	// The constructor's 256 MiB default below fits exactly and so yields 2^22
	// buckets, double the engine's; only tests use it, since AIPerplex always
	// passes a size explicitly.
	// memory_mb() reports what was actually allocated for exactly this reason.
	explicit TranspositionTable(size_t mb = 256)
	    : table(bucket_count_for(mb)), index_mask(table.size() - 1), requested_mb(mb)
	{
		assert(reinterpret_cast<uintptr_t>(table.data()) % alignof(Bucket) == 0);
	}
	// Whether the value carries a distance: a tablebase result or a mate
	bool is_proven_score(int value) const noexcept
	{
		assert(value < GameValues::Mate + MAX_PLY);
		return std::abs(value) >= GameValues::Proven_Threshold;
	}

	// Storage: normalize table and mate scores to a distance from this node. The bands start low enough
	// that every distance within the searchable plies is rebased; Mate +/- MAX_PLY fits in int16_t (defines.h).
	int16_t normalize_for_storage(int16_t value, int ply) const noexcept
	{
		if (value >= GameValues::Proven_Threshold) {
			// Win: add ply to "push back" its distance
			return static_cast<int16_t>(value + ply);
		} else if (value <= -GameValues::Proven_Threshold) {
			// Loss: subtract ply
			return static_cast<int16_t>(value - ply);
		}
		return value; // Unproven scores unchanged
	}

	// Retrieval: denormalize table and mate scores. See normalize_for_storage re: the narrowing cast.
	int16_t denormalize_from_storage(int16_t stored_value, int ply) const noexcept
	{
		if (stored_value >= GameValues::Proven_Threshold) {
			// Win: back to a distance from this node
			return static_cast<int16_t>(stored_value - ply);
		} else if (stored_value <= -GameValues::Proven_Threshold) {
			// Loss: add ply
			return static_cast<int16_t>(stored_value + ply);
		}
		return stored_value;
	}

	// One generation per top-level search, never per depth: replacement charges each generation, so
	// per-depth ages would penalise the search's own earlier depths. The 8-bit age still wraps after
	// 256 searches without a clear(), when a surviving entry reads as fresh again.
	void newSearch() { current_age.fetch_add(1, std::memory_order_relaxed); }

	uint8_t currentAge() const noexcept { return current_age.load(std::memory_order_relaxed); }

	void setStatsSearchStartAge(uint8_t search_start_age) noexcept { stats_search_start_age = search_start_age; }

	// Whether an entry was written since the search that began at search_start_age, whose ages now
	// span search_age_span generations. The one window hashfull and eviction stats both count.
	static constexpr bool writtenThisSearch(uint8_t entry_age, uint8_t search_start_age, int search_age_span) noexcept
	{
		const int entry_distance = ageDistance(entry_age, search_start_age);
		return entry_distance > 0 && entry_distance <= search_age_span;
	}

	// UCI hashfull: permille of a fixed front-table sample written since this search began.
	int hashfull(uint8_t search_start_age) const
	{
		constexpr size_t sample_size = 1000;
		static_assert(sample_size % BUCKET_SIZE == 0);
		const size_t buckets_to_sample = std::min(sample_size / BUCKET_SIZE, table.size());
		const size_t entries_to_sample = buckets_to_sample * BUCKET_SIZE;
		const int search_age_span = ageDistance(currentAge(), search_start_age);
		size_t occupied = 0;

		for (size_t idx = 0; idx < buckets_to_sample; ++idx) {
			for (const auto& slot : table[idx].slots) {
				const PackedEntry entry = load(slot);
				occupied += !entry.empty() && writtenThisSearch(entry.age, search_start_age, search_age_span);
			}
		}

		// entries_to_sample is never 0: floor_pow2() guarantees table.size() >= 1, so
		// buckets_to_sample >= 1 and the multiply by BUCKET_SIZE keeps it non-zero.
		// NOLINTNEXTLINE(clang-analyzer-core.UndefinedBinaryOperatorResult)
		return static_cast<int>(occupied * 1000 / entries_to_sample);
	}

	// A returned entry may belong to another position, through a key collision or a slot mixed by
	// racing stores, so its best move is only a hint to match against generated moves.
	std::optional<TTEntry> probe(std::uint64_t key, int current_ply) const
	{
		const size_t index = bucket_index(key);
		const auto& bucket = table[index];

		for (const auto& slot : bucket.slots) {
			const PackedEntry entry = load(slot);
			if (entry.matches(key)) {
				TTEntry result = entry.unpack();
				// Denormalize table and mate scores for current ply
				if (is_proven_score(result.value)) {
					result.value = denormalize_from_storage(result.value, current_ply);
				}
				return result;
			}
		}
		return std::nullopt;
	}

	// Decides on one snapshot of each slot. Under Lazy SMP two stores can pick the same slot and lose
	// an entry, put one key in two slots (probes then find the first), or interleave and leave a mixed
	// slot (see Slot). At one thread every snapshot is exact.
	//
	// static_eval is the writer's Evaluate() of this position, or kNoStaticEval. It has no default so
	// that no call site can forget it.
	TTStoreOutcome store(std::uint64_t key, int16_t value, int16_t depth, int16_t ply, Move best_move, BoundType bound,
	                     NodeType node_type, SearchPhase phase, int16_t static_eval)
	{
		assert(static_eval == kNoStaticEval || std::abs(static_eval) < GameValues::Proven_Threshold);
		const size_t index = bucket_index(key);
		auto& bucket = table[index];

		const uint8_t age = current_age.load(std::memory_order_relaxed);
		std::array<PackedEntry, BUCKET_SIZE> snapshots;
		size_t replace_index = 0;
		int worst_score = std::numeric_limits<int>::max();
		bool found_empty = false;
		bool same_key = false;

		for (size_t i = 0; i < BUCKET_SIZE; ++i) {
			snapshots[i] = load(bucket.slots[i]);
			const auto& entry = snapshots[i];

			if (entry.matches(key)) {
				// Exact same position: this slot is the only candidate, but whether the
				// incoming entry earns it is still a replacement decision -- see below.
				replace_index = i;
				same_key = true;
				break;
			}

			// An empty slot costs nothing to fill, so it is taken ahead of any occupied
			// entry rather than competing on score. Scoring it would make the bucket's
			// effective associativity depend on the replacement arithmetic: an entry whose
			// score sits below an empty slot's is evicted while that slot stays empty.
			if (entry.empty()) {
				if (!found_empty) {
					found_empty = true;
					replace_index = i;
				}
				continue;
			}
			if (found_empty) {
				continue;
			}

			const int score = replacementScore(entry.unpack(), age);
			if (score < worst_score) {
				worst_score = score;
				replace_index = i;
			}
		}
		PackedEntry entry = snapshots[replace_index];

		if (same_key) {
			// Both sides describe the same position, so the ranking that decides evictions
			// decides this too: a quiescence result must not displace the main entry pvs()
			// mines for a hash move, and a shallow re-visit must not discard a deeper result.
			//
			// A declined store is dropped whole. Nothing is merged into the retained entry and
			// its age is not refreshed, so keeping it here does not also keep it alive against
			// the other keys in the bucket -- that would be a change to the eviction path.
			if (!sameKeyStoreWins(entry.unpack(), depth, phase, node_type, bound, age))
				return TTStoreOutcome::Declined;

			// The stored move is a pure ordering hint for this same position, and several
			// stores that legitimately win here carry none: pvs()'s null-move cutoff and its
			// terminal mate/stalemate store both write Move::EmptyMove() at full depth.
			// Keeping the old move leaves the node ordered rather than erasing the hint.
			//
			// The move is inherited across a phase change too, so a QUIESCENCE entry can end
			// up holding a quiet move no capture-only generator would produce. That is inert
			// while quiescence() never reads best_move and pvs() reads it only from MAIN
			// entries; a change that lets quiescence mine a hash move has to revisit this.
			//
			// Only on the same-key path: on the eviction path the stored move belongs to a
			// different position, and no probe could tell such a hint from a real one.
			if (best_move.is_null())
				best_move = entry.best_move;

			// The same key is the same position, and so the same static eval: everything Evaluate()
			// reads is in the key, and the search never stores a dead-draw eval, the one input that
			// is not. A declined store above merges no eval either, for the reason it merges nothing.
			if (static_eval == kNoStaticEval)
				static_eval = entry.static_eval();
		}

		const bool was_empty = entry.empty();
		TTStoreOutcome outcome =
		    same_key ? TTStoreOutcome::Refreshed : (was_empty ? TTStoreOutcome::Filled : TTStoreOutcome::Evicted);
		if constexpr (kTTStatsCompiled) {
			if (outcome == TTStoreOutcome::Evicted &&
			    writtenThisSearch(entry.age, stats_search_start_age, ageDistance(age, stats_search_start_age)))
				outcome = TTStoreOutcome::EvictedCurrentSearch;
		}

		entry.set_key_eval(key, static_eval);
		entry.value = normalize_for_storage(value, ply);
		entry.depth = depth;
		entry.best_move = best_move;
		entry.set_bound(bound);
		entry.set_node_type(node_type);
		entry.age = age;
		entry.set_phase(phase);
		publish(bucket.slots[replace_index], entry);

		// Load first, so after the first store the flag's cache line is only read.
		if (!written_since_clear.load(std::memory_order_relaxed))
			written_since_clear.store(true, std::memory_order_relaxed);
		return outcome;
	}

	// Whether an incoming store takes the slot from the entry already holding its key.
	//
	// The retention ranking answers a question about two *different* positions competing for
	// one slot, and it quantises in order to: a quiescence ply is worth half a main-search
	// ply, the PV bonus is priced at two plies, and the bound is not an input at all. On the
	// same key those collapsed distinctions are exactly what separates two claims about one
	// position, so a deeper same-phase claim wins outright, the ranking decides the rest and the
	// raw fields settle its ties.
	bool sameKeyStoreWins(const TTEntry& stored, int16_t depth, SearchPhase phase, NodeType node_type, BoundType bound,
	                      uint8_t age) const noexcept
	{
		// A deeper search of the same position in the same phase supersedes the stored one, PV
		// or not. The PV bonus prices which position to keep, and every depth of a search shares
		// one age, so without this a PV entry would block its own deeper result for the search.
		if (phase == stored.phase && depth > stored.depth)
			return true;

		const int incoming_score = replacementScore(depth, phase, node_type, /*age_diff=*/0);
		const int stored_score = replacementScore(stored, age);
		if (incoming_score != stored_score)
			return incoming_score > stored_score;

		// pvs() mines main entries for a hash move, and quiescence() reads one only for a bound
		// it can cut off on, so a cross-phase tie is not a tie: the main-search entry holds the
		// slot either way, and is the more useful of the two to both readers. Only
		// one of those ways is reachable today -- an incoming main store carries at least depth
		// 1 and so scores at least 256, while the quiescence band is capped at -256 -- but that
		// is a property of the constants, not of this decision, so the step is written whole.
		if (phase != stored.phase)
			return phase == SearchPhase::MAIN;

		// Raw depth, because the halving rounds several quiescence budgets onto one rank (1, 0
		// and -1 all reach 0) and the PV bonus buys two plies. Neither makes the shallower
		// claim the stronger one, and quiescence() admits an entry on raw depth alone. The phases
		// match here and a deeper store has already won, so only a shallower one is decided.
		if (depth != stored.depth)
			return depth > stored.depth;

		// An exact score resolves a node under any window, where a bound cuts off only when it
		// falls outside it, so exactness is not traded for freshness. In the main search an
		// exact score from searched moves means a PV node, since a null window cannot produce
		// one, so it meets a bound here only when one generation of age has cancelled the PV
		// bonus: the trade is that the previous search's exact value outlives a same-depth bound
		// for one more search, after which the ranking retires it on age; within a search the PV
		// bonus decides before this step. Terminal and tablebase scores are exact without being
		// PV nodes, and can meet one at any age.
		// In quiescence the two meet within a generation, where the exact score is a stand-pat
		// and the bound searched a capture that failed low.
		if ((bound == BoundType::EXACT) != (stored.bound == BoundType::EXACT))
			return bound == BoundType::EXACT;

		// Nothing separates them: the same node re-searched, which is what PVS's re-search and
		// the aspiration retries do on every widening. The fresher result wins.
		return true;
	}

	// Express a quiescence entry's remaining budget on the main search's depth scale, so
	// replacementScore() can rank both phases with one arithmetic. A quiescence ply resolves
	// far less than a main-search ply, hence the discount; both units count search still to
	// come, so more is better on either side of the comparison.
	static constexpr int quiescenceEquivalentDepth(int quiescenceBudget) noexcept { return quiescenceBudget / 2; }

	static constexpr int ageDistance(int newer, int older) noexcept { return (newer - older) & 0xFF; }

	// Retention rank for replacement decisions, higher is better: depth, plus a PV bonus, minus a
	// quiescence penalty and an age penalty.
	static constexpr int replacementScore(const TTEntry& entry, int age) noexcept
	{
		return replacementScore(entry.depth, entry.phase, entry.node_type, ageDistance(age, entry.age));
	}

	// The same ranking for content that is not in the table yet, so store() can weigh an
	// incoming entry against the one it would replace. An entry being written always carries
	// the current age, hence an age difference of zero.
	static constexpr int replacementScore(int16_t depth, SearchPhase phase, NodeType node_type, int age_diff) noexcept
	{
		// PV nodes are more valuable to keep
		const int pv_bonus = (node_type == NodeType::PV_NODE) ? 512 : 0;

		// depth is remaining search in both phases; quiescence plies are discounted to
		// the main scale before they compete, so the entry that kept more search wins.
		const int adjusted_depth = (phase == SearchPhase::MAIN) ? depth : quiescenceEquivalentDepth(depth);

		// A quiescence entry resolves captures from a single node; a main-search entry of the
		// same nominal depth stands for a main-search subtree, and pvs() mines main entries for a
		// hash move even when they are too shallow to cut off. The penalty puts the entire
		// quiescence band below main-search depth 0, so quiescence content displaces main
		// content only by being newer, never by claiming more depth. It has to clear the
		// PV bonus as well as the discounted depth to do that: a full budget marked PV_NODE
		// otherwise reaches 7 * 256 + 512 = 2304.
		const int phase_bonus = (phase == SearchPhase::MAIN) ? 0 : -2560;
		return adjusted_depth * 256 + pv_bonus + phase_bonus - age_diff * 512;
	}

	// Lifecycle operation: callers must ensure no search can store concurrently, which is what makes
	// written_since_clear exact here. tt_mutex serializes clear calls; store() takes no lock.
	// Returns whether stored entries were removed.
	bool clear()
	{
		const std::scoped_lock g(tt_mutex);
		if (!written_since_clear.load(std::memory_order_relaxed)) {
			// With no entries, current_age need not be reset: replacementScore()
			// compares only age differences, and the next entry adopts this age.
			return false;
		}

		for (auto& bucket : table) {
			for (auto& slot : bucket.slots)
				publish(slot, PackedEntry{});
		}
		current_age.store(0, std::memory_order_relaxed);
		written_since_clear.store(false, std::memory_order_relaxed);
		return true;
	}

	// diagnostics
	size_t bucket_count() const noexcept { return table.size(); }

	// What Board prefetches a child's bucket from: PrefetchTarget::bucket_for() is bucket_index() in
	// bytes, which holds while a bucket is one 64-byte line. Valid until this table is destroyed.
	PrefetchTarget prefetch_target() const noexcept
	{
		static_assert(sizeof(Bucket) == PrefetchTarget::BUCKET_BYTES);
		return {reinterpret_cast<const char*>(table.data()), index_mask};
	}

	// What the constructor was asked for. Reported separately from what was
	// allocated because the two differ -- see the constructor comment.
	size_t requested_memory_mb() const noexcept { return requested_mb; }

	// Bytes holding TT entries, which is everything the table allocates.
	size_t entry_bytes() const noexcept { return table.size() * sizeof(Bucket); }

	// Megabytes actually allocated for entries -- NOT the constructor argument.
	// Reporting the request here instead would make the table's single memory
	// diagnostic incapable of revealing the shortfall it is there to describe.
	size_t memory_mb() const noexcept { return entry_bytes() / (size_t{1024} * 1024); }
};
