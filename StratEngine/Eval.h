#pragma once

#include "PieceHelper.h"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iterator>
#include <span>
#include "defines.h"

class Board;

// Tapered evaluation.
//
// Game phase is a single integer in [0, MAX_GAME_PHASE] computed from the
// non-king, non-pawn material on the board: MAX_GAME_PHASE with a full set of
// pieces, 0 in a bare-pawn ending. Phase-sensitive terms produce a ScorePair
// instead of one number and are interpolated between the two endpoints by
// Evaluate(), which blends each term and sums the results (see the comment
// there for why per-term rather than once over the accumulated pair).
//
// Phase is based on piece counts, so it reflects remaining force rather than
// which side is ahead.
inline constexpr int MAX_GAME_PHASE = 24;

// Denominator of the endgame material scale: a score is worth
// scale/ENDGAME_SCALE_MAX of what material and position say it is. A scale of
// ENDGAME_SCALE_MAX leaves the score alone, and 0 makes it GameValues::Draw.
// Fixed point rather than a float so evaluation stays integer-exact and
// reproducible across builds, and a power of two so the division is cheap.
inline constexpr int ENDGAME_SCALE_MAX = 16;

// A phase-dependent score: `mg` applies at MAX_GAME_PHASE, `eg` at phase 0.
// A term with no phase sensitivity sets both to the same value, which makes it
// invariant under the blend.
struct ScorePair {
	int mg = 0;
	int eg = 0;

	constexpr ScorePair& operator+=(const ScorePair& rhs) noexcept
	{
		mg += rhs.mg;
		eg += rhs.eg;
		return *this;
	}
};

// Interpolate a ScorePair at the given phase. Exact at both endpoints:
// phase == MAX_GAME_PHASE yields mg, phase == 0 yields eg — an off-by-one here
// is the classic tapering bug, so both endpoints are asserted in EvalTests.
//
// Truncation toward zero is odd-symmetric ((-n)/d == -(n/d)). Terms are
// blended per color so breakdown rows show the addends used by Evaluate().
constexpr int BlendPhase(const ScorePair& s, int phase) noexcept
{
	return (s.mg * phase + s.eg * (MAX_GAME_PHASE - phase)) / MAX_GAME_PHASE;
}

// Dense index for the per-piece-type aggregates in EvalContext below. The
// pieces that get their attacks generated, in the order the generation loop
// visits them. Deliberately not ePiece or ePieceType: those are sparse
// (PAWN = 0, KNIGHT = 2, ... KING = 10, defines.h) and carry no count
// constant, so an array indexed by them would need eleven entries to hold
// four values.
enum eMobilePiece : std::uint8_t {
	MOB_KNIGHT = 0,
	MOB_BISHOP,
	MOB_ROOK,
	MOB_QUEEN,
	NUM_MOBILE_PIECES,
};

// What one pass over the knights, bishops, rooks and queens reduces to.
// Produced by Evaluator::ComputePieceAggregates() and carried in EvalContext
// below, so term functions can reuse the generated attack sets.
//
// Counts, never weighted scores: term functions own their weights.
//
// ALL ZERO when endgame_scale is 0 — no attacks are generated at all for a
// dead-drawn material class, because Evaluate() settles one without asking any
// term anything. Only Breakdown() can observe the difference, and only on a
// position that is drawn regardless.
struct PieceAggregates {
	// Per type, the sum over that color's pieces of (safe squares reached minus
	// MOBILITY_BASE_*) — exactly what eval_mobility multiplies by its per-type
	// weight. "Safe" is the mask eval_mobility documents: not our own pieces,
	// not covered by an enemy pawn.
	int mobility_count[NUM_COLORS][NUM_MOBILE_PIECES];
	// Pairs of that color's rooks that see each other along a rank or file with
	// nothing between, counted in the same loop that generates the
	// rook attacks so eval_rooks does not regenerate them.
	int connected_rook_pairs[NUM_COLORS];
	// Per type, how many of that color's pieces attack at least one square of
	// the ENEMY king zone (Evaluator::KingZone). One count per piece; the
	// squares themselves are zone_attacks below.
	int zone_attackers[NUM_COLORS][NUM_MOBILE_PIECES];
	// ENEMY king-zone squares this color attacks, counting OVERLAPS: a square
	// two pieces both hit contributes twice, which is the concentration signal
	// a union would throw away. Same four piece types as zone_attackers, so the
	// two aggregates always describe the same set of pieces -- pawns and the
	// king are in neither.
	int zone_attacks[NUM_COLORS];
};

// EvalContext — shared, per-call intermediates for Evaluator::Evaluate().
// Built once by Evaluator::BuildContext() as a plain stack local and passed
// by const reference into each term function; nothing in it is ever stored on
// Evaluator (see the Lazy SMP sharing-contract comment on its declaration).
// Everything here is already computed or trivially available from Board — this
// names shared work, it does not add any.
struct EvalContext {
	std::span<const BITBOARD> boards; // Board::GetBitBoards(), indexed by ePiece
	BITBOARD pawns[NUM_COLORS];       // boards[WHITE_PAWN] / boards[BLACK_PAWN]
	// boards[ALL_WHITE_PIECES] / boards[ALL_BLACK_PIECES]. Read by eval_mobility
	// to mask off squares occupied by the side's own pieces.
	BITBOARD occupied[NUM_COLORS];
	// Squares each color's pawns attack. Derived here rather than read from
	// Board, using the same file-masked shifts MoveGenerator::GeneratePawnCaptures
	// uses, so the two cannot disagree about what an edge-file pawn covers.
	// eval_mobility subtracts the enemy set because guarded squares are unsafe.
	BITBOARD pawn_attacks[NUM_COLORS];
	// NO_SQUARE for a color with no king. Consumers must check before using this
	// square: Board::GetFirstPiece's assert(mask != 0) is a Release no-op, so
	// calling it on an empty king bitboard silently reads past g_Eval_Bitboards.
	eSquare king_sq[NUM_COLORS];
	// Board::GetMaterialScore(color) — includes the king at 10000 cp
	// (g_iPieceValues, defines.h). That inclusion cancels in Evaluate()'s
	// final white-minus-black difference, so it is left as-is rather than
	// "fixed" here.
	int material[NUM_COLORS];
	// Game phase in [0, MAX_GAME_PHASE] from non-king, non-pawn piece counts.
	int phase;
	// True for the side that is mopping up, false for both otherwise —
	// i.e. pawnless, both kings present, a decisive lead, and no defending queen.
	// Computed in BuildContext so eval_mopup and eval_pst cannot
	// disagree about whether a position is a mop-up: eval_pst suppresses the
	// winner's king PST whenever eval_mopup pays for king placement. Both terms
	// use this shared condition.
	bool mopup_active[NUM_COLORS];
	// How much of the assembled score this position's material is worth, as a
	// numerator over ENDGAME_SCALE_MAX. Computed here for the same reason
	// mopup_active is: Evaluate() applies it and Breakdown() reports it, and a
	// breakdown reporting a scale the score was not computed with would be a
	// debugging tool that lies.
	int endgame_scale;
	// Board::castling_rights(), the CastlingRights bit flags. This is a FEN
	// field, so reading it keeps Evaluate() a pure function of the position --
	// which whether a side has actually castled is not, since no FEN records it.
	uint8_t castling_rights;

