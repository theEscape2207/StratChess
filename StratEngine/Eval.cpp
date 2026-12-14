// This is an independent project of an individual developer. Dear PVS-Studio, please check it.

// PVS-Studio Static Code Analyzer for C, C++ and C#: http://www.viva64.com
#include "Common.h"
#include "Eval.h"

#include "Board.h"
#include "Magic.h" // RookAttacks/BishopAttacks, for ComputePieceAggregates
#include "PawnCache.h"

// Square 0 is a8, a LIGHT square, and bit 0 of this mask is clear -- so the mask
// holds the DARK squares. The wrong-coloured-bishop fortress asks which colour a
// specific square is, so a mislabelled constant would put it in the wrong corner.
static constexpr BITBOARD DARK_SQUARES = 0x55AA55AA55AA55AAULL;

/////////////////////////////////////////////////////////
//
// Class Evaluator implementation
//

// eval_pawns — doubled, isolated, passed and backwards pawns for one color.
//
// The passer bonus is the only tapered part: it is worth more as the endgame
// approaches, so this function returns unequal mg/eg endpoints. Everything else
// here is phase-neutral.
//
// Split in two so PawnCache can store the first half under a pawn-only tag: the
// structure pass reads nothing but pawns, and the blockade replay is the one part
// that reads a non-pawn bitboard.
ScorePair Evaluator::eval_pawns(const EvalContext& ctx, eColor color) noexcept
{
	const eColor enemy = (color == WHITE) ? BLACK : WHITE;
	return ApplyBlockade(eval_pawn_structure(ctx, color), ctx.occupied[enemy], color);
}

// ApplyBlockade — a passer whose stop square holds an enemy piece is scored at
// PASSED_PAWN_BLOCKADED_SCALE of its bonus. The structure pass scored every passer
// unblocked, so this adds, per blocked passer, the exact difference between its two
// PasserBonus() values. eval_pawns sums per-passer integer divisions, so replacing
// one passer's addend this way is bit-identical, not an approximation.
//
// The stop square only ever holds an enemy PIECE: an enemy pawn there would have
// failed the passed test, since the stop square is inside the forward span.
ScorePair Evaluator::ApplyBlockade(const PawnStructure& s, BITBOARD enemy_occupied, eColor color) noexcept
{
	// A pawn whose stop square is occupied: White's stop is one row lower in index.
	BITBOARD blocked = s.passers & ((color == WHITE) ? (enemy_occupied << ONE_ROW) : (enemy_occupied >> ONE_ROW));
	int passedMg = s.passed_mg;
	int passedEg = s.passed_eg;
	while (blocked) {
		const eSquare square = Board::GetFirstPiece(blocked);
		const int scale = PASSED_PAWN_RANK_SCALE[RelativeRank(square, color) - 1];
		const ScorePair unblocked = PasserBonus(scale, false);
		const ScorePair blockaded = PasserBonus(scale, true);
		passedMg += blockaded.mg - unblocked.mg;
		passedEg += blockaded.eg - unblocked.eg;
		blocked = Bits::clearLsb(blocked);
	}

	// Doubled, isolated and backwards pawn structure matters equally throughout,
	// so those go to both endpoints unchanged; only the passer bonus differs
	// between them.
	return ScorePair{s.score + passedMg, s.score + passedEg};
}

// eval_pawn_structure — eval_pawns without the blockade: a function of the two pawn
// bitboards alone (pawn_attacks is derived from them). Loops that color's own pawn
// bitboard directly.
PawnStructure Evaluator::eval_pawn_structure(const EvalContext& ctx, eColor color) noexcept
{
	// Doubled, isolated and backwards are phase-neutral and accumulate in
	// out.score; the passer bonus is the one term that tapers, so it is kept in
	// its own pair of accumulators.
	PawnStructure out{};
	const BITBOARD ownPawns = ctx.pawns[color];
	const eColor enemy = (color == WHITE) ? BLACK : WHITE;
	const BITBOARD enemyPawns = ctx.pawns[enemy];

	auto remaining = ownPawns;
	while (remaining) {
		const eSquare square = Board::GetFirstPiece(remaining);
		const int file = File(square);
		const int row = static_cast<int>(Rank(square)); // 0 = rank 8, 7 = rank 1
		// Own file plus both adjacent files, ahead of this pawn only.
		const BITBOARD forwardSpan = (color == WHITE) ? g_bbPassedMaskWhite[square] : g_bbPassedMaskBlack[square];

		// Doubled: a friendly pawn ahead on the same file. Only the rear pawn of the
		// pair pays, so each extra pawn on a file costs one penalty.
		const BITBOARD ownFileAhead = (color == WHITE) ? g_bbFileUpMask[square] : g_bbFileDownMask[square];
		if (ownPawns & ownFileAhead)
			out.score -= DOUBLED_PAWN_PENALTY;

		// Isolated: no friendly pawn on either adjacent file.
		if ((file == eFileNames::LEFT_FILE || !(ownPawns & g_bbFileMask[file - 1])) &&
		    (file == eFileNames::RIGHT_FILE || !(ownPawns & g_bbFileMask[file + 1])))
			out.score -= ISOLATED_PAWN_PENALTY;

		// Passed: no enemy pawn anywhere in the three-file span ahead, so nothing
		// can block it or capture it on its way to promotion. Scaled by how far it
		// has advanced and tapered toward the endgame, where a passer is worth
		// most.
		//
		// A friendly pawn of its own on the same file ahead disqualifies it too:
		// the rear pawn of a doubled pair can never advance past its own partner,
		// so paying it a full passer bonus would score a pawn that is going nowhere.
		// Only the front pawn of such a pair is passed.
		//
		// Scored unblocked here; a blockaded passer is ApplyBlockade's business.
		if (!(enemyPawns & forwardSpan) && !(ownPawns & ownFileAhead)) {
			const int advanced = (color == WHITE) ? (7 - row) : row;
			const ScorePair bonus = PasserBonus(PASSED_PAWN_RANK_SCALE[advanced], false);
			out.passed_mg += bonus.mg;
			out.passed_eg += bonus.eg;
			out.passers |= UNIT << square;
		}

		// Backwards: BOTH clauses required, per the definition on
		// BACKWARDS_PAWN_PENALTY.
		//
		// (a) every friendly pawn on an adjacent file is strictly AHEAD of this
		//     one, so none can ever come back to defend it. Intersecting the
		//     adjacent files with the complement of the forward span leaves exactly
		//     the adjacent-file squares level with or behind this pawn -- one
		//     friendly pawn there and the pawn is not backwards.
		const BITBOARD adjacentFiles = ((file == eFileNames::LEFT_FILE) ? 0ULL : g_bbFileMask[file - 1]) |
		                               ((file == eFileNames::RIGHT_FILE) ? 0ULL : g_bbFileMask[file + 1]);

		if (!(ownPawns & adjacentFiles & ~forwardSpan)) {
			// (b) the stop square is covered by an enemy pawn and not by a friendly
			//     one, so the pawn cannot advance out of trouble either.
			//
			// The "not by a friendly one" half cannot currently fire: a friendly
			// pawn covering the stop square would have to stand on an adjacent file
			// LEVEL with this pawn, which clause (a) has already ruled out. It is
			// kept because it is half of the stated definition and would start
			// mattering the moment clause (a) were relaxed to "strictly behind" --
			// but a tuner should not try to fit a condition that never fires today.
			//
			// The stop square is the one directly ahead. Off-board only for a pawn on
			// the promotion rank, which cannot occur in a legal position.
			const int squareIndex = static_cast<int>(square);
			const int stopIndex = (color == WHITE) ? (squareIndex - ONE_ROW) : (squareIndex + ONE_ROW);
			const BITBOARD stopSquare = (stopIndex >= 0 && stopIndex < ALL_SQUARES) ? (UNIT << stopIndex) : 0ULL;
			if ((ctx.pawn_attacks[enemy] & stopSquare) && !(ctx.pawn_attacks[color] & stopSquare))
				out.score -= BACKWARDS_PAWN_PENALTY;
		}

		remaining = Bits::clearLsb(remaining);
	}

	return out;
}

