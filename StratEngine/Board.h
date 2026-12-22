#pragma once

#include "Compat.h"
#include "BitBoardHelper.h"
#include "Move.h"
#include "GameState.h"
#include "PieceHelper.h"
#include "PrefetchTarget.h"
#include "MoveHelper.h"
#include <cstdint>
#include <span>
#include <vector>

class Board final {
  public:
	Board();

	// Asserts in Debug builds if the FEN does not parse — there is no way to report failure from a
	// constructor, and every caller passes a literal, so a malformed one is a bug in the caller.
	// In Release the board is left empty, matching SetupFromFEN's contract below.
	explicit Board(const std::string& fen);

	// --- Position setup ---
	void SetDefaultBoard();

	// Applies a FEN string to the board. Returns false if the FEN does not parse, leaving the board
	// exactly as it was — for a freshly constructed Board that means empty, which still evaluates
	// and generates moves, so a caller that proceeds regardless operates on a position it never
	// loaded. Hence [[nodiscard]]: the result has to be handled.
	//
	// A FEN that does parse can still have inconsistent metadata (an en-passant square with no
	// pawn behind it, castling rights with no rook to back them) — those get repaired rather than
	// rejected. The repairs overload replaces its vector contents with one message per repair so a
	// caller without a visible log (UCI mode) can tell the client its position was not applied verbatim.
	[[nodiscard]] bool SetupFromFEN(const std::string& fen);
	[[nodiscard]] bool SetupFromFEN(const std::string& fen, std::vector<std::string>& repairs);
	std::string ExtractFEN() const;

	// --- Move execution ---
	bool DoMove(const Move&);
	void UndoMove(const Move&);

	// Null-move helpers: make/unmake a side-to-move pass without changing material.
	// These are used by search algorithms implementing null-move pruning. They
	// must preserve the same push/pop semantics as DoMove/UndoMove (ply bookkeeping,
	// zobrist history, repetition stack).
	void DoNullMove();
	void UndoNullMove();

	// Depth of the in-flight (unmatched) DoMove/DoNullMove recursion since the
	// last permanently-committed position: state_history_ only needs to span
	// search recursion, not game length.
	size_t GetSearchDepth() const noexcept { return current_ply_; }

	// Makes the current position permanent. Call after every move that will never be undone (a real
	// game move, or a UCI position replay), before the next one: it resets the search depth and
	// settles the position's repetition identity.
	void CommitPosition();

	// --- Position queries ---

	// True if the king of the side to move is attacked. Called from DoMove before change_player(),
	// where the side to move is still the side that just moved — i.e. "did that move leave its own
	// king in check".
	bool InCheck() const noexcept;

	// True if the side to move is in check and has no legal move. Makes and unmakes moves. Out of
	// line so its MoveList stays off the frame of every search node that calls check_draws().
	STRAT_NOINLINE bool IsCheckmated();

	// True if the king of the side NOT to move is attacked. Unlike InCheck() this is not a legal
	// state: the waiting side would have had to leave its king en prise, so a position where it
	// holds cannot arise from a legal game. Used to reject illegal FENs at load.
	bool WaitingSideInCheck() const noexcept;

	// Returns the effective moving piece for a move that has NOT yet been applied.
	// For non-promotion moves: the piece currently on m.from().
	// For promotion moves: the promoted piece (derived from MoveType flags + pawn color).
	ePiece GetEffectiveMovPiece(const Move& m) const noexcept;

	// Returns the piece captured by this move (before it is applied to the board).
	// For CAPTURE / PROMOTION_*_CAPTURE: the piece on move.to().
	// For EP_CAPTURE: the opposite-side pawn (not on move.to()).
	// For all other move types: NO_PIECE.
	ePiece GetCapturedPiece(const Move& m) const noexcept
	{
		if (!MoveHelper::IsCapture(m))
			return ePiece::NO_PIECE;
		return (m.flags() == MoveFlags::EP_CAPTURE) ? PieceHelper::OppositePawn(side_to_move_) : mailbox_[m.to()];
	}