	// Reductions of the one non-pawn attack generation pass. All zero when
	// endgame_scale is 0 — see PieceAggregates.
	PieceAggregates attacks;
};

// One edit here and one matching set() in Breakdown() add a term everywhere the
// debugging breakdown is consumed. The catalogue checks below make an omitted,
// duplicated, reordered or unnamed entry a compile error.
enum class EvalTerm : std::uint8_t {
	// Board::GetMaterialScore(color), copied verbatim from EvalContext — so
	// king-inclusive (10000 cp per side; see EvalContext::material above).
	// Left unadjusted deliberately: a king-stripped display figure would be a
	// number no part of the evaluator computes. It cancels in white-minus-black,
	// so a consumer showing net contributions never has to account for it. This
	// is the documented home for that fact — which is why the UCI 'eval' output
	// does not restate it on every call.
	Material,
	Pawns,       // eval_pawns
	Rooks,       // eval_rooks (incl. connected rooks)
	Pst,         // eval_pst
	Mopup,       // eval_mopup
	Bishops,     // eval_bishops
	Castling,    // eval_castling
	Mobility,    // eval_mobility
	Outposts,    // eval_outposts
	KingShelter, // eval_king_pawn_cover, shelter
	KingStorm,   // eval_king_pawn_cover, storm
	KingFiles,   // eval_king_pawn_cover, file openness
	KingAttack,  // eval_king_attack
	Tempo,       // Evaluator::TempoBonus, in the side to move's column only
	COUNT,
};

inline constexpr std::size_t NUM_EVAL_TERMS = static_cast<std::size_t>(EvalTerm::COUNT);

struct EvalTermEntry {
	EvalTerm term;
	const char* name;
};

// Length is deduced so omission changes std::size(); entry i must describe term
// i so insertion and reordering cannot silently attach values to wrong labels.
inline constexpr EvalTermEntry EVAL_TERMS[] = {
    {EvalTerm::Material, "material"},     {EvalTerm::Pawns, "pawns"},
    {EvalTerm::Rooks, "rooks"},           {EvalTerm::Pst, "pst"},
    {EvalTerm::Mopup, "mopup"},           {EvalTerm::Bishops, "bishops"},
    {EvalTerm::Castling, "castling"},     {EvalTerm::Mobility, "mobility"},
    {EvalTerm::Outposts, "outposts"},     {EvalTerm::KingShelter, "shelter"},
    {EvalTerm::KingStorm, "storm"},       {EvalTerm::KingFiles, "kingfiles"},
    {EvalTerm::KingAttack, "kingattack"}, {EvalTerm::Tempo, "tempo"},
};

static_assert(std::size(EVAL_TERMS) == NUM_EVAL_TERMS, "every EvalTerm needs a catalogue entry");
static_assert(
    [] {
	    for (std::size_t i = 0; i < std::size(EVAL_TERMS); ++i) {
		    if (static_cast<std::size_t>(EVAL_TERMS[i].term) != i)
			    return false;
		    if (EVAL_TERMS[i].name == nullptr || EVAL_TERMS[i].name[0] == '\0')
			    return false;
	    }
	    return true;
    }(),
    "EVAL_TERMS must be in enum order with a non-empty name for each term");

// EvalBreakdown — per-term introspection output for the UCI 'eval' command.
// Produced by Evaluator::Breakdown(); read-only, never consulted by search.
//
// Every term is indexed by eColor, so a caller can show which side a term is
// actually acting on rather than only the net effect — the per-color split is
// usually the thing being debugged. The net contribution of a term is always
// white-minus-black, matching how Evaluate() combines them.
struct EvalBreakdown {
	static_assert(NUM_EVAL_TERMS <= 16, "EvalBreakdown population mask is too narrow");

	constexpr int at(EvalTerm term, eColor color) const noexcept
	{
		return terms_[static_cast<std::size_t>(term)][color];
	}

	constexpr int net(EvalTerm term) const noexcept { return at(term, WHITE) - at(term, BLACK); }

	constexpr void set(EvalTerm term, int white, int black) noexcept
	{
		const std::size_t index = static_cast<std::size_t>(term);
		terms_[index][WHITE] = white;
		terms_[index][BLACK] = black;
		populated_ = static_cast<std::uint16_t>(populated_ | (std::uint16_t{1} << index));
	}

	constexpr bool complete() const noexcept
	{
		return populated_ == static_cast<std::uint16_t>((std::uint32_t{1} << NUM_EVAL_TERMS) - 1U);
	}

	constexpr int white_pov() const noexcept
	{
		int sum = 0;
		for (const EvalTermEntry& entry : EVAL_TERMS)
			sum += net(entry.term);
		return sum + endgame_adjustment;
	}

	// Included because it is not derivable from the rows: it sets where between
	// the mg and eg endpoints every tapered term landed, and gates eval_mopup.
	int phase{};
	// The endgame material scale that was applied, over ENDGAME_SCALE_MAX.
	int endgame_scale{};
	// What that scale did to the score, white-POV: scaled minus unscaled, so a
	// consumer adds it to the summed rows and lands on `total`. Reported as one
	// net figure rather than spread across the per-color rows, which would make
	// every row a number no part of the evaluator computes; it is deliberately
	// not a catalogue entry for the same reason.
	int endgame_adjustment{};
	// Side-to-move-relative, exactly as Evaluate() returns it — this field is
	// Evaluate()'s return value, not a re-derivation of it. Material plus
	// every catalogued term, summed white-minus-black, reproduces it up to the
	// side-to-move sign; that identity is asserted in StratChessTests.
	int total{};

  private:
	int terms_[NUM_EVAL_TERMS][NUM_COLORS]{};
	// Value-independent completeness: a zero-valued term must still have been
	// deliberately populated. Search never constructs this debugging struct.
	std::uint16_t populated_{};
};

// Scores derived from the three files around a king.
// Separate ScorePairs rather than a sum: each is its own breakdown row and each
// is separately ablatable, because a regression in a mis-scaled shield table,
// one in an over-weighted storm table and one in an open-file penalty that
// double-counts shelter are corrected in completely different ways.
struct KingPawnCover {
	ScorePair shelter;
	ScorePair storm;
	ScorePair files;
};

// eval_pawns for one colour minus its blockade adjustment: everything in it is a function of
// the two pawn bitboards alone, which is what lets PawnCache store it under a pawn-only tag.
struct PawnStructure {
	int score = 0;     // doubled, isolated and backwards: phase-neutral
	int passed_mg = 0; // passer bonus sums, every passer scored as if unblocked
	int passed_eg = 0;
	BITBOARD passers = 0;
};