// eval_rooks — 7th-rank, half-open/open-file and connected-rook bonuses for
// one color's rooks.
//
// "Open" means no PAWNS of either colour on the file — not "no enemy pieces at
// all". An enemy piece sharing the file is usually a target for the rook, not a
// reason to demote the bonus.
//
// Note the two file tests use different scopes: the own-pawn test is
// FORWARD-ONLY (g_bbFileUpMask/g_bbFileDownMask), the enemy-pawn test is
// WHOLE-FILE (g_bbFileMask). So an own pawn behind the rook still leaves the
// file open, while an enemy pawn behind it does not. That asymmetry is
// inherited, not principled; widening the own-pawn test changes the
// evaluation and needs measuring like any other strength change.
//
// Connected rooks: same rank or file with nothing between, per connected pair.
ScorePair Evaluator::eval_rooks(const EvalContext& ctx, eColor color) noexcept
{
	int score = 0;         // phase-independent: open/half-open file bonuses
	int seventhRankEg = 0; // endgame-only contribution
	// Counted in BuildContext's one attack pass, where the rook's attack set is
	// generated for mobility anyway. Tapered separately -- see the return below.
	const int connectedPairs = ctx.attacks.connected_rook_pairs[color];
	const ePiece rookPiece = (color == WHITE) ? ePiece::WHITE_ROOK : ePiece::BLACK_ROOK;
	const int seventhRank = (color == WHITE) ? WHITE_7TH_ROW : BLACK_7TH_ROW;
	const BITBOARD ownPawns = ctx.pawns[color];
	const BITBOARD enemyPawns = ctx.pawns[(color == WHITE) ? BLACK : WHITE];

	auto remaining = ctx.boards[rookPiece];
	while (remaining) {
		const eSquare square = Board::GetFirstPiece(remaining);
		const int rank = Rank(square);
		const int file = File(square);

		// Rook on the 7th rank: 0 at the mg endpoint and ROOK_ON_7TH_BONUS at eg.
		// Whether a 7th-rank rook really deserves to be endgame-only is dubious
		// chess — it is often strongest in the middlegame against pawns still on
		// their starting squares — but re-weighting it is a tuning decision,
		// deliberately not made here.
		if (rank == seventhRank)
			seventhRankEg += ROOK_ON_7TH_BONUS;

		// Half-open and open files.
		const BITBOARD ownForwardMask = (color == WHITE) ? g_bbFileUpMask[square] : g_bbFileDownMask[square];
		if (!(ownPawns & ownForwardMask)) {
			score += HALF_OPEN_FILE;

			if (!(g_bbFileMask[file] & enemyPawns))
				score += OPEN_FILE - HALF_OPEN_FILE;
		}

		remaining = Bits::clearLsb(remaining);
	}

	return ScorePair{score + connectedPairs * CONNECTED_ROOKS_BONUS_MG,
	                 score + seventhRankEg + connectedPairs * CONNECTED_ROOKS_BONUS_EG};
}

// eval_bishops -- bishop pair bonus for one color.
//
// Requires bishops on OPPOSITE square colours rather than merely two bishops.
// The term exists because the pair covers both colours; two same-coloured
// bishops (reachable by underpromotion) do not, and a plain count would pay
// for them anyway. One mask and two tests, so correctness is free here.
ScorePair Evaluator::eval_bishops(const EvalContext& ctx, eColor color) noexcept
{
	const ePiece bishopPiece = (color == WHITE) ? ePiece::WHITE_BISHOP : ePiece::BLACK_BISHOP;
	const BITBOARD bishops = ctx.boards[bishopPiece];

	const bool hasDark = (bishops & DARK_SQUARES) != 0;
	const bool hasLight = (bishops & ~DARK_SQUARES) != 0;

	if (!(hasLight && hasDark))
		return ScorePair{};

	return ScorePair{BISHOP_PAIR_BONUS_MG, BISHOP_PAIR_BONUS_EG};
}

// eval_outposts -- knights and bishops on secure advanced squares.
//
// A minor scores when three things hold at once: it stands on relative rank 4-6,
// a friendly pawn defends the square it occupies, and no enemy pawn remains on an
// ADJACENT file ahead of it. Nothing else in the evaluator asks that question --
// the PST sees only piece type and square, and mobility prices the squares a
// piece can move TO while removing only what enemy pawns cover right now.
//
// The third test reuses the passed-pawn spans, which cover a square's own file
// plus both neighbours ahead of it, with the own file masked off: a same-file
// pawn can block the piece but can never attack it. The span is taken in the
// PIECE's forward direction, so for a white knight on d5 it selects black pawns
// on c6-c8 and e6-e8 -- exactly the pawns that can still step to c6 or e6 and
// attack d5. A black pawn on c5 or e4 is already past that chance and must not
// disqualify the outpost.
//
// This is a structural proxy, not a proof of permanent safety: it models a pawn
// advancing down its own file and nothing else, so it ignores blockers, pins,
// tempo, and captures that move a pawn onto another file. A blocked or pinned
// adjacent pawn still disqualifies; a pawn that could later capture onto an
// adjacent file does not. ctx.pawn_attacks is geometric for the same reason, so
// a pinned friendly pawn still counts as support.
ScorePair Evaluator::eval_outposts(const EvalContext& ctx, eColor color) noexcept
{
	const eColor enemy = (color == WHITE) ? BLACK : WHITE;
	const ePiece knightPiece = (color == WHITE) ? ePiece::WHITE_KNIGHT : ePiece::BLACK_KNIGHT;
	const ePiece bishopPiece = (color == WHITE) ? ePiece::WHITE_BISHOP : ePiece::BLACK_BISHOP;
	const BITBOARD knights = ctx.boards[knightPiece];
	const BITBOARD enemyPawns = ctx.pawns[enemy];

	// The support test is applied to the whole set before the scan, not once per
	// piece: on most positions that leaves nothing to iterate at all, and the
	// loop body never runs for a minor that could not have scored anyway.
	int score = 0;
	auto remaining = (knights | ctx.boards[bishopPiece]) & ctx.pawn_attacks[color];
	while (remaining) {
		const eSquare square = Board::GetFirstPiece(remaining);
		remaining = Bits::clearLsb(remaining);

		const BITBOARD forwardSpan = (color == WHITE) ? g_bbPassedMaskWhite[square] : g_bbPassedMaskBlack[square];
		if (enemyPawns & forwardSpan & ~g_bbFileMask[File(square)])
			continue;

		const int relativeRank = RelativeRank(square, color);
		score += (knights & (UNIT << square)) ? OUTPOST_KNIGHT[relativeRank] : OUTPOST_BISHOP[relativeRank];
	}

	// Phase-neutral by design -- see the weight tables in Eval.h.
	return ScorePair{score, score};
}

// eval_castling -- king-shelter proxy for one color.
//
// Derived from castling RIGHTS plus king placement, never from move history.
// Whether a side actually castled is not recoverable from a FEN, so a term
// that depended on it would make Evaluate() a function of how a position was
// reached rather than of the position -- two paths to one position would then
// disagree about its score while sharing a transposition-table entry, and
// a tuning corpus of FENs would score every position as never-castled.
//
// While a right remains the side has decided nothing, so the term is silent.
// Once both rights are gone, the king is either tucked away (bonus) or was
// dragged off its castling squares without ever getting there (penalty).
//
// Middlegame-only: the endgame king belongs in the centre and eval_pst's
// endgame table already pays for that, so a flat bonus would fight it.
ScorePair Evaluator::eval_castling(const EvalContext& ctx, eColor color) noexcept
{
	const uint8_t sideRights = (color == WHITE) ? CastlingRights::WHITE_BOTH : CastlingRights::BLACK_BOTH;

	if (ctx.castling_rights & sideRights)
		return ScorePair{}; // still flexible; nothing decided yet

	// Kingless board (default-constructed or failed-parse only) -- same guard as
	// eval_pst and eval_mopup.
	const eSquare kingSq = ctx.king_sq[color];
	if (kingSq == NO_SQUARE)
		return ScorePair{};

	const int homeRank = (color == WHITE) ? WHITE_BACK_ROW : BLACK_BACK_ROW;
	if (Rank(kingSq) != homeRank)
		return ScorePair{-CASTLING_LOST_PENALTY, 0};

	// Graded by file rather than by the exact castling destination square: a
	// castled king routinely steps to h1 or a1 afterwards, and the term should
	// not evaporate when it does. a1 is the queenside analogue of h1, not of b1 --
	// Kb1-a1 is standard in opposite-side-castling Sicilians.
	//
	// Three levels, not two. A binary test puts a full bonus-to-penalty cliff on
	// one quiet king step (g1->f1), and nothing smooths it: the middlegame king
	// PST is flat (defines.h), so this term is the only square-based signal for
	// the middlegame king. f is neither sheltered nor exposed, so it scores
	// zero and the worst single-step swing is halved.
	const int file = File(kingSq);
	if (file <= 2 || file >= 6) // a,b,c | g,h -- sheltered
		return ScorePair{CASTLING_DONE_BONUS, 0};
	if (file == 5) // f -- neutral
		return ScorePair{};
	return ScorePair{-CASTLING_LOST_PENALTY, 0}; // d,e -- central
}

