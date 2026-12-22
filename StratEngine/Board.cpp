// This is an independent project of an individual developer. Dear PVS-Studio, please check it.

// PVS-Studio Static Code Analyzer for C, C++ and C#: http://www.viva64.com
#include "Common.h"
#include "Board.h"
#include "MoveGenerator.h"
#include "MoveHelper.h"
#include "PieceHelper.h"
#include "Utils/FENParser.h"
#include <random>

// Zobrist key tables (defined here, declared in Board.h)
namespace zobrist {
	std::array<std::array<uint64_t, NUM_SQUARES>, ALL_PIECETYPES> piece_keys;
	std::array<uint64_t, 16> castling_keys;
	std::array<uint64_t, NUM_SQUARES> ep_keys;
	uint64_t side_key;

	void initialize() noexcept
	{
		// Fills the global key tables exactly once. Every Board must see identical keys, or
		// hashes from different boards (e.g. Lazy SMP thread copies) would disagree for the same
		// position; the function-local static makes concurrent Board construction race-free.
		static const bool once = [] {
			// Deterministic seed for reproducibility -- not security-sensitive, so deliberate.
			std::mt19937_64 rng(0x123456789ABCDEF0ULL); // NOLINT(bugprone-random-generator-seed)

			// Fills piece_keys with random 64-bit values for piece-placement Zobrist hashing.
			for (int piece = ePiece::WHITE_PAWN; piece < ALL_PIECETYPES; ++piece) {
				for (int square = 0; square < ALL_SQUARES; ++square) {
					piece_keys[piece][square] = rng();
				}
			}

			for (auto& key : castling_keys)
				key = rng();

			for (auto& key : ep_keys)
				key = rng();

			side_key = rng();
			return true;
		}();
		(void)once;
	}
} // namespace zobrist

Board::Board()
{
	mailbox_.fill(ePiece::NO_PIECE);
	zobrist::initialize();
}

Board::Board(const std::string& fen) : Board()
{
	[[maybe_unused]] const bool ok = SetupFromFEN(fen);
	assert(ok && "Board(fen): malformed FEN, board left empty");
}

void Board::clear_board()
{
	bitboards_.fill(0);
	mailbox_.fill(ePiece::NO_PIECE);

	side_to_move_ = WHITE;
	state_ = PositionState{};
	reset_repetition_history();
	current_ply_ = 0;

	state_history_.fill(PositionState{});
	material_score_[WHITE] = material_score_[BLACK] = 0;
	zobrist_hash_ = 0;
}

// Adds a piece to all relevant bitboards, the mailbox, and the Zobrist hash.
// Does NOT update material score — use add_piece_to_board for that.
void Board::add_piece(eSquare square, ePiece piece)
{
	set_bitboard_square(piece, square);
	set_bitboard_square(bitboard_index(ALL_FROM_COLOR, PieceHelper::Color(piece)), square);
	set_bitboard_square(ALL_PIECES, square);

	set_square(square, piece);
	zobrist_hash_ ^= zobrist::piece_keys[piece][square];

	assert(test_bitboards());
}

// Removes a piece from all relevant bitboards, the mailbox, and the Zobrist hash.
// Does NOT update material score — use remove_piece_from_board for that.
void Board::remove_piece(eSquare square, ePiece piece)
{
	assert(GetPiece(square) == piece);

	if (!clear_bitboard_square(piece, square))
		test_bitboards();

	clear_bitboard_square(bitboard_index(ALL_FROM_COLOR, PieceHelper::Color(piece)), square);
	clear_bitboard_square(ALL_PIECES, square);

	clear_square(square);
	zobrist_hash_ ^= zobrist::piece_keys[piece][square];

	assert(test_bitboards());
}

// Sets up the board from a collection of (piece, square) pairs.
// Clears the board first; does not set castling rights or en-passant (use SetupFromFEN).
void Board::setup_board(const PiecePlacements& pieces)
{
	clear_board();

	for (const auto& [piece, square] : pieces)
		add_piece_to_board(piece, square);

	spdlog::default_logger()->debug("Custom board set up");
}

// The one rule so far: the side not to move may not be in check, since reaching such a position would
// have required leaving a king en prise. Kings on adjacent squares fail it too, because AttackersTo
// includes king attacks. Any further rule belongs here, and only needs the scratch board below.
bool Board::position_is_legal(const PiecePlacements& pieces, eColor side_to_move)
{
	// A scratch board, because attack generation needs a populated one and the caller's board may not
	// be modified until the position is known to be legal. Placement and side to move are all the
	// query reads; castling rights and en-passant cannot make a king attacked.
	Board probe;
	probe.setup_board(pieces);
	probe.side_to_move_ = side_to_move;

	return !probe.WaitingSideInCheck();
}