class PawnCache;

// Lazy SMP sharing contract: Evaluator holds no state that a search mutates.
// Its data members are read-only for the whole search, in exactly the way
// AIPerplex::tuning_ already is: dead_draw_score_ is written only by SetDrawScores()
// before any helper thread exists, and tempo_bonus_ only by construction, so
// AIPerplex changes it by replacing its evaluator in the idle-only SetTuning(). Everything else Evaluate()
// reads is its `const Board&` argument plus the read-only global tables in
// defines.h (g_Eval_Bitboards, g_bbFileMask, g_bbFileUpMask, g_bbFileDownMask
// — all `constexpr`/compile-time-initialized, no lazy/runtime init), and
// Evaluate() itself is `const`. A single Evaluator instance is therefore safe
// to share, unsynchronized, across every Lazy SMP helper thread's concurrent
// Evaluate() calls — no per-thread clone is needed. Calling SetDrawScores()
// while a search is running would NOT be safe, so it is private to AIPerplex,
// which calls it once in Search(), beside root_color_, before it snapshots the
// thread count. That is the whole of the write side during a search's setup.
// EvalContext does not change any of this: it is always a per-call stack local,
// never a member. The cached Evaluate(board, cache) keeps this true: the one mutable table is
// the caller's, one per search thread (ThreadData::pawn_cache), never Evaluator's.
// The same holds for Breakdown() and
// its EvalBreakdown result: also `const`, also per-call stack locals — though
// it is a debug path that no search thread calls.
class Evaluator {
  protected:
	static int GetPositionalScore(eSquare square, ePiece piece) noexcept
	{
		return g_Eval_Bitboards[piece >> 1][getEvalBoard(piece, square)];
	}
	// Maps a piece's board square to its PST lookup index. White uses the
	// square directly; Black needs a vertical mirror (rank r <-> rank 9 - r,
	// file unchanged) since every PST in defines.h is written from White's
	// point of view. `square ^ 56` is that vertical flip: given the board
	// layout in defines.h (a8 = 0 ... h1 = 63), XOR-ing with 56 (0b111000)
	// flips the three rank bits and leaves the three file bits untouched.
	static constexpr int getEvalBoard(ePiece piece, eSquare square) noexcept
	{
		return (PieceHelper::Color(piece) == eColor::BLACK) ? (square ^ 56) : square;
	}

  public:
	// Upper end of SearchTuning::tempo_bonus, which MAX_TERMS_PER_COLOUR relies on.
	static constexpr int MAX_TEMPO_BONUS = 100;

  private:
	// Bonuses and penalties for eval
	static constexpr short DOUBLED_PAWN_PENALTY = 10;
	static constexpr short ISOLATED_PAWN_PENALTY = 20;
	// Backwards pawn: behind every friendly pawn on adjacent files, with its stop
	// square attacked by an enemy pawn and undefended by a friendly pawn.
	static constexpr short BACKWARDS_PAWN_PENALTY = 5;
	// Passed pawn: no enemy pawn on its own or either adjacent file
	// ahead of it (g_bbPassedMask*, defines.h). The base bonus is scaled by rank
	// and by phase -- see PASSED_PAWN_RANK_SCALE and the eg endpoint below.
	static constexpr short PASSED_PAWN_BONUS = 20;
	// Passers are worth more as the endgame approaches: fewer pieces can blockade
	// or round them up, and the king can escort.
	static constexpr short PASSED_PAWN_BONUS_EG = 45;
	static constexpr short ROOK_ON_7TH_BONUS = 20;
	static constexpr short HALF_OPEN_FILE = 10;
	static constexpr short OPEN_FILE = 15;

	// Bishop pair. Worth more as the board opens, hence the higher
	// endgame endpoint. Requires bishops on OPPOSITE square colours, not merely
	// two bishops -- the term exists because the pair covers both colours.
	static constexpr short BISHOP_PAIR_BONUS_MG = 30;
	static constexpr short BISHOP_PAIR_BONUS_EG = 45;

	// Connected rooks: same rank or file with nothing between,
	// scored per connected pair. Halved in the endgame, where ROOK_ON_7TH_BONUS
	// already pays for the rook activity that matters most there.
	static constexpr short CONNECTED_ROOKS_BONUS_MG = 15;
	static constexpr short CONNECTED_ROOKS_BONUS_EG = 8;

	// Castling. Middlegame-only: in an endgame the king belongs in
	// the centre, and the endgame king PST already says so -- a flat bonus here
	// would fight it. Derived from castling rights plus king placement, never
	// from move history.
	static constexpr short CASTLING_DONE_BONUS = 25;
	static constexpr short CASTLING_LOST_PENALTY = 20;

	// Per-rank multiplier for the passed-pawn bonus, in 1/16ths, indexed by how
	// far the pawn has advanced from its side's point of view: [1] is its
	// starting rank, [6] is one step from promotion. A passer on the 7th is worth
	// several times one on the 3rd, and the shape matters as much as the
	// magnitude. [0] and [7] are the back and promotion ranks -- unreachable for
	// a pawn, present so the table is indexable by any rank without a bounds test
	// in the hot path.
	//
	// Kept separate from PASSED_PAWN_BONUS so shape and magnitude remain
	// independently adjustable.
	static constexpr short PASSED_PAWN_RANK_SCALE[8] = {8, 8, 10, 14, 20, 28, 32, 32};

	// A passer whose stop square is occupied by an enemy piece is not running
	// anywhere: it has to be dislodged first, and the blockader is usually well
	// placed. Scored at this fraction (in 1/16ths) of the normal bonus.
	static constexpr short PASSED_PAWN_BLOCKADED_SCALE = 8; // half

	// Minor-piece outposts: a knight or bishop standing on a square
	// a friendly pawn defends, with no enemy pawn left on an adjacent file ahead
	// of it. Indexed by the piece's RELATIVE RANK (1 = own back rank, 8 = the
	// enemy's), so the tables have nine entries and need no bounds test.
	//
	// Ranks 4-6 only. A supported minor on its own third rank is not an outpost,
	// and one on the 7th or 8th is usually near-trapped rather than dominant --
	// the PSTs and mobility already price both cases.
	//
	// The knight is paid more than the bishop because a knight's worth depends far
	// more on holding an advanced square nothing can chase it off; a bishop acts at
	// range from wherever it stands.
	//
	// Phase-neutral; the rank tables express the relative value of each outpost.
	static constexpr short OUTPOST_KNIGHT[9] = {0, 0, 0, 0, 15, 20, 25, 0, 0};
	static constexpr short OUTPOST_BISHOP[9] = {0, 0, 0, 0, 8, 12, 16, 0, 0};

