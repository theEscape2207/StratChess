#pragma once
#include "Board.h"
#include <array>
#include <cstdint>
#include <memory>
#include <span>

// The network evaluation: Viridithas' "artemis", 768 -> 1536x2 -> 1, squared clipped ReLU. Its source,
// licence and hash are in Docs/Dependencies.md. Scores here are the network's own, before the scaling
// and the drawn endings Evaluator::FromNetwork() applies.
namespace Nnue {
	inline constexpr int kHidden = 1536;

	// The hidden layer's sums for one set of pieces, and the pieces it was summed over.
	struct alignas(64) Accumulator {
		int16_t side[NUM_COLORS][kHidden];
		std::array<BITBOARD, ALL_PIECETYPES> pieces;
	};

	// The network's score for the side to move, on its own scale (a pawn is roughly 250). Recomputes
	// everything in plain scalar code: what State::Evaluate() must equal, and what `eval` prints from.
	int EvaluateReference(const Board& board) noexcept;

#ifdef STRAT_ENABLE_TEST_ACCESS
	// The embedded network file, for the tests that bound its weights.
	std::span<const unsigned char> NetworkBytes() noexcept;
#endif

	// One search thread's accumulators, one slot per ply. Every slot records the pieces it was summed
	// over, so any slot can be patched into any position by the pieces that differ, and nothing has to
	// tell this class about a make, an unmake, a null move, a new root or a new game. That works because
	// the network has no king buckets: a piece's weights do not depend on where a king stands.
	class State {
	  public:
		State();

		// EvaluateReference(board), patched from the nearest of a few recent slots.
		int Evaluate(const Board& board) noexcept;

	  private:
		static constexpr size_t kEmptySlot = MAX_PLY + 1; // no pieces: the refresh source

		std::unique_ptr<Accumulator[]> slots_;
		size_t last_ = kEmptySlot;
	};
} // namespace Nnue