bool Board::SetupFromFEN(const std::string& fen) { return setup_from_fen_impl(fen, nullptr); }

bool Board::SetupFromFEN(const std::string& fen, std::vector<std::string>& repairs)
{
	repairs.clear();
	return setup_from_fen_impl(fen, &repairs);
}

bool Board::setup_from_fen_impl(const std::string& fen, std::vector<std::string>* repairs)
{
	// Nothing below this point runs on a parse error, so the board keeps its previous contents.
	auto parsed = FENParser::ParseFEN(fen);
	if (!parsed) {
		spdlog::default_logger()->error("FEN parse error: {}", parsed.error());
		return false;
	}
	auto& [state, pieces] = *parsed;

	// Checked before anything is applied, so a rejected FEN leaves this board as it was.
	if (!position_is_legal(pieces, state.sideToMove)) {
		spdlog::default_logger()->error("FEN describes an illegal position (the side not to move is in check): {}",
		                                fen);
		return false;
	}

	setup_board(pieces);

	side_to_move_ = state.sideToMove;
	state_.ep_square = state.epSquare;
	state_.castling_rights = state.castlingRights;
	state_.halfmove_clock = static_cast<uint16_t>(state.halfMoveClock);
	state_.fullmove_count = static_cast<uint16_t>(state.fullMoveCounter);
	state_.last_move.Clear();

	// Validate parsed metadata and adjust castling/EP if inconsistent with actual pieces
	FENParser::ValidatePositionAgainstFENMetadata(*this, state, repairs);

	state_.ep_square = state.epSquare;
	state_.castling_rights = state.castlingRights;

	// Seed the repetition history with the position itself. Otherwise only moves add to it, so
	// without this a board set up from a FEN carries an empty history: a line returning to its own starting position is invisible, and a game-level
	// three-fold whose first occurrence is the start position needs a fourth to be claimed.
	push_position();
	CommitPosition();

	spdlog::default_logger()->debug("Board set up from FEN: {}", fen);
	return true;
}

std::string Board::ExtractFEN() const
{
	std::string fen;

	// 1. Piece placement (rank 8 → rank 1)
	for (int rank = 0; rank < 8; ++rank) {
		int emptyCount = 0;

		for (int file = 0; file < 8; ++file) {
			const eSquare square = static_cast<eSquare>((rank << 3) + file);
			const ePiece piece = GetPiece(square);

			if (piece == ePiece::NO_PIECE) {
				emptyCount++;
			} else {
				if (emptyCount > 0) {
					fen += std::to_string(emptyCount);
					emptyCount = 0;
				}
				fen += g_cPieceNames[piece];
			}
		}

		if (emptyCount > 0)
			fen += std::to_string(emptyCount);

		if (rank < 7)
			fen += '/';
	}

	// 2. Active color
	fen += ' ';
	fen += (side_to_move_ == WHITE) ? 'w' : 'b';

	// 3. Castling availability
	fen += ' ';
	if (state_.castling_rights == CastlingRights::NONE) {
		fen += '-';
	} else {
		if (state_.castling_rights & CastlingRights::WHITE_KINGSIDE)
			fen += 'K';
		if (state_.castling_rights & CastlingRights::WHITE_QUEENSIDE)
			fen += 'Q';
		if (state_.castling_rights & CastlingRights::BLACK_KINGSIDE)
			fen += 'k';
		if (state_.castling_rights & CastlingRights::BLACK_QUEENSIDE)
			fen += 'q';
	}

	// 4. En passant target square
	fen += ' ';
	if (state_.ep_square == NO_SQUARE) {
		fen += '-';
	} else {
		const int file = File(state_.ep_square);
		const int rank = 7 - Rank(state_.ep_square);
		fen += static_cast<char>('a' + file);
		fen += static_cast<char>('1' + rank);
	}

	// 5. Halfmove clock
	fen += ' ';
	fen += std::to_string(state_.halfmove_clock);

	// 6. Fullmove number
	fen += ' ';
	fen += std::to_string(state_.fullmove_count);

	return fen;
}