	// Mobility: value of one reachable square, per piece
	// type. Weighted per type because an extra square is worth much less to a
	// queen -- which already has many -- than to a knight, and phase-split
	// because a rook's mobility matters more once files open in the endgame.
	//
	// The knight is worth MORE per square than the bishop, which looks backwards
	// until the counts are included: a bishop sees 7-13 squares to a knight's
	// 2-8, so equal per-square weights would hand the bishop roughly 2.5x the
	// total. g_iPieceValues rates both minors at 300, so that would be an
	// undeclared bishop premium stacking on BISHOP_PAIR_BONUS -- a material
	// change arriving as a side effect of a mobility weight.
	//
	// Mobility overlaps the PSTs, which already reward central placement. The
	// overlap is not marginal: a knight's mobility swing is comparable to its
	// entire PST range, so this roughly doubles the centralization gradient for
	// minors.
	static constexpr short MOBILITY_KNIGHT_MG = 4;
	static constexpr short MOBILITY_KNIGHT_EG = 4;
	static constexpr short MOBILITY_BISHOP_MG = 3;
	static constexpr short MOBILITY_BISHOP_EG = 3;
	static constexpr short MOBILITY_ROOK_MG = 2;
	static constexpr short MOBILITY_ROOK_EG = 4;
	static constexpr short MOBILITY_QUEEN_MG = 1;
	static constexpr short MOBILITY_QUEEN_EG = 2;

	// Square counts are measured against a typical count per piece type rather
	// than against zero, so the term is roughly zero-mean and a cramped piece is
	// penalised instead of merely under-rewarded.
	static constexpr short MOBILITY_BASE_KNIGHT = 4;
	static constexpr short MOBILITY_BASE_BISHOP = 7;
	static constexpr short MOBILITY_BASE_ROOK = 7;
	static constexpr short MOBILITY_BASE_QUEEN = 14;

	// King shelter and pawn storm. One scan over the king's own
	// file and its two neighbours produces both, so both are indexed the same
	// way:
	//
	//   [d] is the file's distance from the king's file, 0 or 1. Only two rows
	//       exist because only three files are scanned -- the king's own and
	//       one either side.
	//   [r] is the RELATIVE RANK of the nearest pawn on that file at or ahead
	//       of the king, from the DEFENDER's point of view: 1 is the defending
	//       side's back rank, 8 the enemy's. That is what lets one table serve
	//       both colours, and it is why the tables are not indexed by the
	//       pawn's distance from the king -- a pawn level with the king has
	//       distance 0, which would collide with the absence sentinel below,
	//       and "a pawn on its start square shelters best" stops being
	//       expressible the moment the king steps off its own back rank.
	//
	// INDEX 0 MEANS "NO SUCH PAWN ON THIS FILE", in both tables. It is
	// unambiguous because no pawn can stand on rank 1 or rank 8, so a real pawn
	// always indexes 2..7. Index [1] is the only unreachable entry -- [7] is a
	// real bucket (a White pawn on g7 in front of Kg1 reaches it), so it is not
	// unused padding.
	//
	// SHELTER is a bonus (a missing shield pawn is the negative entry at index
	// 0); STORM is a penalty magnitude, subtracted by the term. A storm pawn
	// directly blocked by our own shield pawn -- our nearest pawn on that file
	// standing at exactly r' - 1 -- is halved.
	//
	// Shelter, king-file openness and ISOLATED_PAWN_PENALTY can all respond to a
	// missing shield pawn. The table magnitudes account for that overlap.
	// clang-format off
	static constexpr short KING_SHELTER[2][8] = {
	    // r:   -   1    2    3    4   5   6   7
	    {      -9,  0,  15,  10,   5,  2,  0,  0}, // king's own file
	    {      -6,  0,  12,   8,   4,  2,  0,  0}, // adjacent files
	};
	static constexpr short KING_STORM[2][8] = {
	    // r':  -   1    2    3    4   5   6   7
	    {       0,  0,  15,  12,   7,  4,  1,  0}, // king's own file
	    {       0,  0,  12,   9,   6,  3,  1,  0}, // adjacent files
	};
	// clang-format on

	// King-file openness, indexed by the same [d] as the tables
	// above. Half-open means WE have no pawn anywhere on the file; open means
	// neither side has. Whole-file and pawns-only, which is deliberately NOT
	// eval_rooks' forward-span-for-own-pawns asymmetry: what this prices is a
	// lane an enemy rook can use, and that is a whole-file property. See
	// eval_king_pawn_cover.
	static constexpr short KING_FILE_HALF_OPEN[2] = {6, 3};
	static constexpr short KING_FILE_OPEN[2] = {11, 6};

	// Attack pressure on the king zone. Weights per attacking piece
	// type, indexed by the same dense eMobilePiece index as the aggregates, plus
	// one weight per attacked zone square. Those two are the whole of the danger
	// count; the counts come from ComputePieceAggregates and the curve they feed
	// is in eval_king_attack.
	// clang-format off
	static constexpr short KING_ATTACK_WEIGHT[NUM_MOBILE_PIECES] = {
	    2, // knight
	    2, // bishop
	    3, // rook
	    5, // queen
	};
	// clang-format on
	static constexpr short KING_ZONE_SQUARE_WEIGHT = 1;

	// The quadratic's divisor and ceiling keep this term commensurate with the
	// pawn-cover contributions.
	static constexpr int KING_DANGER_DIVISOR = 16;
	static constexpr int KING_DANGER_CAP = 120;
	// An arithmetic bound on the squaring, not a tuning knob: the cap above
	// binds from a danger of 44 upward, far below this. It is here so the
	// multiplication is bounded by the CODE rather than by the current weights,
	// which a retune can change without anyone rechecking the arithmetic.
	static constexpr int KING_DANGER_MAX = 512;
	static_assert(KING_DANGER_MAX < 46341, "KING_DANGER_MAX squared must fit in an int");
	static_assert(KING_DANGER_MAX * KING_DANGER_MAX / KING_DANGER_DIVISOR >= KING_DANGER_CAP,
	              "The clamp binds before the cap -- the cap is then unreachable and not the ceiling");
	static_assert(std::ranges::min(KING_ATTACK_WEIGHT) >= 0 && KING_ZONE_SQUARE_WEIGHT >= 0,
	              "A negative danger weight makes the penalty non-monotone in the attack it measures");