	// Returns true if any square covered by mask is occupied
	bool IsOccupied(BITBOARD mask) const noexcept { return Bits::isAnyBitSet(bitboards_[ALL_PIECES], mask); }

	bool IsLegalMove(const Move& move)
	{
		if (!DoMove(move))
			return false;
		UndoMove(move);
		return true;
	}

	bool is_repetition(int ply) const;

	// True if any position since the last irreversible move, the current one included, has occurred
	// twice. is_repetition() asks only about the current position.
	bool has_repeated_since_irreversible() const noexcept;

	// --- State accessors ---
	eColor GetCurrentColor() const noexcept { return side_to_move_; }

	ePiece GetPiece(eSquare square) const noexcept
	{
		assert(square < ALL_SQUARES);
		return mailbox_[square];
	}
	ePiece GetPiece(int square) const noexcept { return GetPiece(static_cast<eSquare>(square)); }

	int GetMaterialScore(eColor color) const noexcept { return material_score_[color]; }

	// The board is the single authority for the position metadata below. Move generation, the
	// Zobrist hash and the undo stack all read it from here, so there is no second object that
	// could disagree with the position these accessors describe.
	eSquare ep_square() const noexcept { return state_.ep_square; }
	uint8_t castling_rights() const noexcept { return state_.castling_rights; }
	int halfmove_clock() const noexcept { return state_.halfmove_clock; }
	int fullmove_count() const noexcept { return state_.fullmove_count; }
	Move last_move() const noexcept { return state_.last_move; }

	uint64_t get_zobrist_hash() const noexcept { return zobrist_hash_; }

	// The table DoMove and DoNullMove prefetch the child's bucket from. A copy carries it, so the
	// search binds it after copying its root and resets it after its helpers join.
	void SetPrefetchTarget(const PrefetchTarget& target) noexcept { prefetch_target_ = target; }
	const PrefetchTarget& prefetch_target() const noexcept { return prefetch_target_; }

	// Prefetches the child's bucket before DoMove(m), so the miss overlaps the parent's per-move work.
	// KeyAfter(m) predicts the child's key; it is exact except for en-passant captures, where the
	// captured pawn is left in, so no caller may treat it as the real key.
	void PrefetchChild(const Move& m) const noexcept;
	uint64_t KeyAfter(const Move& m) const noexcept;

	std::span<const BITBOARD> GetBitBoards() const noexcept;

	// Returns the index of the least-significant set bit (square of first piece).
	// Precondition: mask != 0. std::countr_zero compiles to TZCNT on x64.
	static STRAT_FORCEINLINE eSquare GetFirstPiece(BITBOARD mask) noexcept
	{
		assert(mask != 0);
		return static_cast<eSquare>(std::countr_zero(mask));
	}

	// Returns the index of the most-significant set bit. Precondition: mask != 0.
	// std::countl_zero compiles to LZCNT on x64.
	//
	// "First" and "last" are square-INDEX order (a8 = 0 ... h1 = 63), not board
	// direction, so which of the two picks the piece nearest a given square
	// depends on the colour whose forward direction is being scanned: White's
	// forward is decreasing index, Black's increasing.
	static STRAT_FORCEINLINE eSquare GetLastPiece(BITBOARD mask) noexcept
	{
		assert(mask != 0);
		return static_cast<eSquare>(63 - std::countl_zero(mask));
	}

  private:
	using TBitboards = std::array<BITBOARD, ALL_BITBOARDS>;
	using PiecePlacement = std::tuple<ePiece, eSquare>;
	using PiecePlacements = std::vector<PiecePlacement>;