// eval_pst — piece-square-table contribution for one color's pieces. Every
// non-king piece type gets its own bitboard loop, so GetPositionalScore is
// called with a statically-known piece and no mailbox lookup. The king is
// excluded from those loops: g_Eval_Bitboards[5] (middlegame) and [6]
// (endgame) are its mg and eg endpoints, blended by phase rather than
// selected, so it still receives exactly one PST contribution.
ScorePair Evaluator::eval_pst(const EvalContext& ctx, eColor color) noexcept
{
	int score = 0;

	// One bitboard loop per non-king piece type, each already knowing its
	// own ePiece value — the PST lookup needs nothing else.
	// clang-format off
	// Aligned in two columns so the white/black pairing is visible at a glance.
	static constexpr ePiece kNonKingPieces[5][NUM_COLORS] = {
		{ ePiece::WHITE_PAWN,   ePiece::BLACK_PAWN   },
		{ ePiece::WHITE_KNIGHT, ePiece::BLACK_KNIGHT },
		{ ePiece::WHITE_BISHOP, ePiece::BLACK_BISHOP },
		{ ePiece::WHITE_ROOK,   ePiece::BLACK_ROOK   },
		{ ePiece::WHITE_QUEEN,  ePiece::BLACK_QUEEN  },
	};
	// clang-format on

	for (const auto& piecePair : kNonKingPieces) {
		const ePiece piece = piecePair[color];

		auto remaining = ctx.boards[piece];
		while (remaining) {
			const eSquare square = Board::GetFirstPiece(remaining);
			score += GetPositionalScore(square, piece);
			remaining = Bits::clearLsb(remaining);
		}
	}

	// King PST: its own tapered pair, not the generic table above.
	//
	// A kingless board (default-constructed or failed-parse only — see
	// EvalContext::king_sq in Eval.h) contributes nothing, rather than indexing
	// g_Eval_Bitboards with an out-of-range square.
	//
	// The two tables are an (mg, eg) pair — g_Eval_Bitboards[5] is flat, so
	// middlegame king placement is left to the king-safety terms, and [6] wants
	// the king centralized — and they are blended rather than selected
	// discontinuously, which removes a cliff a single capture could cross.
	//
	// Suppressed entirely while this color is mopping up. Otherwise the endgame
	// king table charges the winner
	// 10 cp per step of centralization given up to walk toward the cornered
	// loser, against the 4 cp per step mop-up pays for closing in — so
	// approaching scored NEGATIVE overall, and mop-up only softened a
	// disincentive it was written to remove. Letting mop-up own king placement
	// outright restores the standard formulation, and decouples
	// MOPUP_CMD_WEIGHT from the endgame king PST slope — two numbers that
	// otherwise express one concept and would fight each other under tuning.
	int kingMg = 0;
	int kingEg = 0;
	const eSquare kingSq = ctx.king_sq[color];
	if (kingSq != NO_SQUARE && !ctx.mopup_active[color]) {
		const ePiece kingPiece = (color == WHITE) ? ePiece::WHITE_KING : ePiece::BLACK_KING;
		const int kingIdx = getEvalBoard(kingPiece, kingSq);
		kingMg = g_Eval_Bitboards[5][kingIdx];
		kingEg = g_Eval_Bitboards[6][kingIdx];
	}

	return ScorePair{score + kingMg, score + kingEg};
}

// eval_mobility -- how many squares this color's pieces can move to.
//
// PSEUDO-LEGAL, not legal: filtering for check-legality would need move
// generation per piece per node, and Evaluate() runs at quiescence frequency.
// Every strong engine counts pseudo-legal squares here; the difference is noise
// next to the term's weight.
//
// SAFE mobility: squares an enemy pawn covers are excluded, because a square a
// pawn guards is not one a knight can usefully occupy.
//
// Enemy-OCCUPIED squares are INCLUDED -- a piece that can capture is active, and
// this needs one mask rather than two. Both conventions exist in the literature;
// what matters is that every piece type uses the same one, which is why the mask
// is built once in ComputePieceAggregates rather than per type.
//
// The king is deliberately absent: king mobility is a king-safety signal, not a
// flat per-square bonus, and no term scores it.
//
// Counts are taken RELATIVE to a typical count per piece type (MOBILITY_BASE_*),
// so a cramped piece scores negative rather than merely small. An absolute count
// would be strictly positive and would only cancel while material is symmetric,
// making the term a piece-value adjustment across trades -- see the constants.
ScorePair Evaluator::eval_mobility(const EvalContext& ctx, eColor color) noexcept
{
	// The squares themselves are counted once per position in
	// ComputePieceAggregates; this applies the weights. Multiplying the
	// per-type sum here is the same integer as multiplying each piece's count
	// individually and adding, because the weight is a property of the type.
	const int* const count = ctx.attacks.mobility_count[color];

	return ScorePair{count[MOB_KNIGHT] * MOBILITY_KNIGHT_MG + count[MOB_BISHOP] * MOBILITY_BISHOP_MG +
	                     count[MOB_ROOK] * MOBILITY_ROOK_MG + count[MOB_QUEEN] * MOBILITY_QUEEN_MG,
	                 count[MOB_KNIGHT] * MOBILITY_KNIGHT_EG + count[MOB_BISHOP] * MOBILITY_BISHOP_EG +
	                     count[MOB_ROOK] * MOBILITY_ROOK_EG + count[MOB_QUEEN] * MOBILITY_QUEEN_EG};
}

// The pawn nearest the king among those on one file at or ahead of it. Forward
// is decreasing square index for White, so "nearest" is the most-significant
// set bit for White and the least-significant one for Black.
//
// Precondition: onFile != 0, already masked to the squares at or ahead of the
// king -- both are the caller's business, and GetFirst/GetLastPiece's
// assert(mask != 0) is a Release no-op.
namespace {
	eSquare NearestPawnToKing(BITBOARD onFile, eColor color) noexcept
	{
		return (color == WHITE) ? Board::GetLastPiece(onFile) : Board::GetFirstPiece(onFile);
	}
} // namespace

// eval_king_pawn_cover -- everything one scan over the king's three files
// produces: the shelter in front of it, the enemy pawns coming at it, and the
// open lanes beside it.
//
// The king's file is the CLAMPED one (KingZoneAnchor), so a king in the corner
// is scored on the same three files as one on the adjacent file, and all three
// are always on the board.
//
// One function rather than three because the file loop, the clamped file and
// the shield rank are shared -- the shield rank IS the blocked-storm test, and
// splitting the scan costs nps for nothing. The three results stay separate all
// the way to their own breakdown rows, so each can be ablated on its own; only
// the loop is shared.
//
// Middlegame-only, like every king-safety contribution: with the pieces gone
// there is nothing left to attack through a hole in the shield, and the endgame
// king wants to walk forward through its own pawns. The phase-0 early return is
// therefore exact, not an approximation -- BlendPhase of a {x, 0} pair at phase
// 0 is 0 for every x.
KingPawnCover Evaluator::eval_king_pawn_cover(const EvalContext& ctx, eColor color) noexcept
{
	// Kingless board (default-constructed or failed-parse only) -- same guard as
	// eval_pst, eval_mopup and eval_castling.
	const eSquare kingSq = ctx.king_sq[color];
	if (!HasKingPawnCover(ctx, color))
		return KingPawnCover{};

	const eColor enemy = (color == WHITE) ? BLACK : WHITE;
	const int kingFile = File(KingZoneAnchor(kingSq));
	const int kingRow = Rank(kingSq);

	// Every square at or ahead of the king's rank, in this color's direction.
	// White's forward is decreasing index, so its mask is the low
	// (kingRow + 1) * 8 bits; Black's is everything from its own rank up. Both
	// shift amounts stay within [0, 56], so neither can hit the shift-by-64
	// undefined behaviour a "bits above/below the king" formulation invites.
	const BITBOARD ahead = (color == WHITE) ? (~0ULL >> (56 - kingRow * ONE_ROW)) : (~0ULL << (kingRow * ONE_ROW));

	const BITBOARD ownPawns = ctx.pawns[color];
	const BITBOARD enemyPawns = ctx.pawns[enemy];
	// Shelter and storm see only the part of the board at or ahead of the king;
	// openness below is a whole-file property and reads the unmasked sets.
	const BITBOARD ownPawnsAhead = ownPawns & ahead;
	const BITBOARD enemyPawnsAhead = enemyPawns & ahead;

	int shelter = 0;
	int storm = 0;
	int files = 0;

	for (int file = kingFile - 1; file <= kingFile + 1; ++file) {
		const int distance = (file == kingFile) ? 0 : 1;
		const BITBOARD fileMask = g_bbFileMask[file];
		const BITBOARD ownOnFile = ownPawns & fileMask;
		const BITBOARD enemyOnFile = enemyPawns & fileMask;

		// `distance` is measured from the CLAMPED file, so for a king on h1 the
		// h-file -- the one actually in front of it -- takes the adjacent row and
		// the g-file takes the own-file row. That is the price of the clamp, not
		// a mix-up.

		// Our own pawns behind the king are no cover, and enemy pawns behind it
		// are not storming it. 0 -- the absence sentinel -- when there is none.
		const BITBOARD ownAhead = ownPawnsAhead & fileMask;
		const int shieldRank = ownAhead ? RelativeRank(NearestPawnToKing(ownAhead, color), color) : 0;
		shelter += KING_SHELTER[distance][shieldRank];

		const BITBOARD enemyAhead = enemyPawnsAhead & fileMask;
		if (enemyAhead) {
			const int stormRank = RelativeRank(NearestPawnToKing(enemyAhead, color), color);
			int penalty = KING_STORM[distance][stormRank];
			// Blocked: our shield pawn stands directly in the storming pawn's
			// path, so the pawn cannot advance without being exchanged first.
			// shieldRank 0 means no shield pawn and can never match, because a
			// storming pawn's rank is at least 2.
			if (shieldRank == stormRank - 1)
				penalty /= 2;
			storm -= penalty;
		}

		// Openness is a WHOLE-FILE property, which deliberately does not inherit
		// eval_rooks' forward-span-for-own-pawns / whole-file-for-enemy
		// asymmetry: a pawn behind the king is no shelter, but shelter is what
		// the tables above already measure, and what this prices is a lane an
		// enemy rook can use. Half-open means WE have no pawn anywhere on the
		// file; open means neither side does.
		//
		// Its overlap with the shelter table -- "no own pawn on this file"
		// scores in both -- is real and deliberate. It stays a separately
		// ablatable row so whether it earns its place on top of shelter can be
		// measured rather than assumed.
		if (!ownOnFile)
			files -= enemyOnFile ? KING_FILE_HALF_OPEN[distance] : KING_FILE_OPEN[distance];
	}

	return KingPawnCover{ScorePair{shelter, 0}, ScorePair{storm, 0}, ScorePair{files, 0}};
}