	// The largest magnitude one colour's combined king-safety contribution can
	// reach at the middlegame endpoint, in either direction. Absolute and per
	// colour, not an average: three files each able to hit its table extreme at
	// once, plus a fully capped attack. The attack term only ever penalises, so
	// it enters the worst case and not the best one.
	//
	// Derived from the tables rather than stated beside them, so a retune that
	// outgrows the declared bound fails to compile. EvalTermTests asserts the
	// same bound over the eval corpus, which is what catches a bound that is
	// arithmetically right and wrong about which entries are reachable.
	static constexpr int KING_PAWN_COVER_WORST =
	    -(std::ranges::min(KING_SHELTER[0]) + 2 * std::ranges::min(KING_SHELTER[1])) +
	    (std::ranges::max(KING_STORM[0]) + 2 * std::ranges::max(KING_STORM[1])) +
	    (KING_FILE_OPEN[0] + 2 * KING_FILE_OPEN[1]);
	static constexpr int KING_SAFETY_WORST_PENALTY = KING_PAWN_COVER_WORST + KING_DANGER_CAP;
	static constexpr int KING_SAFETY_BEST_BONUS =
	    std::ranges::max(KING_SHELTER[0]) + 2 * std::ranges::max(KING_SHELTER[1]);
	static constexpr int KING_SAFETY_MAX_PENALTY = std::max(KING_SAFETY_WORST_PENALTY, KING_SAFETY_BEST_BONUS);

	// KING_SAFETY_MAX_PENALTY bounds the positive direction by the shelter
	// extremum alone, which is only correct while the storm and king-file entries
	// are penalty MAGNITUDES. A negative one among them would turn that sub-term
	// into a bonus and step outside the declared bound without failing anything
	// below, so the sign is asserted rather than assumed.
	static_assert(std::ranges::min(KING_STORM[0]) >= 0 && std::ranges::min(KING_STORM[1]) >= 0 &&
	                  KING_FILE_OPEN[0] >= 0 && KING_FILE_OPEN[1] >= 0 && KING_FILE_HALF_OPEN[0] >= 0 &&
	                  KING_FILE_HALF_OPEN[1] >= 0,
	              "Storm and king-file entries are penalty magnitudes -- a negative one breaks the bound below");

	// One colour's swing is bounded here; the swing BETWEEN the two sides is
	// twice it, so this ceiling still permits a king-safety difference above a
	// minor piece. It is a tripwire against a retune going an order of magnitude
	// wrong, not a claim that the term cannot decide a game.
	static_assert(KING_SAFETY_MAX_PENALTY < 300, "King safety outweighs a piece per colour -- rescale the tables");

	// PawnCache stores eval_pawns' parts and each cover sub-term as int16_t. Eight pawns a side
	// bound every sum. The two cover bounds are magnitudes -- the worst penalty and the best
	// bonus -- and each sub-term lies within them, so both signs fit.
	static_assert(8 * (DOUBLED_PAWN_PENALTY + ISOLATED_PAWN_PENALTY + BACKWARDS_PAWN_PENALTY) <= INT16_MAX &&
	                  8 * std::max(PASSED_PAWN_BONUS, PASSED_PAWN_BONUS_EG) * std::ranges::max(PASSED_PAWN_RANK_SCALE) /
	                          16 <=
	                      INT16_MAX &&
	                  std::ranges::min(PASSED_PAWN_RANK_SCALE) >= 0 && KING_PAWN_COVER_WORST <= INT16_MAX &&
	                  KING_SAFETY_BEST_BONUS <= INT16_MAX,
	              "a PawnCache field no longer fits int16_t");

	// Mop-up evaluation for won pawnless endgames.
	// Gated on: pawnless + decisive material lead. Rewards pushing the losing
	// king to the edge/corner and closing the distance between the two kings.
	//
	// Mop-up is a hard gate rather than a blended term: it is a
	// special case for pawnless decisive endings, not a smoothly-scaling
	// positional idea, and fading it in at half strength mid-game would be
	// meaningless.
	//
	// The gate excludes a defending queen because it can check the winner's king
	// away from the corner indefinitely and prevent the mop-up plan from finishing.
	// The phase value alone cannot express this condition: a lone queen has phase 4.
	// The defender may hold other material, and KQQ vs K still qualifies regardless
	// of how much material the winning side has.
	//
	// Mop-up suppresses the winner's king PST while it rewards moving toward the
	// cornered king, avoiding a conflicting centralization bonus.
	static constexpr short MOPUP_MATERIAL_THRESHOLD = 400; // min material lead (cp) before mop-up applies
	static constexpr short MOPUP_CMD_WEIGHT = 10;          // weight on losing king's center-manhattan-distance
	static constexpr short MOPUP_KINGDIST_WEIGHT = 4;   // weight on (MOPUP_MAX_KING_DISTANCE - king-to-king distance)
	static constexpr short MOPUP_MAX_KING_DISTANCE = 7; // max Chebyshev distance on an 8x8 board

	// Bishop and knight mate only in a corner of the BISHOP's colour, so for that
	// one class the centre-distance component above is replaced by this one. A
	// separate name, not a reuse of MOPUP_CMD_WEIGHT, because the two are not the
	// same knob: a centre-distance retune must not silently move the corner target.
	// It matches that weight, and the score remains bounded below pruning and
	// futility margins.
	static constexpr short MOPUP_KBN_CORNER_WEIGHT = 10;

	// Two things that are the same number on an 8x8 board: the largest Manhattan
	// distance from any square to the nearer of two diagonally opposite corners,
	// and the file+rank sum along the diagonal joining the other two. One constant
	// serves both because MatingCornerProximity() below is the difference of
	// exactly those two quantities.
	static constexpr short MOPUP_MAX_CORNER_DISTANCE = 7;

	// Game-phase weights per piece. Summed over BOTH colors, so a
	// full set of pieces gives 2*(2*1 + 2*1 + 2*2 + 1*4) = 24 = MAX_GAME_PHASE.
	// Pawns and kings contribute nothing: pawns are present throughout and
	// kings always, so neither carries information about how far the game has
	// progressed.
	static constexpr short PHASE_KNIGHT = 1;
	static constexpr short PHASE_BISHOP = 1;
	static constexpr short PHASE_ROOK = 2;
	static constexpr short PHASE_QUEEN = 4;

	// Pawnless rook endings, as numerators over ENDGAME_SCALE_MAX.
	//
	// Unlike the classes scaled to zero, none of these is drawn by material:
	// they are drawn by tendency, which is why they are scaled rather than
	// clamped. That distinction is the whole reason for a fractional scale — a
	// clamp would throw away the versions of the ending that do convert, while a
	// factor still leaves the search preferring the better one. They are
	// therefore ordinary strength parameters, retained, adjusted or dropped on
	// match evidence, where the exact-draw classes ship on the rules of chess.
	//
	// The extra minor rarely produces more than a stalemate trick against a rook
	// that is free to give itself up for it, hence the heavy discount. A rook
	// against a bare minor is a different case and gets a light one: it is
	// drawish taken as a whole, but the subset where the evaluation already
	// claims a real advantage converts most of the time, and that subset is
	// exactly the one a scale acts on. Discounting it hard would be reading the
	// aggregate number as if it applied to the positions it does not describe.
	//
	// Rook against rook inverts that reasoning and so takes the heavy discount:
	// material is level, the whole score is positional, and the band a scale acts
	// on is the low one, which is the band that never converts. It is discounted
	// rather than zeroed because the class is left by winning the rook, and a zero
	// removes the king- and rook-activity ordering that steers toward the position
	// where the defence breaks. The scale truncates toward zero, so what survives
	// is that ordering, coarsened into plateaus — not a smooth gradient.
	//
	// A scale of any kind is load-bearing outside this file: it multiplies the
	// score instead of adding to it, which is what quiescence's delta and SEE
	// pruning both assume it cannot do. AIPerplex::quiescence() disables both
	// near a scaled class, keyed on piece count rather than on the class list.
	//
	// That keying rests on a property of every fractional class below, which is stated here
	// because this is where it would be broken: EVERY SCALED CLASS LEAVES ITS
	// SMALLER SIDE AT MOST TWO MEN. Recognising one whose smaller side holds
	// three or more silently defeats MATERIAL_PRUNING_MIN_PIECES, and that
	// threshold must be raised in the same change. Rook against rook sits exactly
	// on that bound at two men a side, so there is no headroom left in it.
	static constexpr short ROOK_AND_MINOR_VS_ROOK_SCALE = 4;
	static constexpr short ROOK_VS_MINOR_SCALE = 12;
	static constexpr short ROOK_VS_ROOK_SCALE = 4;