void Board::SetDefaultBoard()
{
	clear_board();

	// Black pieces
	add_piece_to_board(ePiece::BLACK_ROOK, a8);
	add_piece_to_board(ePiece::BLACK_KNIGHT, b8);
	add_piece_to_board(ePiece::BLACK_BISHOP, c8);
	add_piece_to_board(ePiece::BLACK_QUEEN, d8);
	add_piece_to_board(ePiece::BLACK_KING, e8);
	add_piece_to_board(ePiece::BLACK_BISHOP, f8);
	add_piece_to_board(ePiece::BLACK_KNIGHT, g8);
	add_piece_to_board(ePiece::BLACK_ROOK, h8);

	for (int i = a7; i <= h7; i++)
		add_piece_to_board(ePiece::BLACK_PAWN, static_cast<eSquare>(i));

	// White pieces
	for (int i = a2; i <= h2; i++)
		add_piece_to_board(ePiece::WHITE_PAWN, static_cast<eSquare>(i));

	add_piece_to_board(ePiece::WHITE_ROOK, a1);
	add_piece_to_board(ePiece::WHITE_KNIGHT, b1);
	add_piece_to_board(ePiece::WHITE_BISHOP, c1);
	add_piece_to_board(ePiece::WHITE_QUEEN, d1);
	add_piece_to_board(ePiece::WHITE_KING, e1);
	add_piece_to_board(ePiece::WHITE_BISHOP, f1);
	add_piece_to_board(ePiece::WHITE_KNIGHT, g1);
	add_piece_to_board(ePiece::WHITE_ROOK, h1);

	spdlog::default_logger()->debug("Default board set up");
}

std::span<const BITBOARD> Board::GetBitBoards() const noexcept { return std::span(bitboards_); }

