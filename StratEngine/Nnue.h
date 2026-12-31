#pragma once
#include "Board.h"
#include <array>
#include <cstdint>
#include <memory>
#include <span>

// The network evaluation: Viridithas' "semiotic", (768 x 9 king buckets, mirrored) -> 1536x2 -> 1 x 8
// output buckets, squared clipped ReLU. Its source, licence and hash are in Docs/Dependencies.md. Scores
// here are the network's own, before the scaling and the drawn endings Evaluator::FromNetwork() applies.
namespace Nnue {
	inline constexpr int kHidden = 1536;
	inline constexpr int kKingBuckets = 9;
	inline constexpr int kOutputBuckets = 8;

	using PieceSet = std::array<BITBOARD, ALL_PIECETYPES>;

	// The network's score for the side to move, on its own scale (a pawn is roughly 250). Recomputes
	// everything in plain scalar code: what State::Evaluate() must equal, and what `eval` prints from.
	int EvaluateReference(const Board& board) noexcept;

#ifdef STRAT_ENABLE_TEST_ACCESS
	// The embedded network file, for the tests that bound its weights.
	std::span<const unsigned char> NetworkBytes() noexcept;
#endif

	// One search thread's accumulators: a slot per ply, and a cache entry per side and view key.
	//
	// A side's view key is its king's bucket and whether its board is mirrored. It selects that side's
	// weights, so sums can be patched into another position by the pieces that differ, but only when the
	// key is the same. Slots and entries record the pieces and the key they were summed for, so nothing
	// has to tell this class about a make, an unmake, a null move, a new root or a new game.
	class State {
	  public:
		State();

		// EvaluateReference(board), each side patched from the nearest usable slot or cache entry.
		int Evaluate(const Board& board) noexcept;

#ifdef STRAT_ENABLE_TEST_ACCESS
		// Where the last Evaluate() took each side from. A wrong choice still scores exactly, only slower.
		struct Source {
			int key = 0;      // king bucket, plus kKingBuckets when mirrored
			int distance = 0; // pieces patched
			bool from_cache = false;
		};
		const std::array<Source, NUM_COLORS>& last_sources() const noexcept { return last_sources_; }
#endif

	  private:
		static constexpr int kViewKeys = 2 * kKingBuckets;
		static constexpr int kNoKey = -1; // a slot not yet written

		struct alignas(64) Slot {
			int16_t sums[NUM_COLORS][kHidden];
			PieceSet pieces;
			std::array<int, NUM_COLORS> keys;
		};
		struct alignas(64) CacheEntry {
			int16_t sums[kHidden];
			PieceSet pieces;
		};

		std::unique_ptr<Slot[]> slots_;
		std::unique_ptr<CacheEntry[][kViewKeys]> cache_; // [side][key]
		size_t last_ = 0;                                // the last slot written
#ifdef STRAT_ENABLE_TEST_ACCESS
		std::array<Source, NUM_COLORS> last_sources_;
#endif
	};
} // namespace Nnue