	// Opposite-coloured bishops, one each, with one or two pawns against none.
	// One pawn is a draw unless the defence is out of play; two split passers
	// can overload the bishop, so they keep more. Strength parameters like the
	// rook classes above. The defender's K+B is two men, exactly on that bound,
	// which is why a defender pawn keeps a position out of the class.
	static constexpr short OPPOSITE_BISHOPS_ONE_PAWN_SCALE = 4;
	static constexpr short OPPOSITE_BISHOPS_TWO_PAWNS_SCALE = 8;

	// A static score never reaches the mate band (GameValues::Mate_Threshold, defines.h): the TT and
	// every pruning guard read |score| >= Mate_Threshold as "mate", and store() asserts it of its
	// static_eval. This bounds the CODE, not typical positions, so a retune that outgrows it fails to
	// compile. A white-POV score is (material + terms) of one colour minus the other's; the kings'
	// 10000 cancels, which is why this covers positions with both kings (a kingless board never
	// reaches the search; see EvalContext::king_sq).
	//
	// Material: pawns promote, so a side's 16 men reach at most nine queens, two rooks, two bishops
	// and two knights. The terms below are each bounded per colour over those men, with loose
	// per-man counts: the margin to the band is thousands of centipawns. The endgame scale only
	// shrinks a score; the dead-draw return (draw score, contempt capped at 100) bypasses the sum.
	static constexpr int MAX_MATERIAL_NO_KING = 9 * g_iPieceValues[QUEEN >> 1] + 2 * g_iPieceValues[ROOK >> 1] +
	                                            2 * g_iPieceValues[BISHOP >> 1] + 2 * g_iPieceValues[KNIGHT >> 1];
	static constexpr int MAX_PST_ENTRY = [] {
		int largest = 0;
		for (const auto& table : g_Eval_Bitboards)
			for (const int entry : table)
				largest = std::max(largest, entry < 0 ? -entry : entry);
		return largest;
	}();
	static constexpr int MAX_MOBILITY_WEIGHT =
	    std::max({MOBILITY_KNIGHT_MG, MOBILITY_KNIGHT_EG, MOBILITY_BISHOP_MG, MOBILITY_BISHOP_EG, MOBILITY_ROOK_MG,
	              MOBILITY_ROOK_EG, MOBILITY_QUEEN_MG, MOBILITY_QUEEN_EG});
	static constexpr int MAX_MOP_UP =
	    // 6 is the largest centre-Manhattan distance (a corner: 3 + 3).
	    std::max(MOPUP_CMD_WEIGHT * 6, MOPUP_KBN_CORNER_WEIGHT* MOPUP_MAX_CORNER_DISTANCE) +
	    MOPUP_KINGDIST_WEIGHT * MOPUP_MAX_KING_DISTANCE;
	static constexpr int MAX_TERMS_PER_COLOUR =
	    16 * MAX_PST_ENTRY              // eval_pst, every man (king included)
	    + 15 * 27 * MAX_MOBILITY_WEIGHT // eval_mobility: <= 27 squares per piece, either sign
	    + 8 * (DOUBLED_PAWN_PENALTY + ISOLATED_PAWN_PENALTY + BACKWARDS_PAWN_PENALTY +
	           std::max(PASSED_PAWN_BONUS, PASSED_PAWN_BONUS_EG) * std::ranges::max(PASSED_PAWN_RANK_SCALE) / 16) +
	    10 * (OPEN_FILE + ROOK_ON_7TH_BONUS)                                // eval_rooks: ten rooks at most
	    + 45 * std::max(CONNECTED_ROOKS_BONUS_MG, CONNECTED_ROOKS_BONUS_EG) // every pair of them connected
	    + std::max(BISHOP_PAIR_BONUS_MG, BISHOP_PAIR_BONUS_EG) +
	    15 * std::max(std::ranges::max(OUTPOST_KNIGHT), std::ranges::max(OUTPOST_BISHOP)) // eval_outposts
	    + std::max(CASTLING_DONE_BONUS, CASTLING_LOST_PENALTY) + MAX_MOP_UP + KING_SAFETY_MAX_PENALTY + MAX_TEMPO_BONUS;
	// MAX_TERMS_PER_COLOUR lists the catalogue's terms by hand: a new EvalTerm needs a bound added to it.
	static_assert(NUM_EVAL_TERMS == 14, "extend MAX_TERMS_PER_COLOUR for the new term");
	static_assert(MAX_MATERIAL_NO_KING + 2 * MAX_TERMS_PER_COLOUR < GameValues::Mate_Threshold,
	              "A static score could reach the mate band -- the TT and the pruning guards would read it as a mate");

	// Distance helpers for mop-up scoring — plain grid math, orientation-independent
	// (works the same whether the square belongs to White or Black).
	static constexpr int CenterAxisDistance(int coord) noexcept { return (coord <= 3) ? (3 - coord) : (coord - 4); }
	static constexpr int CenterManhattanDistance(eSquare square) noexcept
	{
		return CenterAxisDistance(File(square)) + CenterAxisDistance(Rank(square));
	}
	static constexpr int AbsDiff(int a, int b) noexcept { return (a > b) ? (a - b) : (b - a); }

	// How close a square is to the nearer of the two corners a bishop of this
	// colour can mate in: MOPUP_MAX_CORNER_DISTANCE minus the Manhattan distance to
	// that corner, so 7 on a mating corner and 0 on the two corners where no mate
	// exists. The identity is what makes the one absolute difference enough —
	// min(s, 14 - s) == 7 - |s - 7| for s = file + rank, and min(7 + t, 7 - t) ==
	// 7 - |t| for t = file - rank.
	//
	// A dark-squared bishop mates on a1/h8, where file and rank differ most; a
	// light-squared one on a8/h1, where their sum is furthest from 7. Getting that
	// pairing backwards drives the king to the corner where no mate exists, and a
	// colour mirror cannot see it — the eval tests fix the polarity directly.
	static constexpr int MatingCornerProximity(eSquare square, bool bishopIsDark) noexcept
	{
		const int file = File(square);
		const int rank = Rank(square);
		return bishopIsDark ? AbsDiff(file, rank) : AbsDiff(file + rank, MOPUP_MAX_CORNER_DISTANCE);
	}