bool Board::DoMove(const Move& m)
{
	// Unmatched moves must fit the ply-history array; committed moves reset the search depth.
	assert(current_ply_ < MAX_PLY);

	// capturedPiece must be computed before IsValid (which uses it) and before any board changes.
	const auto capturedPiece = GetCapturedPiece(m);

	const ePiece movPiece = GetEffectiveMovPiece(m);
	assert(MoveHelper::IsValid(m, movPiece, capturedPiece));
	assert(GetCurrentColor() == PieceHelper::Color(movPiece));

	// Save state for UndoMove
	snapshot_state(capturedPiece);

	const eSquare from = m.from();
	const eSquare to = m.to();

	switch (MoveHelper::AsType(m)) {
	case MoveType::QUIET:
		assert(!PieceHelper::IsActual(capturedPiece));
		move_piece(movPiece, from, to);
		break;

	case MoveType::CAPTURE:
		assert(MoveHelper::IsCapture(m));
		remove_piece_from_board(capturedPiece, to);
		move_piece(movPiece, from, to);
		break;

	case MoveType::DOUBLE_PAWN_PUSH:
		assert(!PieceHelper::IsActual(capturedPiece));
		assert(MoveHelper::IsPawnMove(movPiece));
		move_piece(movPiece, from, to);
		break;

	case MoveType::EP_CAPTURE: {
		assert(MoveHelper::IsPawnMove(movPiece));
		assert(MoveHelper::IsCapture(m) && PieceHelper::IsPawn(capturedPiece));
		// Captured pawn sits one rank behind the destination square
		const eSquare epCapturedPawnSquare = SquareHelper::PreviousRow(to, side_to_move_);
		remove_piece_from_board(capturedPiece, epCapturedPawnSquare);
		move_piece(movPiece, from, to);
		break;
	}

	case MoveType::PROMOTION_KNIGHT:
	case MoveType::PROMOTION_BISHOP:
	case MoveType::PROMOTION_ROOK:
	case MoveType::PROMOTION_QUEEN:
	case MoveType::PROMOTION_KNIGHT_CAPTURE:
	case MoveType::PROMOTION_BISHOP_CAPTURE:
	case MoveType::PROMOTION_ROOK_CAPTURE:
	case MoveType::PROMOTION_QUEEN_CAPTURE:
		assert(!MoveHelper::IsPawnMove(movPiece)); // movPiece is the promoted piece type
		if (MoveHelper::IsCapture(m))
			remove_piece_from_board(capturedPiece, to);
		remove_piece_from_board(PieceHelper::AsPawn(movPiece), from); // remove the pawn
		add_piece_to_board(movPiece, to);                             // place promoted piece
		break;

	case MoveType::QUEEN_CASTLE:
		assert(from == e1 || from == e8);
		assert(PieceHelper::IsKing(GetPiece(from)));
		assert(PieceHelper::IsKing(movPiece));
		switch (to) {
		case c1: // Long castling — move rook from a1|a8 to d1|d8
		case c8:
			assert(PieceHelper::IsNoPiece(GetPiece(from - 1)));
			assert(PieceHelper::IsNoPiece(GetPiece(from - 2)));
			assert(PieceHelper::IsNoPiece(GetPiece(from - 3)));
			assert(PieceHelper::IsOfPiece(GetPiece(from - 4), PieceHelper::AsPiece(ROOK, side_to_move_)));
			move_piece(PieceHelper::AsPiece(ROOK, side_to_move_), SquareHelper::Calc(to, -2),
			           SquareHelper::Calc(to, +1));
			break;
		default:
			assert(!"Invalid castling 'to' square");
			break;
		}
		move_piece(movPiece, from, to); // move the king
		break;

	case MoveType::KING_CASTLE:
		assert(from == e1 || from == e8);
		assert(PieceHelper::IsKing(GetPiece(from)));
		assert(PieceHelper::IsKing(movPiece));
		switch (to) {
		case g1: // Short castling — move rook from h1|h8 to f1|f8
		case g8:
			assert(PieceHelper::IsNoPiece(GetPiece(from + 1)));
			assert(PieceHelper::IsNoPiece(GetPiece(from + 2)));
			assert(PieceHelper::IsOfPiece(GetPiece(from + 3), PieceHelper::AsPiece(ROOK, side_to_move_)));
			move_piece(PieceHelper::AsPiece(ROOK, side_to_move_), SquareHelper::Calc(to, +1),
			           SquareHelper::Calc(to, -1));
			break;
		default:
			assert(!"Invalid castling 'to' square");
			break;
		}
		move_piece(movPiece, from, to); // move the king
		break;

	default:
		assert(!"Unsupported move type");
		break;
	}

	// Update castling rights
	const uint8_t oldCastlingRights = state_.castling_rights;

	if (PieceHelper::IsKing(movPiece)) {
		if (side_to_move_ == eColor::WHITE)
			state_.castling_rights &= ~CastlingRights::WHITE_BOTH;
		else
			state_.castling_rights &= ~CastlingRights::BLACK_BOTH;
	}

	if (PieceHelper::IsOfType(movPiece, ROOK)) {
		if (from == a1)
			state_.castling_rights &= ~CastlingRights::WHITE_QUEENSIDE;
		else if (from == h1)
			state_.castling_rights &= ~CastlingRights::WHITE_KINGSIDE;
		else if (from == a8)
			state_.castling_rights &= ~CastlingRights::BLACK_QUEENSIDE;
		else if (from == h8)
			state_.castling_rights &= ~CastlingRights::BLACK_KINGSIDE;
	}

	// Capturing a rook on its starting square also revokes castling rights
	if (to == a1)
		state_.castling_rights &= ~CastlingRights::WHITE_QUEENSIDE;
	else if (to == h1)
		state_.castling_rights &= ~CastlingRights::WHITE_KINGSIDE;
	else if (to == a8)
		state_.castling_rights &= ~CastlingRights::BLACK_QUEENSIDE;
	else if (to == h8)
		state_.castling_rights &= ~CastlingRights::BLACK_KINGSIDE;

	if (oldCastlingRights != state_.castling_rights)
		update_zobrist_castling(oldCastlingRights, state_.castling_rights);

	// Update en-passant square
	const eSquare oldEpSquare = state_.ep_square;
	state_.ep_square = MoveHelper::GetEnPassantSquare(m, movPiece);
	if (oldEpSquare != state_.ep_square)
		update_zobrist_ep(oldEpSquare, state_.ep_square);

	// The move that produced the position the board now holds. Move ordering is its only
	// consumer: MoveSorter front-loads recaptures on the square the opponent just moved to,
	// so a searcher needs "what was played to get here" at every ply, and the board is the
	// only object that knows it for a position it has actually reached. It travels with the
	// rest of the ply's PositionState, so the rollback below and UndoMove both restore the
	// preceding move without any handling of their own.
	state_.last_move = m;

	update_threefold_rep(m, movPiece);

	if (side_to_move_ == eColor::BLACK) {
		assert(state_.fullmove_count < UINT16_MAX); // a game this long is a bug, not an input
		state_.fullmove_count++;
	}

	current_ply_++;

	// Every hash update is applied and only the side flip remains, so this is the child's exact key.
	// The fallback prefetch: the search loops already issued one from PrefetchChild() before this
	// call, so on their path this re-requests a line in flight. It still covers en-passant captures,
	// where KeyAfter() is wrong, and every DoMove outside those loops. A move the legality check
	// rejects wastes one prefetch.
	const uint64_t child_key = zobrist_hash_ ^ zobrist::side_key;
	StratPrefetch(prefetch_target_.bucket_for(child_key));

	// Roll back if the move leaves our own king in check
	if (InCheck()) {
		change_player();
		push_position();
		UndoMove(m);
		return false;
	}

	change_player();
	assert(zobrist_hash_ == child_key && "a hash update after the prefetch makes it fetch the wrong bucket");
	push_position();
	return true;
}