	// One ply's reversible state: every field precedes the move except captured_piece.
	// zobrist_hash, last_irreversible_ply and captured_piece are meaningful only in history entries.
	// Field order is chosen for size: the members sum to 24, so the static_assert below is what
	// proves no padding was inserted.
	struct PositionState {
		uint64_t zobrist_hash{0};
		uint32_t last_irreversible_ply{0};
		eSquare ep_square{NO_SQUARE};
		Move last_move;
		uint16_t halfmove_clock{0};
		uint16_t fullmove_count{1};
		uint8_t castling_rights{CastlingRights::ALL};
		ePiece captured_piece{ePiece::NO_PIECE};
	};
	static_assert(sizeof(PositionState) == 24, "PositionState must stay padding-free");

	// --- Internal position setup ---
	void setup_board(const PiecePlacements&);
	void clear_board();
	bool setup_from_fen_impl(const std::string& fen, std::vector<std::string>* repairs);

	// True if the position these pieces describe can legally be on the board with `sideToMove` to
	// move. Evaluated on a scratch board, so it is safe to ask before committing anything: a caller
	// that rejects a position must leave the current one untouched.
	static bool position_is_legal(const PiecePlacements& pieces, eColor side_to_move);

	// --- Low-level piece manipulation (bitboard + mailbox, no material update) ---
	// Note: these also update zobrist_hash_ as a side-effect.
	void add_piece(eSquare square, ePiece piece);
	void remove_piece(eSquare square, ePiece piece);
	void move_piece(ePiece piece, eSquare from, eSquare to);

	// --- Material-tracking piece operations ---
	void add_piece_to_board(ePiece piece, eSquare sq);
	void remove_piece_from_board(ePiece piece, eSquare sq);

	// --- Mailbox helpers ---
	void clear_square(eSquare square) noexcept
	{
		assert(PieceHelper::IsNotEmpty(GetPiece(square)));
		mailbox_[square] = ePiece::NO_PIECE;
	}

	void set_square(eSquare square, ePiece piece) noexcept
	{
		assert(PieceHelper::IsNoPiece(GetPiece(square)));
		mailbox_[square] = piece;
	}

	// --- Bitboard helpers ---
	bool clear_bitboard_square(TBitboards::size_type index, eSquare square) noexcept
	{
		return BitBoardHelper::clear_bits(bitboards_[index], g_bbMask[square]);
	}

	void set_bitboard_square(TBitboards::size_type index, eSquare square) noexcept
	{
		BitBoardHelper::set_bits(bitboards_[index], g_bbMask[square]);
	}

	// Returns the bitboard array index for a piece type + color combination
	static constexpr size_t bitboard_index(ePieceType piece, eColor color) noexcept
	{
		return static_cast<size_t>(piece) + static_cast<size_t>(color);
	}

	// True if `color`'s king is attacked; the body of InCheck() and WaitingSideInCheck().
	bool king_attacked(eColor color) const noexcept;

	// --- Zobrist hash helpers ---
	void update_zobrist_castling(uint8_t old_rights, uint8_t new_rights) noexcept;
	void update_zobrist_ep(eSquare old_ep, eSquare new_ep) noexcept;
	void update_zobrist_side() noexcept;
	void change_player() noexcept
	{
		side_to_move_ = (side_to_move_ == eColor::WHITE) ? eColor::BLACK : eColor::WHITE;
		update_zobrist_side();
	}

	// --- Repetition tracking ---
	void update_threefold_rep(const Move&, ePiece mov_piece);
	void push_position();
	void pop_position();
	void reset_repetition_history();
	bool has_legal_en_passant();

	// --- Debug ---
	bool test_bitboards() const;
	void print_all_bitboards(const TBitboards& boards, std::ostream&) const;

	// ---- Member variables ----

	eColor side_to_move_{eColor::WHITE};

	std::array<ePiece, ALL_SQUARES> mailbox_{};
	TBitboards bitboards_{{0}};

	size_t current_ply_{0};

	// Repetition tracking
	std::vector<uint64_t> position_history_;
	size_t last_irreversible_ply_{0};

	int material_score_[NUM_COLORS]{0};

	// Ply-indexed undo state (pre-allocated to MAX_PLY for O(1) unmake)
	PositionState state_{};
	std::array<PositionState, MAX_PLY> state_history_{};