// eval_king_attack -- what the enemy pieces bearing down on this colour's king
// are worth, as a penalty.
//
// Quadratic in a weighted danger count, capped, rather than a hand-written
// danger table: non-linear by construction, which is the property the term
// exists for -- two attackers cost four times one, not twice -- monotone after
// the clamp, and a handful of weights instead of a hundred table entries.
// Fitting a table's extra shape needs data this project does not yet have; a tuning
// pass could replace the formula with one if it ever does.
//
// Two inputs, deliberately measuring different things: WHICH enemy pieces bear
// on the zone, weighted by type, and HOW MUCH of the zone they cover between
// them. One queen raking four zone squares is not four attackers, and four
// pieces touching one square each are not one attacker.
//
// There is deliberately NO minimum-attacker gate. By the point one could fire,
// generation, zone intersection and aggregation have all already happened, so it
// would save a multiply and a divide while introducing a discontinuity and
// scoring a lone queen beside the king at zero. The quadratic already makes a
// single small attacker nearly free, which is what such a gate is reaching for.
ScorePair Evaluator::eval_king_attack(const EvalContext& ctx, eColor color) noexcept
{
	// Kingless board (default-constructed or failed-parse only) -- same guard as
	// eval_king_pawn_cover. The phase-0 return is exact: this is a {x, 0} pair.
	if (ctx.king_sq[color] == NO_SQUARE || ctx.phase == 0)
		return ScorePair{};

	// A dead-drawn material class needs no guard of its own: BuildContext leaves
	// every aggregate at 0 there, and zero attackers on zero zone squares is
	// a danger of 0, which is the right answer rather than a coincidence.
	const eColor enemy = (color == WHITE) ? BLACK : WHITE;
	const int* const attackers = ctx.attacks.zone_attackers[enemy];

	int danger = KING_ZONE_SQUARE_WEIGHT * ctx.attacks.zone_attacks[enemy];
	for (int type = 0; type < NUM_MOBILE_PIECES; ++type)
		danger += KING_ATTACK_WEIGHT[type] * attackers[type];

	return ScorePair{-KingDangerPenalty(danger), 0};
}

// BishopKnightMateBishopIsDark — recognises the one mop-up class whose mating
// corner is not a property of the board alone, and answers with the bishop's
// square colour. Nullopt for every other class.
//
// Bishop and knight mate only in a corner of the BISHOP's colour, so the
// centre-distance component of mop-up — correct wherever every corner mates —
// steers half of these endings at a corner where no mate exists.
//
// Two things the caller relies on:
//
// It runs behind eval_mopup's mopup_active early-out, not in BuildContext, which is
// why the popcounts are affordable: BuildContext runs on every evaluated node, and
// almost none of them is a pawnless basic mate. That gate is load-bearing for
// CORRECTNESS too, not only for cost — nothing below looks at pawns, so K+B+N+P vs K
// would be recognised as a basic mate if the gate's pawnless condition ever
// loosened. Hence the assert.
//
// The loser-is-bare test is redundant against today's numbers — B+N is 600, the
// cheapest defending piece 300, so MOPUP_MATERIAL_THRESHOLD's 400 already closes
// the gate on any defender holding one — but it is the condition the corner target
// actually depends on, and deriving it from that threshold would make this term
// wrong the day the threshold moves.
namespace {
	std::optional<bool> BishopKnightMateBishopIsDark(std::span<const BITBOARD> boards, eColor winner) noexcept
	{
		assert((boards[ePiece::WHITE_PAWN] | boards[ePiece::BLACK_PAWN]) == 0ULL &&
		       "Eval: the bishop-and-knight corner target assumes the mop-up gate's pawnless condition");

		const bool winnerIsWhite = (winner == WHITE);
		const BITBOARD bishops = boards[winnerIsWhite ? ePiece::WHITE_BISHOP : ePiece::BLACK_BISHOP];
		const BITBOARD knights = boards[winnerIsWhite ? ePiece::WHITE_KNIGHT : ePiece::BLACK_KNIGHT];

		if (std::popcount(bishops) != 1 || std::popcount(knights) != 1)
			return std::nullopt;
		if ((boards[winnerIsWhite ? ePiece::WHITE_ROOK : ePiece::BLACK_ROOK] |
		     boards[winnerIsWhite ? ePiece::WHITE_QUEEN : ePiece::BLACK_QUEEN]) != 0ULL)
			return std::nullopt;

		const BITBOARD loserPieces = boards[winnerIsWhite ? ePiece::ALL_BLACK_PIECES : ePiece::ALL_WHITE_PIECES];
		const BITBOARD loserKing = boards[winnerIsWhite ? ePiece::BLACK_KING : ePiece::WHITE_KING];
		if (loserPieces != loserKing)
			return std::nullopt;

		return (bishops & DARK_SQUARES) != 0ULL;
	}
} // namespace

// eval_mopup — mop-up evaluation for one color. In decisively-won, pawnless
// endings, reward driving the losing king to the edge/corner and closing the
// distance between the two kings — the win may lie beyond the search horizon
// otherwise. Only the winning color receives a nonzero contribution.
ScorePair Evaluator::eval_mopup(const EvalContext& ctx, eColor color) noexcept
{
	// The gate — pawnless, decisive material lead, both kings on the board, and
	// the loser stripped down — is evaluated once in BuildContext, and only the leading color is
	// marked active. eval_pst reads the same flag to suppress that color's king
	// PST, so the two terms cannot disagree about whether a
	// position is a mop-up. A kingless board is excluded there, so the king
	// squares read below are known valid.
	if (!ctx.mopup_active[color])
		return ScorePair{};

	const eColor loser = (color == WHITE) ? BLACK : WHITE;
	const eSquare winnerKingSq = ctx.king_sq[color];
	const eSquare loserKingSq = ctx.king_sq[loser];

	// For bishop and knight the corner component REPLACES the centre component
	// rather than adding to it. Kept together, a corner of the wrong colour still
	// collects the full centre-distance bonus — a Black king on a8 scores 60, and so
	// do a7 and b8, while b7 scores 40 — a plateau with no improving move, which is
	// where the search settles. Replaced, a wrong corner is worth what the centre is
	// worth, which is what it is worth.
	const std::optional<bool> bishopIsDark = BishopKnightMateBishopIsDark(ctx.boards, color);
	const int cornering = bishopIsDark ? MOPUP_KBN_CORNER_WEIGHT * MatingCornerProximity(loserKingSq, *bishopIsDark)
	                                   : MOPUP_CMD_WEIGHT * CenterManhattanDistance(loserKingSq);

	const int mopup =
	    cornering + MOPUP_KINGDIST_WEIGHT * (MOPUP_MAX_KING_DISTANCE - KingDistance(winnerKingSq, loserKingSq));

	// Gated, not blended: once the gate opens the term applies at full
	// strength at both endpoints.
	return ScorePair{mopup, mopup};
}