void Board::CommitPosition()
{
	current_ply_ = 0;

	// The rules tell two positions apart by an en-passant square only if the capture is legal, but
	// every double push sets one. Left in the history key, it hides this position's first occurrence
	// from is_repetition(). Only the entry is corrected, to the key the position has when it comes back:
	// a push has hashed the square, a FEN has not but the next move will, so the XOR suits both.
	// zobrist_hash_ stays the TT key. A double push inside the search keeps its entry as pushed, which
	// saves this test on every such node.
	if (state_.ep_square != NO_SQUARE && !has_legal_en_passant())
		position_history_.back() = zobrist_hash_ ^ zobrist::ep_keys[state_.ep_square];
}

bool Board::has_legal_en_passant()
{
	MoveList moves;
	MoveGenerator::ComputeCaptures(*this, moves);
	return std::any_of(moves.begin(), moves.end(),
	                   [this](const Move& move) { return MoveHelper::IsEnPassant(move) && IsLegalMove(move); });
}

// Mirror of DoMove(). Assumes the current player is the one who did NOT make the move.
void Board::UndoMove(const Move& m)
{
	current_ply_--;

	// The moving piece is currently on m.to() (placed there by DoMove); read before any state changes.
	const ePiece movingPiece = GetPiece(m.to());
	// capturedPiece is needed for IsValid and for restoring the board; read from history now.
	const auto capturedPiece = state_history_[current_ply_].captured_piece;
	assert(MoveHelper::IsValid(m, movingPiece, capturedPiece));
	assert(GetCurrentColor() != PieceHelper::Color(movingPiece));

	// Restore saved state
	last_irreversible_ply_ = state_history_[current_ply_].last_irreversible_ply;
	restore_state();
	const auto from = m.from();
	const auto to = m.to();

	side_to_move_ = (side_to_move_ == eColor::WHITE) ? eColor::BLACK : eColor::WHITE;

	pop_position();

	switch (MoveHelper::AsType(m)) {
	case MoveType::QUIET:
		assert(!PieceHelper::IsActual(capturedPiece));
		move_piece(movingPiece, to, from);
		break;

	case MoveType::CAPTURE:
		assert(MoveHelper::IsCapture(m));
		move_piece(movingPiece, to, from);
		add_piece_to_board(capturedPiece, to);
		break;

	case MoveType::DOUBLE_PAWN_PUSH:
		assert(side_to_move_ == PieceHelper::Color(movingPiece));
		assert(!PieceHelper::IsActual(capturedPiece));
		assert(MoveHelper::IsPawnMove(movingPiece));
		move_piece(movingPiece, to, from);
		break;

	case MoveType::EP_CAPTURE:
		assert(MoveHelper::IsPawnMove(movingPiece));
		assert(MoveHelper::IsCapture(m) && PieceHelper::IsPawn(capturedPiece));
		move_piece(movingPiece, to, from);
		// Restore captured pawn on the square it was taken from (behind the destination)
		add_piece_to_board(capturedPiece, SquareHelper::PreviousRow(to, side_to_move_));
		break;

	case MoveType::PROMOTION_KNIGHT:
	case MoveType::PROMOTION_BISHOP:
	case MoveType::PROMOTION_ROOK:
	case MoveType::PROMOTION_QUEEN:
	case MoveType::PROMOTION_KNIGHT_CAPTURE:
	case MoveType::PROMOTION_BISHOP_CAPTURE:
	case MoveType::PROMOTION_ROOK_CAPTURE:
	case MoveType::PROMOTION_QUEEN_CAPTURE:
		assert(!MoveHelper::IsPawnMove(movingPiece));
		remove_piece_from_board(movingPiece, to); // remove promoted piece
		if (MoveHelper::IsCapture(m)) {
			assert(PieceHelper::IsActual(capturedPiece));
			add_piece_to_board(capturedPiece, to); // restore captured piece
		}
		add_piece_to_board(PieceHelper::AsPawn(movingPiece), from); // restore pawn
		break;

	case MoveType::QUEEN_CASTLE:
		assert(from == e1 || from == e8);
		assert(PieceHelper::IsKing(GetPiece(to)));
		assert(PieceHelper::IsKing(movingPiece));
		switch (to) {
		case c1: // Move rook back from d1|d8 to a1|a8
		case c8:
			assert(PieceHelper::IsNoPiece(GetPiece(from)));
			assert(PieceHelper::IsNoPiece(GetPiece(to - 1)));
			assert(PieceHelper::IsNoPiece(GetPiece(to - 2)));
			move_piece(PieceHelper::AsPiece(ROOK, side_to_move_), SquareHelper::Calc(to, +1),
			           SquareHelper::Calc(to, -2));
			break;
		default:
			assert(!"Invalid castling 'to' square");
			break;
		}
		move_piece(movingPiece, to, from); // restore king
		break;

	case MoveType::KING_CASTLE:
		assert(from == e1 || from == e8);
		assert(PieceHelper::IsKing(GetPiece(to)));
		assert(PieceHelper::IsKing(movingPiece));
		switch (to) {
		case g1: // Move rook back from f1|f8 to h1|h8
		case g8:
			assert(PieceHelper::IsNoPiece(GetPiece(from)));
			assert(PieceHelper::IsNoPiece(GetPiece(to + 1)));
			move_piece(PieceHelper::AsPiece(ROOK, side_to_move_), SquareHelper::Calc(to, -1),
			           SquareHelper::Calc(to, +1));
			break;
		default:
			assert(!"Invalid castling 'to' square");
			break;
		}
		move_piece(movingPiece, to, from); // restore king
		break;

	default:
		assert(!"Unsupported move type");
	}

	// Restore hash last: move_piece/add_piece_to_board/remove_piece_from_board all XOR into
	// zobrist_hash_ as a side-effect, so overwrite with the pre-move snapshot to get the
	// correct hash back.
	zobrist_hash_ = state_history_[current_ply_].zobrist_hash;
}