	void snapshot_state(ePiece captured_piece) noexcept
	{
		PositionState& saved = state_history_[current_ply_];
		saved = state_;
		saved.zobrist_hash = zobrist_hash_;
		saved.last_irreversible_ply = static_cast<uint32_t>(last_irreversible_ply_);
		saved.captured_piece = captured_piece;
	}

	void restore_state() noexcept { state_ = state_history_[current_ply_]; }

	uint64_t zobrist_hash_{0};
	PrefetchTarget prefetch_target_;
};

std::ostream& operator<<(std::ostream&, const Board&);

// ============================================================================
// Zobrist key tables for castling, en-passant and side-to-move
// Declared here, defined in Board.cpp.
// ============================================================================
namespace zobrist {
	extern std::array<std::array<uint64_t, NUM_SQUARES>, ALL_PIECETYPES> piece_keys;
	extern std::array<uint64_t, 16> castling_keys;
	extern std::array<uint64_t, NUM_SQUARES> ep_keys;
	extern uint64_t side_key;

	void initialize() noexcept;
} // namespace zobrist

// Force-inlined, as is PrefetchChild: left to the inliner, clang-cl keeps KeyAfter out of line, and
// out of line it gains nothing. A lost inline costs the whole speedup silently.
// The en-passant miss is deliberate: one more branch per move for a ~1-in-2,000 move, where a wrong
// key only wastes a prefetch and DoMove's own prefetch still fetches the right bucket.
STRAT_FORCEINLINE uint64_t Board::KeyAfter(const Move& m) const noexcept
{
	const ePiece moved = mailbox_[m.from()];
	assert(PieceHelper::IsActual(moved) && "an empty from-square indexes past piece_keys");
	uint64_t key = zobrist_hash_ ^ zobrist::side_key ^ zobrist::piece_keys[moved][m.from()] ^
	               zobrist::piece_keys[MoveHelper::IsPromote(m) ? GetEffectiveMovPiece(m) : moved][m.to()];
	if (const ePiece captured = mailbox_[m.to()]; PieceHelper::IsActual(captured))
		key ^= zobrist::piece_keys[captured][m.to()];
	if (state_.ep_square != NO_SQUARE)
		key ^= zobrist::ep_keys[state_.ep_square];
	if (const eSquare ep = MoveHelper::GetEnPassantSquare(m, moved); ep != NO_SQUARE)
		key ^= zobrist::ep_keys[ep];
	if (const uint8_t rights = state_.castling_rights; rights != CastlingRights::NONE) [[unlikely]] {
		static constexpr auto kept = [] {
			using namespace CastlingRights;
			std::array<uint8_t, NUM_SQUARES> t{};
			t.fill(ALL);
			t[a1] = ALL & ~WHITE_QUEENSIDE;
			t[h1] = ALL & ~WHITE_KINGSIDE;
			t[a8] = ALL & ~BLACK_QUEENSIDE;
			t[h8] = ALL & ~BLACK_KINGSIDE;
			t[e1] = ALL & ~WHITE_BOTH;
			t[e8] = ALL & ~BLACK_BOTH;
			return t;
		}();
		const uint8_t after = rights & kept[m.from()] & kept[m.to()];
		if (after != rights)
			key ^= zobrist::castling_keys[rights] ^ zobrist::castling_keys[after];
		const ePiece rook = PieceHelper::AsPiece(ROOK, side_to_move_);
		if (m.flags() == MoveFlags::KING_CASTLE)
			key ^= zobrist::piece_keys[rook][m.to() + 1] ^ zobrist::piece_keys[rook][m.to() - 1];
		else if (m.flags() == MoveFlags::QUEEN_CASTLE)
			key ^= zobrist::piece_keys[rook][m.to() - 2] ^ zobrist::piece_keys[rook][m.to() + 1];
	}
	return key;
}

STRAT_FORCEINLINE void Board::PrefetchChild(const Move& m) const noexcept
{
	StratPrefetch(prefetch_target_.bucket_for(KeyAfter(m)));
}