// BuildContext — the one construction site for EvalContext. Both Evaluate()
// and the term-level test fixture (EvaluatorTestFixture) call this, so phase
// detection and every other context field can only be computed one way.
EvalContext Evaluator::BuildContext(const Board& board) noexcept
{
	const int matScoreWhite = board.GetMaterialScore(WHITE);
	const int matScoreBlack = board.GetMaterialScore(BLACK);

	const auto boardsSpan = board.GetBitBoards();

#ifndef NDEBUG
	// Debug-only bitboard consistency tripwire, at the one place every term
	// reads from: the union of the twelve per-piece-type bitboards must equal
	// ALL_PIECES, or a bitboard has drifted out of sync with what the board
	// thinks is occupied.
	{
		BITBOARD unionOfTypes = 0ULL;
		for (int p = ePiece::WHITE_PAWN; p <= ePiece::BLACK_KING; ++p)
			unionOfTypes |= boardsSpan[p];
		assert(unionOfTypes == boardsSpan[ALL_PIECES] &&
		       "Eval: per-type piece bitboards do not reconstruct ALL_PIECES");

		// The per-COLOR occupancy is a separate pair of bitboards the check above
		// does not cover. Mobility masks against occupied[], so a drift there
		// silently mis-scores every position rather than tripping anything.
		assert((boardsSpan[ePiece::ALL_WHITE_PIECES] | boardsSpan[ePiece::ALL_BLACK_PIECES]) ==
		           boardsSpan[ALL_PIECES] &&
		       "Eval: per-color occupancy does not reconstruct ALL_PIECES");
	}
#endif

	// king_sq is NO_SQUARE for a color with no king on the board — only
	// reachable via a default-constructed or failed-parse Board (see the
	// EvalContext::king_sq comment in Eval.h). GetFirstPiece has an
	// assert(mask != 0) precondition that is compiled out in Release, so it
	// must not be called on an empty king bitboard.
	const eSquare whiteKingSq =
	    (boardsSpan[ePiece::WHITE_KING] != 0ULL) ? Board::GetFirstPiece(boardsSpan[ePiece::WHITE_KING]) : NO_SQUARE;
	const eSquare blackKingSq =
	    (boardsSpan[ePiece::BLACK_KING] != 0ULL) ? Board::GetFirstPiece(boardsSpan[ePiece::BLACK_KING]) : NO_SQUARE;

	// Game phase from non-king, non-pawn piece counts. Summed over
	// both colors and clamped: promotions can push the raw sum past
	// MAX_GAME_PHASE (three queens on one side is 12 from queens alone), and an
	// unclamped phase would extrapolate outside the interpolation range instead
	// of saturating at "opening".
	const int phaseWhite = PHASE_KNIGHT * std::popcount(boardsSpan[ePiece::WHITE_KNIGHT]) +
	                       PHASE_BISHOP * std::popcount(boardsSpan[ePiece::WHITE_BISHOP]) +
	                       PHASE_ROOK * std::popcount(boardsSpan[ePiece::WHITE_ROOK]) +
	                       PHASE_QUEEN * std::popcount(boardsSpan[ePiece::WHITE_QUEEN]);
	const int phaseBlack = PHASE_KNIGHT * std::popcount(boardsSpan[ePiece::BLACK_KNIGHT]) +
	                       PHASE_BISHOP * std::popcount(boardsSpan[ePiece::BLACK_BISHOP]) +
	                       PHASE_ROOK * std::popcount(boardsSpan[ePiece::BLACK_ROOK]) +
	                       PHASE_QUEEN * std::popcount(boardsSpan[ePiece::BLACK_QUEEN]);
	const int rawPhase = phaseWhite + phaseBlack;
	const int gamePhase = std::min(rawPhase, MAX_GAME_PHASE);

	// Mop-up gate, evaluated here rather than inside eval_mopup so eval_pst can
	// consult the same answer: pawnless, both kings present,
	// a decisive material lead, and the LOSER holding no queen. Only the leader
	// is active. The defender's force is the condition, not its phase — see the
	// comment above MOPUP_MATERIAL_THRESHOLD in Eval.h.
	//
	// The kingless guard is load-bearing and is why this cannot simply fall out
	// of the material check: a default-constructed or failed-parse Board is
	// pawnless at phase 0, and while its material difference is 0 today, that
	// would stop saving us if MOPUP_MATERIAL_THRESHOLD ever changed.
	bool mopupActive[NUM_COLORS] = {false, false};
	if (boardsSpan[ePiece::WHITE_PAWN] == 0ULL && boardsSpan[ePiece::BLACK_PAWN] == 0ULL && whiteKingSq != NO_SQUARE &&
	    blackKingSq != NO_SQUARE) {
		const int matDiff = matScoreWhite - matScoreBlack;
		if (std::abs(matDiff) >= MOPUP_MATERIAL_THRESHOLD) {
			const eColor winner = (matDiff > 0) ? WHITE : BLACK;
			const BITBOARD loserQueens = boardsSpan[(winner == WHITE) ? ePiece::BLACK_QUEEN : ePiece::WHITE_QUEEN];
			if (loserQueens == 0ULL)
				mopupActive[winner] = true;
		}
	}

	// Pawn attack sets, shifted exactly as MoveGenerator::GeneratePawnCaptures
	// does. The file mask drops the pawns that would wrap around the board edge:
	// a pawn on the h-file has no "right" capture. Squares are included whether or
	// not anything stands on them -- this is the set a pawn COVERS, which is what
	// makes a square unusable for an enemy piece, not the set it can capture on.
	const BITBOARD whitePawnsBb = boardsSpan[ePiece::WHITE_PAWN];
	const BITBOARD blackPawnsBb = boardsSpan[ePiece::BLACK_PAWN];
	const BITBOARD whitePawnAttacks = (Bits::clearBits(whitePawnsBb, g_bbFileMask[eFileNames::RIGHT_FILE]) >> 7) |
	                                  (Bits::clearBits(whitePawnsBb, g_bbFileMask[eFileNames::LEFT_FILE]) >> 9);
	const BITBOARD blackPawnAttacks = (Bits::clearBits(blackPawnsBb, g_bbFileMask[eFileNames::RIGHT_FILE]) << 9) |
	                                  (Bits::clearBits(blackPawnsBb, g_bbFileMask[eFileNames::LEFT_FILE]) << 7);

	// Decided before the aggregates because it decides whether they are computed
	// at all.
	const int endgameScale = EndgameScale(boardsSpan);

	// The aggregates need both king squares: every zone count is taken over the
	// ENEMY king's zone, so each colour's loop needs the other colour's king.
	const eSquare kingSquares[NUM_COLORS] = {whiteKingSq, blackKingSq};

	return EvalContext{
	    .boards = boardsSpan,
	    .pawns = {whitePawnsBb, blackPawnsBb},
	    .occupied = {boardsSpan[ePiece::ALL_WHITE_PIECES], boardsSpan[ePiece::ALL_BLACK_PIECES]},
	    .pawn_attacks = {whitePawnAttacks, blackPawnAttacks},
	    .king_sq = {whiteKingSq, blackKingSq},
	    .material = {matScoreWhite, matScoreBlack},
	    .phase = gamePhase,
	    .mopup_active = {mopupActive[WHITE], mopupActive[BLACK]},
	    .endgame_scale = endgameScale,
	    .castling_rights = board.castling_rights(),
	    // Left zeroed for a dead-drawn material class: Evaluate() settles one
	    // without calling a single term, so generating attacks would put the cost
	    // back on exactly the path that early-out exists to make cheap.
	    .attacks = (endgameScale != 0)
	                   ? ComputePieceAggregates(boardsSpan, whitePawnAttacks, blackPawnAttacks, kingSquares)
	                   : PieceAggregates{},
	};
}