// Returns the effective moving piece for a move that has NOT yet been applied.
// For non-promotion moves: the piece currently on m.from() (mailbox lookup).
// For promotion moves: the promoted piece derived from MoveType flags and pawn color.
ePiece Board::GetEffectiveMovPiece(const Move& m) const noexcept
{
	const ePiece onBoard = GetPiece(m.from());
	if (!MoveHelper::IsPromote(m))
		return onBoard;
	const eColor color = PieceHelper::Color(onBoard);
	switch (static_cast<MoveType>(m.flags())) {
	case MoveType::PROMOTION_QUEEN:
	case MoveType::PROMOTION_QUEEN_CAPTURE:
		return PieceHelper::AsPiece(QUEEN, color);
	case MoveType::PROMOTION_ROOK:
	case MoveType::PROMOTION_ROOK_CAPTURE:
		return PieceHelper::AsPiece(ROOK, color);
	case MoveType::PROMOTION_BISHOP:
	case MoveType::PROMOTION_BISHOP_CAPTURE:
		return PieceHelper::AsPiece(BISHOP, color);
	case MoveType::PROMOTION_KNIGHT:
	case MoveType::PROMOTION_KNIGHT_CAPTURE:
		return PieceHelper::AsPiece(KNIGHT, color);
	default:
		return onBoard;
	}
}

// True if any piece of the other colour attacks `color`'s king. Asks only about the king's square
// rather than building the attacker's whole attack board — this runs on every DoMove. En passant
// cannot matter: the en-passant square is empty, so no king stands on it.
bool Board::king_attacked(eColor color) const noexcept
{
	const BITBOARD king = bitboards_[bitboard_index(KING, color)];
	if (king == 0)
		return false;
	const eColor attacker = (color == WHITE ? BLACK : WHITE);
	const BITBOARD attackers =
	    MoveGenerator::AttackersTo(bitboards_.data(), GetFirstPiece(king), bitboards_[ALL_PIECES]);
	return Bits::isAnyBitSet(attackers, bitboards_[ALL_FROM_COLOR + static_cast<int>(attacker)]);
}

// Returns true if the king of the side to move is under attack.
bool Board::InCheck() const noexcept { return king_attacked(side_to_move_); }