	// The anchor of the king's safety zone: the king's own square pulled onto
	// the b..g files and off the two outermost rows.
	//
	// BOTH clamps are load-bearing. The FILE clamp is what makes everything
	// keyed on the zone constant-width: without it a king stepping g1->h1 loses
	// a third of its surroundings, every count taken over them drops, and
	// retreating into the corner reads as safer. The RANK clamp keeps the 3x3
	// block around the anchor wholly on the board, so it is always exactly nine
	// squares.
	//
	// Kg1, Kh1 and Kg2 all anchor on g2 and are therefore treated identically,
	// which is the point.
	static constexpr eSquare KingZoneAnchor(eSquare kingSq) noexcept
	{
		return static_cast<eSquare>(std::clamp(Rank(kingSq), 1, 6) * ONE_ROW + std::clamp(File(kingSq), 1, 6));
	}

	// The king's safety zone: the 3x3 block around that anchor, plus the same
	// block shifted one rank in `color`'s forward direction. g_bbKingMoves is
	// the eight-square ring WITHOUT its centre, hence the explicit centre bit.
	//
	// Twelve squares everywhere except where the forward rank falls off the
	// board -- a king on its own 7th or 8th rank -- where it is nine. That
	// exception is left standing rather than clamped away: a king on the enemy
	// back rank has nothing in front of it, and inventing squares for it would
	// be worse than a smaller zone. The anchor's rank clamp is what keeps the
	// 3x3 block itself always exactly nine squares.
	//
	// Note what the smaller zone does downstream: fewer squares to attack means
	// strictly less measured danger, so an advanced king reads as marginally
	// safer. The shelter, storm and open-file terms still price such a king --
	// that far up it has no pawn cover left -- and the alternative is inventing
	// squares that are not there.
	//
	// Forward is DECREASING square index for White (a8 = 0 ... h1 = 63), so the
	// shifts read backwards from the colours they serve.
	static constexpr BITBOARD KingZone(eSquare kingSq, eColor color) noexcept
	{
		const eSquare anchor = KingZoneAnchor(kingSq);
		const BITBOARD block = g_bbKingMoves[anchor] | (UNIT << anchor);
		return block | ((color == WHITE) ? (block >> ONE_ROW) : (block << ONE_ROW));
	}

	// A square's rank from `color`'s point of view: 1 is that colour's back
	// rank, 8 the enemy's. The board's own Rank() is 0 = rank 8 ... 7 = rank 1,
	// i.e. White's forward direction is DECREASING. See KING_SHELTER.
	static constexpr int RelativeRank(eSquare square, eColor color) noexcept
	{
		const int row = Rank(square);
		return (color == WHITE) ? (8 - row) : (row + 1);
	}
	static constexpr int KingDistance(eSquare a, eSquare b) noexcept
	{
		const int fileDiff = AbsDiff(File(a), File(b));
		const int rankDiff = AbsDiff(Rank(a), Rank(b));
		return std::max(fileDiff, rankDiff);
	}

	// Builds the EvalContext Evaluate() and every term function read from —
	// the one construction site, so phase detection and the rest of the
	// context's fields can't drift out of sync between production and the
	// term-level test fixture (StratChessTests/EvalTestFixture.h) that also
	// calls this.
	static EvalContext BuildContext(const Board& board) noexcept;

	// Generates every non-pawn piece's attack set once and reduces it to counts.
	// Called by BuildContext, and only when endgame_scale is nonzero.
	//
	// One pass because more than one term needs the same attack sets: mobility
	// counts them, eval_rooks needs the rook attacks for connected rooks, and king
	// safety needs all of them. Generating them per term costs one PEXT lookup
	// per slider per consumer.
	//
	// Takes the bitboards it reads rather than the half-built EvalContext, and
	// returns its result rather than writing through a reference: that is what
	// lets the optimizer keep the whole pass in registers.
	static PieceAggregates ComputePieceAggregates(std::span<const BITBOARD> boards, BITBOARD whitePawnAttacks,
	                                              BITBOARD blackPawnAttacks,
	                                              const eSquare (&kingSq)[NUM_COLORS]) noexcept;

	// Recognises material configurations that are worth less than they weigh.
	// Returns a numerator over ENDGAME_SCALE_MAX; 0 is a dead draw.
	//
	// Piece counts decide every class but two. It is not a tablebase and
	// does not judge pawn races; the wrong-coloured-bishop fortress also reads the
	// defending king's square, and opposite-coloured bishops their square colours.
	static int EndgameScale(std::span<const BITBOARD> boards) noexcept;

	// The pawns-on-the-board branch of the classifier for a bare defending king.
	static int WrongBishopFortress(std::span<const BITBOARD> boards) noexcept;

	// The pawns-on-the-board branch when each side holds a bishop.
	static int OppositeBishopsScale(std::span<const BITBOARD> boards) noexcept;

	// The pawnless-with-rooks branch of the classifier. Split out because it is
	// the one branch that has to count both sides' pieces, and inlining it into
	// EndgameScale would put those counts textually in front of the early-outs
	// that exist to avoid them.
	static int PawnlessRookScale(std::span<const BITBOARD> boards) noexcept;

	// Applies a scale to a white-POV score. Split out so Evaluate() and
	// Breakdown() cannot hold two versions of the arithmetic.
	static constexpr int ApplyEndgameScale(int white_pov, int scale) noexcept
	{
		// Integer division truncates toward zero, so this is odd-symmetric:
		// scaling the mirror of a position still yields the mirror of its
		// score, which is what keeps the color-symmetry property intact.
		return (scale == ENDGAME_SCALE_MAX) ? white_pov : (white_pov * scale) / ENDGAME_SCALE_MAX;
	}

	// Material plus every blended term, summed white-minus-black and unscaled. A null cache
	// computes every term directly; otherwise the pawn terms come through it.
	static int RawWhitePov(const EvalContext& ctx, PawnCache* cache = nullptr) noexcept;

	// The shared body of both Evaluate() overloads.
	int EvaluateImpl(const Board& board, PawnCache* cache) const noexcept;

	// Both colours' pawn and pawn-cover terms through the cache: one probe, a miss refilling
	// the pawn part, and a cover reused only while its king has not moved.
	static void CachedPawnTerms(const EvalContext& ctx, PawnCache& cache, ScorePair (&pawns)[NUM_COLORS],
	                            KingPawnCover (&cover)[NUM_COLORS]) noexcept;