// ComputePieceAggregates — one attack generation pass, reduced to the counts
// mobility, connected rooks and king attack read. The reduction is exact:
// mobility weights are per piece TYPE, so summing (count - base) across a
// type's pieces and multiplying once gives the same integer as per piece.
PieceAggregates Evaluator::ComputePieceAggregates(std::span<const BITBOARD> boards, BITBOARD whitePawnAttacks,
                                                  BITBOARD blackPawnAttacks,
                                                  const eSquare (&kingSq)[NUM_COLORS]) noexcept
{
	PieceAggregates aggregates{};

	const BITBOARD occupancy = boards[ALL_PIECES];
	const BITBOARD occupied[NUM_COLORS] = {boards[ePiece::ALL_WHITE_PIECES], boards[ePiece::ALL_BLACK_PIECES]};
	const BITBOARD pawnAttacks[NUM_COLORS] = {whitePawnAttacks, blackPawnAttacks};

	// Empty for a colour with no king, which zeroes that colour's zone counts by
	// intersection rather than by a branch inside the piece loops.
	const BITBOARD kingZone[NUM_COLORS] = {
	    (kingSq[WHITE] != NO_SQUARE) ? KingZone(kingSq[WHITE], WHITE) : 0ULL,
	    (kingSq[BLACK] != NO_SQUARE) ? KingZone(kingSq[BLACK], BLACK) : 0ULL,
	};

	for (const eColor color : {WHITE, BLACK}) {
		const eColor enemy = (color == WHITE) ? BLACK : WHITE;
		// Pressure is counted on the ENEMY king's zone -- this colour attacking it.
		const BITBOARD targetZone = kingZone[enemy];
		int zoneSquares = 0;
		// The safe-mobility mask, unchanged: own pieces block, enemy-occupied
		// squares count as reachable, squares an enemy pawn covers do not.
		const BITBOARD usable = ~occupied[color] & ~pawnAttacks[enemy];

		int knightCount = 0;
		int bishopCount = 0;
		int rookCount = 0;
		int queenCount = 0;
		int rookPairs = 0;

		// Zone pressure reads the RAW attack set, not the mobility-masked one: a
		// square beside the enemy king is dangerous whether or not a pawn covers it
		// or one of our own pieces already stands on it.
		auto knights = boards[(color == WHITE) ? ePiece::WHITE_KNIGHT : ePiece::BLACK_KNIGHT];
		while (knights) {
			const eSquare square = Board::GetFirstPiece(knights);
			const BITBOARD attacks = g_bbKnightMoves[square];
			knightCount += std::popcount(attacks & usable) - MOBILITY_BASE_KNIGHT;
			const int zoneHits = std::popcount(attacks & targetZone);
			zoneSquares += zoneHits;
			aggregates.zone_attackers[color][MOB_KNIGHT] += (zoneHits != 0) ? 1 : 0;
			knights = Bits::clearLsb(knights);
		}

		auto bishops = boards[(color == WHITE) ? ePiece::WHITE_BISHOP : ePiece::BLACK_BISHOP];
		while (bishops) {
			const eSquare square = Board::GetFirstPiece(bishops);
			const BITBOARD attacks = BishopAttacks(square, occupancy);
			bishopCount += std::popcount(attacks & usable) - MOBILITY_BASE_BISHOP;
			const int zoneHits = std::popcount(attacks & targetZone);
			zoneSquares += zoneHits;
			aggregates.zone_attackers[color][MOB_BISHOP] += (zoneHits != 0) ? 1 : 0;
			bishops = Bits::clearLsb(bishops);
		}

		auto rooks = boards[(color == WHITE) ? ePiece::WHITE_ROOK : ePiece::BLACK_ROOK];
		while (rooks) {
			const eSquare square = Board::GetFirstPiece(rooks);
			const BITBOARD attacks = RookAttacks(square, occupancy);
			rookCount += std::popcount(attacks & usable) - MOBILITY_BASE_ROOK;
			const int zoneHits = std::popcount(attacks & targetZone);
			zoneSquares += zoneHits;
			aggregates.zone_attackers[color][MOB_ROOK] += (zoneHits != 0) ? 1 : 0;

			// Connected rooks: the attack set already accounts for
			// blockers, so seeing another rook in it means nothing stands
			// between. `rooks` has every earlier rook cleared, so testing only
			// the later ones counts each PAIR exactly once -- no halving needed.
			const BITBOARD laterRooks = Bits::clearLsb(rooks);
			rookPairs += std::popcount(attacks & laterRooks);

			rooks = laterRooks;
		}

		// A queen is a rook and a bishop on the same square; there is no separate
		// PEXT table for it (Magic.h), and the union is what every generator uses.
		auto queens = boards[(color == WHITE) ? ePiece::WHITE_QUEEN : ePiece::BLACK_QUEEN];
		while (queens) {
			const eSquare square = Board::GetFirstPiece(queens);
			const BITBOARD attacks = RookAttacks(square, occupancy) | BishopAttacks(square, occupancy);
			queenCount += std::popcount(attacks & usable) - MOBILITY_BASE_QUEEN;
			const int zoneHits = std::popcount(attacks & targetZone);
			zoneSquares += zoneHits;
			aggregates.zone_attackers[color][MOB_QUEEN] += (zoneHits != 0) ? 1 : 0;
			queens = Bits::clearLsb(queens);
		}

		aggregates.mobility_count[color][MOB_KNIGHT] = knightCount;
		aggregates.mobility_count[color][MOB_BISHOP] = bishopCount;
		aggregates.mobility_count[color][MOB_ROOK] = rookCount;
		aggregates.mobility_count[color][MOB_QUEEN] = queenCount;
		aggregates.connected_rook_pairs[color] = rookPairs;
		aggregates.zone_attacks[color] = zoneSquares;
	}

	return aggregates;
}

//
//	EndgameScale() :
//	Description: Classifies the position's material and returns what fraction of
//	             the assembled score it is worth, over ENDGAME_SCALE_MAX.
//	Returns:	 0 for material that cannot win at all, a fraction for the drawish
//	             classes, ENDGAME_SCALE_MAX otherwise.
//
// Classes drawn by material alone are scaled to zero; the pawnless rook endings
// and opposite-coloured bishops with one or two pawns against none are drawish
// rather than drawn and get a fraction. Everything else — including opposite-
// coloured bishops with more pawns, which convert often enough that discounting
// them costs strength, and minor against minor — is left at full value. A class
// wrongly scaled to zero is a won ending the search will not enter, so the bar
// for a zero is that no defence loses, not that most draw.
//
// Deliberately an evaluation scale and not a draw rule in ThreadData::check_draws():
// a scale of zero already settles the leaf as drawn — at whatever a draw is worth to
// the side to move — while a search-side rule would put a score that is not
// depth-bounded into the transposition table.
//
int Evaluator::EndgameScale(std::span<const BITBOARD> boards) noexcept
{
	// A queen mates on its own from every class below, so a board holding one is
	// never in scope — and this is the cheapest test that says so.
	if ((boards[ePiece::WHITE_QUEEN] | boards[ePiece::BLACK_QUEEN]) != 0ULL)
		return ENDGAME_SCALE_MAX;

	// A pawn promotes, so no piece count can call a position holding one drawn.
	// The exceptions are the wrong-coloured-bishop fortress and the opposite-
	// bishop class, and both hold nothing but kings, bishops and pawns — so the
	// inner test sends every position still holding a knight or a rook out of
	// here. Together with the queen test above these ORs are the exit for nearly
	// every position the engine evaluates, and nothing has been counted yet.
	if ((boards[ePiece::WHITE_PAWN] | boards[ePiece::BLACK_PAWN]) != 0ULL) {
		if ((boards[ePiece::WHITE_KNIGHT] | boards[ePiece::BLACK_KNIGHT] | boards[ePiece::WHITE_ROOK] |
		     boards[ePiece::BLACK_ROOK]) != 0ULL)
			return ENDGAME_SCALE_MAX;

		// The fortress needs a bare defending king, so a bishop on each side can
		// only be a candidate for the opposite-bishop class.
		if (boards[ePiece::WHITE_BISHOP] != 0ULL && boards[ePiece::BLACK_BISHOP] != 0ULL)
			return OppositeBishopsScale(boards);

		return WrongBishopFortress(boards);
	}

	// Pawnless from here.
	if ((boards[ePiece::WHITE_ROOK] | boards[ePiece::BLACK_ROOK]) != 0ULL)
		return PawnlessRookScale(boards);

	const BITBOARD whiteMinors = boards[ePiece::WHITE_KNIGHT] | boards[ePiece::WHITE_BISHOP];
	const BITBOARD blackMinors = boards[ePiece::BLACK_KNIGHT] | boards[ePiece::BLACK_BISHOP];

	if (whiteMinors == 0ULL && blackMinors == 0ULL)
		return 0; // Bare kings.

	// Minors on both sides. Drawish, but the defender's piece is also what lets
	// the attacker mate by stalemating it, and no measurement covers these; out
	// of scope rather than assumed drawn.
	if (whiteMinors != 0ULL && blackMinors != 0ULL)
		return ENDGAME_SCALE_MAX;

	// Exactly one side has minors by here, so these are the attacker's counts
	// whichever color it is — the classifier has no orientation to get wrong.
	const bool whiteAttacks = (whiteMinors != 0ULL);
	const int knights = std::popcount(boards[whiteAttacks ? ePiece::WHITE_KNIGHT : ePiece::BLACK_KNIGHT]);
	const int bishops = std::popcount(boards[whiteAttacks ? ePiece::WHITE_BISHOP : ePiece::BLACK_BISHOP]);

	// A lone minor cannot mate at all. Two knights can mate but cannot force
	// it: with nothing to move, the defender is stalemated before it can be
	// mated. Both are draws whatever the king placement, which is what makes
	// them a piece-count rule.
	if (knights + bishops == 1)
		return 0;
	if (knights == 2 && bishops == 0)
		return 0;

	// Bishop and knight, two bishops, and three or more minors all mate.
	return ENDGAME_SCALE_MAX;
}