bool Board::IsCheckmated()
{
	if (!InCheck())
		return false;
	MoveList moves;
	MoveGenerator::ComputeLegalMoves(*this, moves);
	return std::none_of(moves.begin(), moves.end(), [this](const Move& move) { return IsLegalMove(move); });
}

// Returns true if the king of the side NOT to move is under attack — the mirror of InCheck(), and
// an illegal position rather than a legal one. Kings on adjacent squares are covered too, since
// AttackersTo includes king attacks.
bool Board::WaitingSideInCheck() const noexcept { return king_attacked(side_to_move_ == WHITE ? BLACK : WHITE); }

// Adds a piece and maintains material score.
void Board::add_piece_to_board(ePiece piece, eSquare sq)
{
	add_piece(sq, piece);
	material_score_[PieceHelper::Color(piece)] += PieceHelper::Value(piece);
}

// Removes a piece and maintains material score.
void Board::remove_piece_from_board(ePiece piece, eSquare sq)
{
	remove_piece(sq, piece);
	material_score_[PieceHelper::Color(piece)] -= PieceHelper::Value(piece);
}

// Moves a piece without updating material score (for quiet moves, castling rook moves).
void Board::move_piece(ePiece piece, eSquare from, eSquare to)
{
	remove_piece(from, piece);
	add_piece(to, piece);
}

// ============================================================================
// Utility methods
// ============================================================================

// Marks a move as irreversible (pawn move or capture) and updates the fifty-move counter.
// mov_piece is the promoted piece for a promotion, so the explicit flag carries the pawn move.
void Board::update_threefold_rep(const Move& m, ePiece mov_piece)
{
	if (MoveHelper::IsPawnMove(mov_piece) || MoveHelper::IsCapture(m) || MoveHelper::IsPromote(m)) {
		last_irreversible_ply_ = position_history_.size();
		state_.halfmove_clock = 0;
	} else {
		assert(state_.halfmove_clock < UINT16_MAX); // a game this long is a bug, not an input
		state_.halfmove_clock++;
	}
}

// Verifies that bitboards_[ALL_PIECES] equals the OR of all individual piece bitboards.
// On failure, emits a detailed diagnostic via the default spdlog logger (error level).
bool Board::test_bitboards() const
{
	BITBOARD bbOR = 0;

	for (auto i = 0; i < ALL_PIECETYPES; i++)
		bbOR |= bitboards_.at(i);

	if (bbOR != bitboards_.at(ALL_PIECES)) {
		std::ostringstream oss;
		oss << "Individual boards OR'd together:\n";
		BitBoardHelper::print_bitboard(oss, bbOR);
		print_all_bitboards(bitboards_, oss);
		spdlog::default_logger()->error("Bitboard corruption detected:\n{}", oss.str());
		return false;
	}
	return true;
}

void Board::print_all_bitboards(const TBitboards& boards, std::ostream& stream) const
{
	stream << *this;

	stream << "ALL_BLACK_PIECES\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::ALL_BLACK_PIECES));
	stream << "ALL_WHITE_PIECES\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::ALL_WHITE_PIECES));
	stream << "ALL_PIECES\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ALL_PIECES));
	stream << "WHITE_KING\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::WHITE_KING));
	stream << "BLACK_KING\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::BLACK_KING));
	stream << "WHITE_PAWN\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::WHITE_PAWN));
	stream << "BLACK_PAWN\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::BLACK_PAWN));
	stream << "WHITE_BISHOP\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::WHITE_BISHOP));
	stream << "BLACK_BISHOP\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::BLACK_BISHOP));
	stream << "WHITE_QUEEN\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::WHITE_QUEEN));
	stream << "BLACK_QUEEN\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::BLACK_QUEEN));
	stream << "WHITE_ROOK\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::WHITE_ROOK));
	stream << "BLACK_ROOK\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::BLACK_ROOK));
	stream << "WHITE_KNIGHT\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::WHITE_KNIGHT));
	stream << "BLACK_KNIGHT\n";
	BitBoardHelper::print_bitboard(stream, boards.at(ePiece::BLACK_KNIGHT));
}