	// eval_pawns is these two: the pawn-only structure, then the blockade replay.
	static PawnStructure eval_pawn_structure(const EvalContext& ctx, eColor color) noexcept;
	static ScorePair ApplyBlockade(const PawnStructure& s, BITBOARD enemy_occupied, eColor color) noexcept;
	// One passer's bonus at a rank scale, unblocked or blockaded. The one place either
	// is computed, so the structure pass and the replay cannot drift apart.
	static constexpr ScorePair PasserBonus(int scale, bool blockaded) noexcept
	{
		if (blockaded)
			scale = scale * PASSED_PAWN_BLOCKADED_SCALE / 16;
		return ScorePair{PASSED_PAWN_BONUS * scale / 16, PASSED_PAWN_BONUS_EG * scale / 16};
	}

	// Per-term evaluation functions. Each returns
	// only the named term's contribution for one color; Evaluate() sums the
	// terms itself, so no term touches a shared accumulator and no term reads
	// state another term writes — each is a pure function of EvalContext.
	// Plain int addition, so summation order cannot change the result.
	static ScorePair eval_pawns(const EvalContext& ctx, eColor color) noexcept;
	static ScorePair eval_rooks(const EvalContext& ctx, eColor color) noexcept;
	static ScorePair eval_pst(const EvalContext& ctx, eColor color) noexcept;
	static ScorePair eval_mopup(const EvalContext& ctx, eColor color) noexcept;
	static ScorePair eval_bishops(const EvalContext& ctx, eColor color) noexcept;
	static ScorePair eval_castling(const EvalContext& ctx, eColor color) noexcept;
	static ScorePair eval_mobility(const EvalContext& ctx, eColor color) noexcept;
	static ScorePair eval_outposts(const EvalContext& ctx, eColor color) noexcept;
	// The one exception to the ScorePair signature above: all three king-safety
	// contributions fall out of a single scan over the king's three files, and
	// rescanning them to keep three identical signatures cost measurable nps for
	// nothing. They stay separate all the way to their own breakdown rows.
	static KingPawnCover eval_king_pawn_cover(const EvalContext& ctx, eColor color) noexcept;
	// False where eval_king_pawn_cover is exactly zero without a scan: a kingless board
	// (default-constructed or failed-parse only) or phase 0, where its mg-only result blends
	// to 0. Shared with the cached path, which must skip the cover on the same condition.
	static constexpr bool HasKingPawnCover(const EvalContext& ctx, eColor color) noexcept
	{
		return ctx.king_sq[color] != NO_SQUARE && ctx.phase != 0;
	}
	static ScorePair eval_king_attack(const EvalContext& ctx, eColor color) noexcept;

	// The danger curve as a pure function of the weighted count that feeds it,
	// split out so a monotonicity sweep can drive it directly instead of hunting
	// for positions that happen to produce each input.
	//
	// Every weight is non-negative and every count is a population count, so a
	// negative `danger` is unreachable today. The lower clamp is kept anyway:
	// it is what makes monotonicity a property of THIS function rather than of
	// its callers: a later term contributing a safety BONUS would otherwise be
	// squared straight back into a penalty.
	static constexpr int KingDangerPenalty(int danger) noexcept
	{
		const int clamped = std::clamp(danger, 0, KING_DANGER_MAX);
		return std::clamp(clamped * clamped / KING_DANGER_DIVISOR, 0, KING_DANGER_CAP);
	}

  public:
	// `tempo_bonus` is SearchTuning::tempo_bonus; 0 scores without the term.
	explicit Evaluator(int tempo_bonus = 0) noexcept : tempo_bonus_(tempo_bonus)
	{
		assert(tempo_bonus >= 0 && tempo_bonus <= MAX_TEMPO_BONUS);
	}

	int Evaluate(const Board& board) const noexcept;
	// Identical result for every position and any prior cache content; the pawn terms are
	// served from `cache` where it holds them. The search's overload.
	int Evaluate(const Board& board, PawnCache& cache) const noexcept;

  private:
	friend class AIPerplex;

	// What Evaluate() returns for a position it settles as drawn without computing
	// a single term, per side to move. Search sets both to contempt-tinted values so
	// a dead ending is no more attractive than a repetition; every other caller
	// leaves them at the GameValues::Draw they default to.
	//
	// Per side to move rather than one value because the score Evaluate() returns is
	// side-to-move-relative, and a draw is a small loss for the side the engine is
	// playing and a small gain for its opponent. The evaluator is told the two
	// numbers and never learns which colour that is.
	//
	// PRIVATE, with AIPerplex the only writer, because the whole safety argument is
	// "written before any helper thread exists and read-only thereafter" — and that
	// is a property of the ONE call site in Search(), not of this function. Left
	// public it would be an ordinary setter that any future caller could reach from
	// anywhere, including mid-search, where it is a data race. The compiler enforces
	// what would otherwise be a comment.
	//
	// It is read on the existing endgame_scale == 0 branch, avoiding a check on
	// every evaluation.
	void SetDrawScores(int white_to_move, int black_to_move) noexcept
	{
		dead_draw_score_[WHITE] = white_to_move;
		dead_draw_score_[BLACK] = black_to_move;
	}

  public:
	// Per-term introspection for the UCI 'eval' command. Reports what the
	// catalogued term functions above contribute, per color, for one position;
	// changes nothing and is never called from search.
	//
	// This is the only member made public for the breakdown: BuildContext and
	// the eval_* term functions stay private.
	//
	// The rows come from the same BuildContext + eval_* calls Evaluate() makes
	// — never a parallel computation — and `total` is Evaluate()'s own return
	// value rather than a restatement of its side-to-move sign flip. That
	// costs a second BuildContext per call, which is free on a path invoked
	// once per interactive command.
	EvalBreakdown Breakdown(const Board& board) const noexcept;

#ifdef STRAT_ENABLE_TEST_ACCESS
	// Retains raw-term, helper and draw-score test access beyond the public Breakdown.
	// Activated by STRAT_ENABLE_TEST_ACCESS in the CMake test target, never in production.
	friend struct EvaluatorTestFixture;
#endif

  private:
	// What being on move is worth at this phase, before the endgame scale. Tapered
	// because the move is worth little in an endgame, and in a zugzwang less than nothing.
	constexpr int TempoBonus(int phase) const noexcept { return BlendPhase({.mg = tempo_bonus_, .eg = 0}, phase); }
	// The same in White's point of view, as Evaluate() and Breakdown() both add it.
	constexpr int TempoWhitePov(int phase, bool white_to_move) const noexcept
	{
		return white_to_move ? TempoBonus(phase) : -TempoBonus(phase);
	}

	int tempo_bonus_;
	// Read on the endgame_scale == 0 branch of
	// Evaluate(), written only by SetDrawScores() — see the sharing contract above
	// for why that is still safe to share across Lazy SMP threads.
	int dead_draw_score_[NUM_COLORS] = {GameValues::Draw, GameValues::Draw};
};