//
//	WrongBishopFortress() :
//	Description: The pawns-on-the-board branch of EndgameScale(), reached only
//	             once queens, knights and rooks are known absent.
//	Returns:	 0 for the canonical wrong-coloured-bishop rook-pawn fortress,
//	             ENDGAME_SCALE_MAX otherwise.
//
// The one class here that is not a piece-count rule, and the reason is that the
// same material is winning when the defending king stands outside the corner:
// the bishop cannot cover the promotion square, but it does not need to if the
// king can be kept away from it. So the counts below only say which corner to
// look at, and the king test is what decides.
//
int Evaluator::WrongBishopFortress(std::span<const BITBOARD> boards) noexcept
{
	const BITBOARD whitePawns = boards[ePiece::WHITE_PAWN];
	const BITBOARD blackPawns = boards[ePiece::BLACK_PAWN];

	// Pawns on both sides: the defender has a passer of its own to play for.
	if (whitePawns != 0ULL && blackPawns != 0ULL)
		return ENDGAME_SCALE_MAX;

	const bool whiteAttacks = (whitePawns != 0ULL);
	const BITBOARD attackerPawns = whiteAttacks ? whitePawns : blackPawns;
	const BITBOARD attackerBishops = boards[whiteAttacks ? ePiece::WHITE_BISHOP : ePiece::BLACK_BISHOP];

	// The defender is a bare king, and the attacker holds exactly one bishop —
	// two of them cover both square colours between them and win.
	if (boards[whiteAttacks ? ePiece::BLACK_BISHOP : ePiece::WHITE_BISHOP] != 0ULL)
		return ENDGAME_SCALE_MAX;
	if (std::popcount(attackerBishops) != 1)
		return ENDGAME_SCALE_MAX;

	// Every pawn on ONE rook file. Doubled rook pawns are still a single
	// promotion square, which is what the fortress is about; pawns on both rook
	// files promote on opposite square colours, so one of the two would always
	// be the bishop's.
	const bool onLeftFile = (attackerPawns & ~g_bbFileMask[eFileNames::LEFT_FILE]) == 0ULL;
	const bool onRightFile = (attackerPawns & ~g_bbFileMask[eFileNames::RIGHT_FILE]) == 0ULL;
	if (!onLeftFile && !onRightFile)
		return ENDGAME_SCALE_MAX;

	// That file's square on the rank the attacker promotes on.
	const int promoFile = onLeftFile ? eFileNames::LEFT_FILE : eFileNames::RIGHT_FILE;
	const int promoRank = whiteAttacks ? eRowNames::BLACK_BACK_ROW : eRowNames::WHITE_BACK_ROW;
	const auto promoSquare = static_cast<eSquare>(promoRank * ONE_ROW + promoFile);

	const bool promoIsDark = ((UNIT << promoSquare) & DARK_SQUARES) != 0ULL;
	const bool bishopIsDark = (attackerBishops & DARK_SQUARES) != 0ULL;
	if (promoIsDark == bishopIsDark)
		return ENDGAME_SCALE_MAX;

	// Wrong bishop confirmed; the fortress holds while the defending king is on
	// the promotion square or next to it, from where it can always step back
	// onto it. Nothing the attacker has can evict it, so no defence loses.
	const BITBOARD defenderKing = boards[whiteAttacks ? ePiece::BLACK_KING : ePiece::WHITE_KING];
	if (defenderKing == 0ULL)
		return ENDGAME_SCALE_MAX; // Kingless board — see EvalContext::king_sq.

	return (KingDistance(Board::GetFirstPiece(defenderKing), promoSquare) <= 1) ? 0 : ENDGAME_SCALE_MAX;
}

//
//	OppositeBishopsScale() :
//	Description: The pawns-on-the-board branch of EndgameScale() for a bishop on
//	             each side, reached only once queens, knights and rooks are
//	             known absent.
//	Returns:	 A fractional scale for one bishop each on opposite colours with
//	             one or two pawns on one side only, ENDGAME_SCALE_MAX otherwise.
//
// The defender must be pawnless: K+B is two men, the bound every scaled class
// keeps for quiescence pruning (see the scale constants in Eval.h). The side
// holding the pawns is the attacker whichever colour it is.
//
int Evaluator::OppositeBishopsScale(std::span<const BITBOARD> boards) noexcept
{
	const BITBOARD whiteBishops = boards[ePiece::WHITE_BISHOP];
	const BITBOARD blackBishops = boards[ePiece::BLACK_BISHOP];
	if (std::popcount(whiteBishops) != 1 || std::popcount(blackBishops) != 1)
		return ENDGAME_SCALE_MAX;
	if (((whiteBishops & DARK_SQUARES) != 0ULL) == ((blackBishops & DARK_SQUARES) != 0ULL))
		return ENDGAME_SCALE_MAX;

	const int whitePawns = std::popcount(boards[ePiece::WHITE_PAWN]);
	const int blackPawns = std::popcount(boards[ePiece::BLACK_PAWN]);
	if (whitePawns != 0 && blackPawns != 0)
		return ENDGAME_SCALE_MAX;

	switch (whitePawns + blackPawns) {
	case 1:
		return OPPOSITE_BISHOPS_ONE_PAWN_SCALE;
	case 2:
		return OPPOSITE_BISHOPS_TWO_PAWNS_SCALE;
	default:
		return ENDGAME_SCALE_MAX;
	}
}

//
//	PawnlessRookScale() :
//	Description: Scale for a pawnless position with at least one rook and no
//	             queens — the branch of EndgameScale() reached only after its
//	             early-outs, so it is free to count pieces.
//	Returns:	 A fractional scale for the three drawish rook classes,
//	             ENDGAME_SCALE_MAX for everything else.
//
// Every class is stated as exact counts rather than as inequalities. A second
// rook or a second minor changes the ending: KRR vs KR wins, and so does KR+BN
// vs KR often enough that lumping it in here would discount a real advantage.
//
int Evaluator::PawnlessRookScale(std::span<const BITBOARD> boards) noexcept
{
	const int whiteRooks = std::popcount(boards[ePiece::WHITE_ROOK]);
	const int blackRooks = std::popcount(boards[ePiece::BLACK_ROOK]);
	const int whiteMinors = std::popcount(boards[ePiece::WHITE_KNIGHT]) + std::popcount(boards[ePiece::WHITE_BISHOP]);
	const int blackMinors = std::popcount(boards[ePiece::BLACK_KNIGHT]) + std::popcount(boards[ePiece::BLACK_BISHOP]);

	// KR+minor vs KR, and bare KR vs KR. Orientation-free: with one rook each, the
	// side holding the extra minor is the one the sum identifies, whichever color it
	// is, and with no minors at all there is no stronger side to identify.
	if (whiteRooks == 1 && blackRooks == 1) {
		const int minors = whiteMinors + blackMinors;
		if (minors == 0)
			return ROOK_VS_ROOK_SCALE;
		return (minors == 1) ? ROOK_AND_MINOR_VS_ROOK_SCALE : ENDGAME_SCALE_MAX;
	}

	// KR vs K+minor, both orientations. The rook's side must be otherwise empty:
	// KR+minor vs K+minor is a different, winning ending.
	if (whiteRooks == 1 && blackRooks == 0 && whiteMinors == 0 && blackMinors == 1)
		return ROOK_VS_MINOR_SCALE;
	if (blackRooks == 1 && whiteRooks == 0 && blackMinors == 0 && whiteMinors == 1)
		return ROOK_VS_MINOR_SCALE;

	return ENDGAME_SCALE_MAX;
}

//
//	RawWhitePov() :
//	Description: Material plus every blended term, summed white-minus-black.
//	Returns:	 The unscaled score of the position in White's point of view.
//
int Evaluator::RawWhitePov(const EvalContext& ctx, PawnCache* cache) noexcept
{
	// Interpolate each term at this position's phase and sum the results.
	// Material is not tapered and is added after — a piece is worth its value
	// regardless of how far along the game is; only positional judgements shift.
	//
	// Blended PER TERM rather than once over the accumulated pair -- a
	// deliberate choice. Integer division truncates, so BlendPhase(a) +
	// BlendPhase(b) and BlendPhase(a + b) can differ by up to one centipawn per
	// term. Blending once is marginally more accurate, but it makes the per-term
	// breakdown unable to sum to the score it reports — and that
	// reconstructibility is an asserted invariant, not a nicety. Only terms with
	// mg != eg can truncate at all — eval_mopup sets both endpoints equal, so it
	// blends exactly, and eval_pawns does too whenever the side has no passed
	// pawn — which bounds the cost at one centipawn per tapered term.
	// Deterministic, and far below anything this engine can measure; a
	// breakdown whose rows do not add up is a debugging tool that lies.
	ScorePair pawns[NUM_COLORS];
	KingPawnCover covers[NUM_COLORS];
	if (cache) {
		CachedPawnTerms(ctx, *cache, pawns, covers);
	} else {
		for (const eColor c : {WHITE, BLACK}) {
			pawns[c] = eval_pawns(ctx, c);
			covers[c] = eval_king_pawn_cover(ctx, c);
		}
	}

	int blended[NUM_COLORS] = {0, 0};
	for (const eColor c : {WHITE, BLACK}) {
		// Three rows out of one scan, blended separately so each stays the
		// literal addend its breakdown row reports.
		const KingPawnCover& cover = covers[c];

		blended[c] = BlendPhase(pawns[c], ctx.phase) + BlendPhase(eval_rooks(ctx, c), ctx.phase) +
		             BlendPhase(eval_pst(ctx, c), ctx.phase) + BlendPhase(eval_mopup(ctx, c), ctx.phase) +
		             BlendPhase(eval_bishops(ctx, c), ctx.phase) + BlendPhase(eval_castling(ctx, c), ctx.phase) +
		             BlendPhase(eval_mobility(ctx, c), ctx.phase) + BlendPhase(eval_outposts(ctx, c), ctx.phase) +
		             BlendPhase(cover.shelter, ctx.phase) + BlendPhase(cover.storm, ctx.phase) +
		             BlendPhase(cover.files, ctx.phase) + BlendPhase(eval_king_attack(ctx, c), ctx.phase);
	}

	return (ctx.material[WHITE] + blended[WHITE]) - (ctx.material[BLACK] + blended[BLACK]);
}