// Prints the board to the stream as an 8x8 ASCII grid.
std::ostream& operator<<(std::ostream& os, const Board& board)
{
	constexpr std::size_t numRanks = 8;
	constexpr std::size_t numFiles = 8;

	for (unsigned int rank = 0; rank < numRanks; ++rank) {
		os << numRanks - rank << " ";

		for (unsigned int file = 0; file < numFiles; ++file) {
			const std::size_t piece = board.GetPiece(static_cast<eSquare>((rank << 3) + file));
			os << " " << g_cPieceNames[piece == NO_PIECE ? ALL_PIECETYPES : piece];
		}
		os << '\n';
	}

	os << "\n   A B C D E F G H\n\n";
	return os;
}

// Returns true if the current position is a repetition draw.
//
// Twofold repetition (position seen once before) counts as a draw when both
// occurrences are within the current search tree. Threefold repetition always
// counts as a draw regardless. Only same-side-to-move positions are compared
// (stepping by 2). Search stops at the last irreversible move.
bool Board::is_repetition(int ply) const
{
	int repetitions = 0;

	const size_t history_size = position_history_.size();
	if (history_size < 4)
		return false;

	for (size_t i = history_size - 3; i >= last_irreversible_ply_ && i < history_size; i -= 2) {
		if (position_history_[i] == zobrist_hash_) {
			repetitions++;

			// Entry at index i is from the current search iff i >= history at root.
			// The root position itself sits one index below that, and a line returning
			// to it is a repetition the side to move can force, so it counts too.
			const bool both_in_search = (ply > 0) && (i + 1 >= history_size - static_cast<size_t>(ply));

			if (both_in_search || repetitions >= 2)
				return true;
		}
	}

	return false;
}

bool Board::has_repeated_since_irreversible() const noexcept
{
	for (size_t later = last_irreversible_ply_ + 4; later < position_history_.size(); ++later)
		for (size_t i = last_irreversible_ply_ + (later - last_irreversible_ply_) % 2; i < later; i += 2)
			if (position_history_[i] == position_history_[later])
				return true;
	return false;
}

void Board::push_position() { position_history_.push_back(zobrist_hash_); }

void Board::pop_position()
{
	if (!position_history_.empty())
		position_history_.pop_back();
}

void Board::reset_repetition_history()
{
	position_history_.clear();
	last_irreversible_ply_ = 0;
}

void Board::update_zobrist_castling(uint8_t old_rights, uint8_t new_rights) noexcept
{
	zobrist_hash_ ^= zobrist::castling_keys[old_rights];
	zobrist_hash_ ^= zobrist::castling_keys[new_rights];
}

void Board::update_zobrist_ep(eSquare old_ep, eSquare new_ep) noexcept
{
	if (old_ep != NO_SQUARE)
		zobrist_hash_ ^= zobrist::ep_keys[old_ep];
	if (new_ep != NO_SQUARE)
		zobrist_hash_ ^= zobrist::ep_keys[new_ep];
}

void Board::update_zobrist_side() noexcept { zobrist_hash_ ^= zobrist::side_key; }

// Make a null-move: advance side-to-move without changing pieces. This mirrors
// the DoMove/UndoMove save/restore behaviour so search code can treat the
// position stack uniformly.
void Board::DoNullMove()
{
	// Unmatched moves must fit the ply-history array; committed moves reset the search depth.
	assert(current_ply_ < MAX_PLY);

	snapshot_state(ePiece::NO_PIECE);

	// A null move forfeits any pending en-passant right so it cannot survive
	// an extra ply inside the null-move subtree.
	if (state_.ep_square != NO_SQUARE) {
		update_zobrist_ep(state_.ep_square, NO_SQUARE);
		state_.ep_square = NO_SQUARE;
	}

	if (side_to_move_ == eColor::BLACK) {
		assert(state_.fullmove_count < UINT16_MAX); // a game this long is a bug, not an input
		state_.fullmove_count++;
	}

	current_ply_++;

	// The child's exact key, as in DoMove: the en-passant key is gone and only the side flip remains.
	const uint64_t child_key = zobrist_hash_ ^ zobrist::side_key;
	StratPrefetch(prefetch_target_.bucket_for(child_key));

	change_player();
	assert(zobrist_hash_ == child_key && "a hash update after the prefetch makes it fetch the wrong bucket");
	push_position();
}

void Board::UndoNullMove()
{
	// Mirror of UndoMove's ply handling.
	current_ply_--;

	last_irreversible_ply_ = state_history_[current_ply_].last_irreversible_ply;
	restore_state();

	side_to_move_ = (side_to_move_ == eColor::WHITE) ? eColor::BLACK : eColor::WHITE;

	pop_position();

	zobrist_hash_ = state_history_[current_ply_].zobrist_hash;
}