//
//	CachedPawnTerms() :
//	Description: eval_pawns and eval_king_pawn_cover for both colours, served
//	             from `cache` where it holds them. Equal to the direct calls for
//	             every position and every prior cache content.
//
void Evaluator::CachedPawnTerms(const EvalContext& ctx, PawnCache& cache, ScorePair (&pawns)[NUM_COLORS],
                                KingPawnCover (&cover)[NUM_COLORS]) noexcept
{
	PawnCache::Entry& entry = cache.Slot(ctx.pawns[WHITE], ctx.pawns[BLACK]);
	// A miss replaces the pawn part and empties both covers (StorePawns).
	if (!entry.Matches(ctx.pawns[WHITE], ctx.pawns[BLACK])) {
		const PawnStructure structure[NUM_COLORS] = {eval_pawn_structure(ctx, WHITE), eval_pawn_structure(ctx, BLACK)};
		entry.StorePawns(ctx.pawns[WHITE], ctx.pawns[BLACK], structure);
	}

	for (const eColor c : {WHITE, BLACK}) {
		const eColor enemy = (c == WHITE) ? BLACK : WHITE;
		pawns[c] = ApplyBlockade(entry.Pawns(c), ctx.occupied[enemy], c);

		// The guard wraps only the cover: the pawn part above is valid at phase 0 and
		// without a king. A guarded colour leaves its cover slot as it was. Otherwise
		// kingSq is a real square, so it never matches the NO_SQUARE of an empty cover.
		const eSquare kingSq = ctx.king_sq[c];
		if (!HasKingPawnCover(ctx, c)) {
			cover[c] = KingPawnCover{};
		} else if (entry.king_sq[c] == kingSq) {
			cover[c] = entry.Cover(c);
		} else {
			cover[c] = eval_king_pawn_cover(ctx, c);
			entry.StoreCover(c, kingSq, cover[c]);
		}
	}
}

//
//	Evaluate() :
//	Description: Static evaluation: material plus every blended term, scaled for
//	             drawish material. Mate and stalemate are the search's business.
//	Returns:	 The score from the side to move's point of view.
//
int Evaluator::Evaluate(const Board& board) const noexcept { return EvaluateImpl(board, nullptr); }

int Evaluator::Evaluate(const Board& board, PawnCache& cache) const noexcept { return EvaluateImpl(board, &cache); }

int Evaluator::EvaluateImpl(const Board& board, PawnCache* cache) const noexcept
{
	const EvalContext ctx = BuildContext(board);

	// Nothing positional can move a score that is about to be multiplied by
	// zero, so the terms are not computed at all.
	//
	// What a draw is worth here is SetDrawScores()' answer, not a constant: this is
	// a draw the side to move is choosing, exactly as a repetition is, so a search
	// running with contempt has set it below equality for the colour it is playing.
	// A position whose scale is non-zero never reaches this line, so nothing that is
	// not settled as drawn can be shifted.
	if (ctx.endgame_scale == 0)
		return dead_draw_score_[board.GetCurrentColor()];

	// The position's score, in White's point of view. Tempo is the one term that depends on whose
	// turn it is. It is added before the scale, so a drawish ending shrinks it with everything else.
	//
	// The scale acts on the whole score, material included — in a class scored
	// 0 the bishop is not worth 300 cp less, the position is drawn — so the
	// result at scale 0 would be exactly GameValues::Draw, which is why the
	// early-out above answers for it instead. Mate scores never reach
	// here: this function only ever produces a static centipawn score, and
	// search constructs mate values around it.
	const bool white_to_move = (board.GetCurrentColor() == WHITE);
	const int tempo = TempoBonus(ctx.phase);
	const int raw = RawWhitePov(ctx, cache) + (white_to_move ? tempo : -tempo);
	const int white_pov = ApplyEndgameScale(raw, ctx.endgame_scale);

	// Side-to-move sign of the whole score, applied in exactly one place.
	return white_to_move ? white_pov : -white_pov;
}

//
//	Breakdown() :
//	Description: Per-term introspection for the UCI 'eval' command. Reports
//	             each term's contribution per color for one position.
//	             Read-only — no score changes, and search never calls this.
//	Returns:	 An EvalBreakdown whose rows come from the same BuildContext and
//	             the same term functions Evaluate() above calls.
//
// `total` is obtained by calling Evaluate(board) rather than re-applying its
// side-to-move sign flip here. That keeps the flip in exactly one place, so a
// future change to it cannot leave the breakdown reporting a total the search
// would disagree with. The cost is a second BuildContext + term pass per call
// — irrelevant at one call per interactive 'eval' command.
//
EvalBreakdown Evaluator::Breakdown(const Board& board) const noexcept
{
	const EvalContext ctx = BuildContext(board);

	// The adjustment is derived through the same helper Evaluate() applies, from
	// the scale BuildContext already decided — so the reported figure cannot be
	// a second opinion about either.
	const bool white_to_move = (board.GetCurrentColor() == WHITE);
	const int tempo = TempoBonus(ctx.phase);
	const int raw = RawWhitePov(ctx) + (white_to_move ? tempo : -tempo);
	const int adjustment = ApplyEndgameScale(raw, ctx.endgame_scale) - raw;

	const KingPawnCover coverWhite = eval_king_pawn_cover(ctx, WHITE);
	const KingPawnCover coverBlack = eval_king_pawn_cover(ctx, BLACK);

	// Rows are reported BLENDED at this position's phase — i.e. the number each
	// term actually contributes to `total`, not its mg or eg endpoint. That is
	// what keeps the printed table summing to the score; the endpoints are
	// visible in the term functions themselves.
	EvalBreakdown out{};
	// clang-format off
	// Each set() names its term so order cannot silently associate a value with
	// the wrong catalogue row. The presence mask catches any omitted call.
	out.set(EvalTerm::Material,    ctx.material[WHITE], ctx.material[BLACK]);
	out.set(EvalTerm::Pawns,       BlendPhase(eval_pawns(ctx, WHITE), ctx.phase), BlendPhase(eval_pawns(ctx, BLACK), ctx.phase));
	out.set(EvalTerm::Rooks,       BlendPhase(eval_rooks(ctx, WHITE), ctx.phase), BlendPhase(eval_rooks(ctx, BLACK), ctx.phase));
	out.set(EvalTerm::Pst,         BlendPhase(eval_pst(ctx, WHITE), ctx.phase), BlendPhase(eval_pst(ctx, BLACK), ctx.phase));
	out.set(EvalTerm::Mopup,       BlendPhase(eval_mopup(ctx, WHITE), ctx.phase), BlendPhase(eval_mopup(ctx, BLACK), ctx.phase));
	out.set(EvalTerm::Bishops,     BlendPhase(eval_bishops(ctx, WHITE), ctx.phase), BlendPhase(eval_bishops(ctx, BLACK), ctx.phase));
	out.set(EvalTerm::Castling,    BlendPhase(eval_castling(ctx, WHITE), ctx.phase), BlendPhase(eval_castling(ctx, BLACK), ctx.phase));
	out.set(EvalTerm::Mobility,    BlendPhase(eval_mobility(ctx, WHITE), ctx.phase), BlendPhase(eval_mobility(ctx, BLACK), ctx.phase));
	out.set(EvalTerm::Outposts,    BlendPhase(eval_outposts(ctx, WHITE), ctx.phase), BlendPhase(eval_outposts(ctx, BLACK), ctx.phase));
	out.set(EvalTerm::KingShelter, BlendPhase(coverWhite.shelter, ctx.phase), BlendPhase(coverBlack.shelter, ctx.phase));
	out.set(EvalTerm::KingStorm,   BlendPhase(coverWhite.storm, ctx.phase), BlendPhase(coverBlack.storm, ctx.phase));
	out.set(EvalTerm::KingFiles,   BlendPhase(coverWhite.files, ctx.phase), BlendPhase(coverBlack.files, ctx.phase));
	out.set(EvalTerm::KingAttack,  BlendPhase(eval_king_attack(ctx, WHITE), ctx.phase), BlendPhase(eval_king_attack(ctx, BLACK), ctx.phase));
	out.set(EvalTerm::Tempo,       white_to_move ? tempo : 0, white_to_move ? 0 : tempo);
	// clang-format on
	out.phase = ctx.phase;
	out.endgame_scale = ctx.endgame_scale;
	out.endgame_adjustment = adjustment;
	out.total = Evaluate(board);

	return out;
}
