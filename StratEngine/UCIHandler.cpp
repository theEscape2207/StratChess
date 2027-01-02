// This is an independent project of an individual developer. Dear PVS-Studio, please check it.

// PVS-Studio Static Code Analyzer for C, C++ and C#: http://www.viva64.com
#include "Common.h"
#include "UCIHandler.h"
#include "AIPerplex.h"
#include "MoveFormatter.h"
#include "MoveGenerator.h"
#include "Nnue.h"
#include "StrengthLimit.h"
#include "SearchTuningSchema.h"
#include "Syzygy.h"
#include "Board.h"
#include "Tools/Perft.h"
#include "Eval.h"
#include "defines.h"
#include "Utils/Logger.h"
#include "Version.h"
#ifdef _WIN32
#	include <process.h>
#else
#	include <unistd.h>
#endif

namespace {
	constexpr unsigned UCI_DEFAULT_DEPTH = 20;

	// Same bound the 'perft' CLI subcommand enforces, so a mistyped depth cannot
	// start a run that will never finish.
	constexpr int PERFT_MAX_DEPTH = 10;
} // namespace

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

namespace {
	Move find_replay_move(std::string_view token, const Board& board)
	{
		const Move parsed = MoveFormatter::FromUCI(token, board);
		if (parsed.is_null())
			return Move{};

		MoveList moves;
		MoveGenerator::ComputeLegalMoves(board, moves);
		for (const Move& move : moves) {
			if (move == parsed) {
				return move;
			}
		}
		return Move{};
	}

	// Per-iteration and final info lines share score formatting so they cannot disagree.
	std::string format_uci_score(int cp)
	{
		const bool is_mate = std::abs(cp) >= GameValues::Mate_Threshold;
		if (is_mate) {
			const int plies = GameValues::Mate - std::abs(cp);
			const int mate_n = (plies + 1) / 2;
			return "mate " + std::to_string(cp > 0 ? mate_n : -mate_n);
		}
		return "cp " + std::to_string(cp);
	}

	// Every info line shows its full PV; an empty one means no move, which UCI spells 0000.
	std::string format_uci_pv(const std::vector<Move>& pv)
	{
		if (pv.empty())
			return "0000";
		std::string result;
		for (size_t i = 0; i < pv.size(); ++i) {
			if (i)
				result += ' ';
			result += MoveFormatter::ToUCI(pv[i]);
		}
		return result;
	}

	// What every line of one block shares: a ranked set is one iteration, so its lines report one
	// depth and one set of counts.
	struct InfoCounts {
		int depth = 0;
		int seldepth = 0;
		int64_t nodes = 0;
		int hashfull = 0;
		int64_t tbhits = 0;
		std::chrono::milliseconds elapsed{0};
	};

	// The iteration and final lines, in the UCI field order; `multipv` 0 prints no multipv field.
	// seldepth is clamped to depth: a search whose every line ends early (mate, draw) never enters a
	// frame at ply depth. nps divides by at least 1 ms so a sub-millisecond search reports a finite rate.
	// tbhits only appears when a table answered, and after time: Run-Bench.ps1 matches the fields up to it.
	std::string format_uci_info(const InfoCounts& counts, int multipv, int score, const std::vector<Move>& pv)
	{
		const int64_t nps = counts.nodes * 1000 / std::max<int64_t>(counts.elapsed.count(), 1);
		std::string line = "info depth " + std::to_string(counts.depth) + " seldepth " +
		                   std::to_string(std::max(counts.seldepth, counts.depth));
		if (multipv > 0)
			line += " multipv " + std::to_string(multipv);
		line += " score " + format_uci_score(score) + " nodes " + std::to_string(counts.nodes) + " nps " +
		        std::to_string(nps) + " hashfull " + std::to_string(counts.hashfull) + " time " +
		        std::to_string(counts.elapsed.count());
		if (counts.tbhits > 0)
			line += " tbhits " + std::to_string(counts.tbhits);
		return line + " pv " + format_uci_pv(pv);
	}

	// One block: rank 1, then each alternative as rank 2..k, each with its own score and full line.
	// `tag_ranks` is the configured MultiPV > 1. At N = 1 no line carries a multipv
	// field, so single-PV output and every script that parses it are unchanged; at N > 1 every line
	// does, even when rank 1 is all there is to print. Each line is its own send, so the input thread
	// may answer between two ranks: a client assembles a set by depth + multipv.
	void send_ranked_info(UciWriter& writer, bool tag_ranks, const InfoCounts& counts, int score,
	                      const std::vector<Move>& pv, std::span<const RootLine> alternatives)
	{
		assert((tag_ranks || alternatives.empty()) && "alternatives from a MultiPV 1 search");
		writer.send(format_uci_info(counts, tag_ranks ? 1 : 0, score, pv));
		int rank = 2;
		for (const RootLine& line : alternatives)
			writer.send(format_uci_info(counts, rank++, line.score, line.pv));
	}

	// The first user N - 1 alternatives: a limited search ranks more moves than the user asked to see.
	std::span<const RootLine> shown_alternatives(std::span<const RootLine> alternatives, unsigned user_multipv)
	{
		return alternatives.first(std::min<size_t>(alternatives.size(), user_multipv - 1));
	}

	// What a limited search's pick needs on the launch thread, captured by value in cmd_go.
	struct StrengthPick {
		double level = 0.0;
		uint64_t seed = 0;
	};

	// The ranked set in reported order: rank 1, then the alternatives. A strength pick swaps into rank 1,
	// so the final block's multipv 1 is the line played, with its own score and PV, and bestmove stays
	// that line's move. No alternatives (one legal move, the first-depth fallback, an emergency move, a
	// terminal root) means no pick.
	std::vector<RootLine> reported_ranks(const SearchResult& result, const std::optional<StrengthPick>& strength)
	{
		std::vector<RootLine> ranks;
		ranks.reserve(result.alternatives.size() + 1);
		ranks.push_back({result.best_move, result.best_score, result.pv});
		ranks.insert(ranks.end(), result.alternatives.begin(), result.alternatives.end());
		if (strength && ranks.size() > 1) {
			std::vector<int> scores;
			scores.reserve(ranks.size());
			for (const RootLine& line : ranks)
				scores.push_back(line.score);
			std::swap(ranks.front(), ranks[StrengthLimit::pick(scores, strength->level, strength->seed)]);
		}
		return ranks;
	}
} // namespace

void UciHandler::send(std::string_view msg) const { writer_->send(msg); }

namespace {
	int current_process_id()
	{
#ifdef _WIN32
		return _getpid();
#else
		return static_cast<int>(getpid());
#endif
	}
} // namespace

std::string UciHandler::DefaultCommandLogPath()
{
	return "logs/uci_commands_" + std::to_string(current_process_id()) + ".log";
}

bool UciHandler::EnableCommandLog(const std::string& filename)
{
	command_log_ = Engine::Logger::CreateUciCommandLogger(filename);
	return command_log_ != nullptr;
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

AIPerplexConfig UciHandler::DefaultSearchConfig()
{
	AIPerplexConfig config;
	config.default_depth = UCI_DEFAULT_DEPTH;
	config.default_time = std::chrono::seconds(15);
	config.verbose_logging = false;
	return config;
}

UciHandler::UciHandler(const AIPerplexConfig& config, std::shared_ptr<UciWriter> writer,
                       std::filesystem::path tables_folder)
    : ai_(std::make_unique<AIPerplex>(config)), writer_(writer ? std::move(writer) : std::make_shared<UciWriter>()),
      user_tuning_(config.tuning), tables_folder_(std::move(tables_folder))
{
	board_.SetDefaultBoard();
}

// Joined here rather than left to ai_'s destructor, so no member is destroyed while a launch runs.
UciHandler::~UciHandler() { ai_->StopAndWait(); }

// ---------------------------------------------------------------------------
// Command implementations
// ---------------------------------------------------------------------------

namespace {
	// Measurement contract version. Bump ONLY when something changes what a reported
	// measurement means — what counts as a node, which trees are included, what nps is
	// computed from. Two bench tables are comparable only if this matches; a run that
	// reports no contract at all predates the split and counted main-tree nodes only.
	// This is not a build id and not an engine version: refactors and strength changes
	// leave it alone, because they do not change what the numbers mean. The engine version
	// is Version.h's EngineVersion().
	//
	//   1 — UCI 'nodes' is the main tree plus the quiescence tree, both counted in
	//       MOVE EDGES, so the two sum with nothing counted twice. pvs() also counted moves
	//       DoMove() rejects as illegal and moves frontier futility skips.
	//   2 — Both trees count only legal move edges actually searched. Still NOT a
	//       complete census of nodes visited, and the gaps are unmeasured: null-move edges
	//       and LMR/PV re-searches of an already-counted edge belong to neither column.
	constexpr int MEASUREMENT_CONTRACT = 2;
} // namespace

void UciHandler::cmd_uci()
{
	send("id name StratChess " + std::string(EngineVersion()));
	send("id author Thees");
	send("option name Threads type spin default 1 min 1 max " + std::to_string(AIPerplex::MAX_THREADS));
	// Hash budgets TT entry bytes. Arbitrary values round down to a power-of-two
	// bucket count; the exact fits are the powers of two from 1 to 1024, which
	// the 192 default and the 1536 cap are not.
	send("option name Hash type spin default " + std::to_string(AIPerplex::DEFAULT_HASH_MB) + " min " +
	     std::to_string(AIPerplex::MIN_HASH_MB) + " max " + std::to_string(AIPerplex::MAX_HASH_MB));
	send("option name MultiPV type spin default 1 min 1 max " + std::to_string(AIPerplex::MAX_MULTIPV));
	send("option name UCI_LimitStrength type check default false");
	send("option name UCI_Elo type spin default " + std::to_string(StrengthLimit::kMinElo) + " min " +
	     std::to_string(StrengthLimit::kMinElo) + " max " + std::to_string(StrengthLimit::kMaxElo));
	send("option name SyzygyPath type string default <empty>");
	for (const auto& option : SearchTuningSchema::UciOptionLines())
		send(option);
	// After uciok, not inside the block: the spec's reply to 'uci' is id + option + uciok,
	// and an 'info' line among them is out of spec even though GUIs tolerate it.
	send("uciok");
	send("info string benchcontract " + std::to_string(MEASUREMENT_CONTRACT));
	// Here rather than at process start, where the output would precede 'uci', or at the first 'go', where
	// the disk work would run on the clock. Once only, and never under a search, which may be probing.
	if (std::exchange(automatic_tables_due_, false) && !ai_->IsSearching())
		send_tables_report(Syzygy::LoadFolder(tables_folder_));
}

void UciHandler::cmd_isready() { send("readyok"); }

void UciHandler::cmd_ucinewgame()
{
	ai_->StopAndWait();
	ai_->StartNewGame();

	board_.SetDefaultBoard();
}

namespace {
	// Column layout for the per-term breakdown table. The
	// widths are shared by the header, the rules and every row so the columns line
	// up, and are named here rather than repeated as literals in each format call.
	constexpr int EVAL_TERM_COL = 11; // term name, left-aligned
	constexpr int EVAL_VALUE_COL = 7; // each of white / black / net, right-aligned
	// Total printed width of one row: the term column, the first '|', then three
	// value columns of which the last two are each preceded by " |". The 'sum'
	// line is right-aligned to this so its figure lands under the net column.
	constexpr int EVAL_TABLE_WIDTH = EVAL_TERM_COL + 1 + EVAL_VALUE_COL + 2 * (2 + EVAL_VALUE_COL);

	// Right-align `text` in a field of `width`; returns it unpadded if it is
	// already wider, so an implausibly large score widens the table rather than
	// being truncated into a wrong number.
	std::string pad_left(const std::string& text, int width)
	{
		const int fill = width - static_cast<int>(text.size());
		return (fill > 0) ? std::string(static_cast<size_t>(fill), ' ') + text : text;
	}

	std::string pad_right(const std::string& text, int width)
	{
		const int fill = width - static_cast<int>(text.size());
		return (fill > 0) ? text + std::string(static_cast<size_t>(fill), ' ') : text;
	}

	// One table row: "<name> | <white> | <black> | <net>", with net always
	// white-minus-black — the direction in which Evaluate() combines the two.
	std::string eval_term_row(const char* name, int white, int black)
	{
		return pad_right(name, EVAL_TERM_COL) + "|" + pad_left(std::to_string(white), EVAL_VALUE_COL) + " |" +
		       pad_left(std::to_string(black), EVAL_VALUE_COL) + " |" +
		       pad_left(std::to_string(white - black), EVAL_VALUE_COL);
	}

	// A row that exists only in the net column. The endgame scale applies to the
	// white-minus-black score rather than to either side's pieces, so there is
	// no white or black figure to print — a dash says that, where a 0 would read
	// as a term that happened to score nothing.
	std::string eval_net_row(const char* name, int net)
	{
		return pad_right(name, EVAL_TERM_COL) + "|" + pad_left("-", EVAL_VALUE_COL) + " |" +
		       pad_left("-", EVAL_VALUE_COL) + " |" + pad_left(std::to_string(net), EVAL_VALUE_COL);
	}
} // namespace

// Prints the static evaluation of the current position (board_), as set up
// by the last 'position' command (startpos default if none has run yet).
// Not a search response: no 'info'/'bestmove' output, so a GUI cannot
// mistake this for one.
//
// It is the evaluation the search would use, before correction history and with
// draws worth 0 whatever the contempt: the classical one with its term table, or the
// network's score under a label naming it, since no term table adds up to that score.
//
// Two total lines are printed because the engine's score is side-to-move-
// relative (positive = good for whoever moves next) and that sign convention
// is the single most confusing thing about reading this engine's output. The
// White-POV line removes any need to mentally flip the sign when Black is to
// move.
void UciHandler::cmd_eval()
{
	if (refuse_without_position("eval")) {
		return;
	}
	// The search's tuning, not user_tuning_: limiting turns the network off.
	const SearchTuning& tuning = ai_->Tuning();
	int score = 0;
	if (tuning.nnue_enabled) {
		send("evaluation: network");
		score = Evaluator::FromNetwork(board_, Nnue::EvaluateReference(board_), tuning.nnue_scale, GameValues::Draw);
	} else {
		score = send_eval_breakdown();
	}

	const bool white_to_move = (board_.GetCurrentColor() == WHITE);
	const int white_pov = white_to_move ? score : -score;

	send("static eval: " + std::to_string(score) + " cp (" + (white_to_move ? "White" : "Black") +
	     " to move; positive favours the side to move)");
	send("white pov: " + std::to_string(white_pov) + " cp");
}

// Prints the classical evaluation's term table and returns its score for the side to move.
//
// The total and term table come from one Evaluator::Breakdown() call, so the
// printed score and rows describe the same evaluation of the same position.
int UciHandler::send_eval_breakdown()
{
	const EvalBreakdown terms = eval_.Breakdown(board_);
	const std::string rule = std::string(static_cast<size_t>(EVAL_TERM_COL), '-') + "+" +
	                         std::string(static_cast<size_t>(EVAL_VALUE_COL) + 1, '-') + "+" +
	                         std::string(static_cast<size_t>(EVAL_VALUE_COL) + 1, '-') + "+" +
	                         std::string(static_cast<size_t>(EVAL_VALUE_COL), '-');

	send(pad_right("term", EVAL_TERM_COL) + "|" + pad_left("white", EVAL_VALUE_COL) + " |" +
	     pad_left("black", EVAL_VALUE_COL) + " |" + pad_left("net", EVAL_VALUE_COL));
	send(rule);
	// The material row is king-inclusive (10000 cp per side) because it is
	// EvalContext::material verbatim — see EvalTerm::Material in Eval.h.
	// It cancels in the net column. Documented there rather than printed on
	// every invocation: it is a fixed property of the evaluator, not
	// information about the position being examined.
	for (const EvalTermEntry& entry : EVAL_TERMS)
		send(eval_term_row(entry.name, terms.at(entry.term, WHITE), terms.at(entry.term, BLACK)));
	send(eval_net_row("endgame", terms.endgame_adjustment));
	send(rule);

	// The sum of the net column. It must equal the 'white pov' line below;
	// both are printed so a drift between the terms and Evaluate() is
	// visible on inspection, and asserted on in StratChessTests.
	const int net_sum = terms.white_pov();
	const std::string sum_label = "sum (white pov)";
	send(sum_label + pad_left(std::to_string(net_sum), EVAL_TABLE_WIDTH - static_cast<int>(sum_label.size())));

	// Phase rather than a stage name: how far through the taper a
	// position sits is what actually explains the pst row.
	send("phase: " + std::to_string(terms.phase) + "/" + std::to_string(MAX_GAME_PHASE));

	// Printed alongside phase for the same reason: it is not derivable from
	// the rows, and it is what explains the endgame row above them.
	send("endgame scale: " + std::to_string(terms.endgame_scale) + "/" + std::to_string(ENDGAME_SCALE_MAX));

	return terms.total;
}

void UciHandler::cmd_position(std::string_view line)
{
	// A running search holds its own copy of the root, so this could not corrupt it. Refused anyway:
	// a position sent mid-search is a protocol violation, and accepting it silently would pair the
	// pending bestmove with a board the client has already replaced. The client now believes that
	// position is loaded, so nothing is searchable until it sends one that is accepted.
	if (refuse_while_searching("position")) {
		position_valid_ = false;
		return;
	}
	// Every early return below is a rejection; only reaching the end makes the position searchable.
	position_valid_ = false;
	if (line.find("startpos") != std::string_view::npos) {
		board_.SetDefaultBoard();
	} else {
		const auto fen_pos = line.find("fen ");
		if (fen_pos != std::string_view::npos) {
			const auto fen_start = fen_pos + 4;
			const auto moves_pos = line.find(" moves", fen_start);
			const std::string fen = (moves_pos != std::string_view::npos)
			                            ? std::string(line.substr(fen_start, moves_pos - fen_start))
			                            : std::string(line.substr(fen_start));

			// A rejected FEN is reported in `info string`, the error channel UCI has, and go and eval
			// refuse until the next accepted position. The board still resets to the starting position
			// rather than keeping the previous one, for perft, which stays exempt: the same rejected FEN
			// then gives the same counts whatever was loaded before, and Run-PerftCheck.ps1 classifies
			// rejections by exactly those start-position counts. The move list below is not replayed:
			// it describes a position that was never established.
			std::vector<std::string> repairs;
			if (!board_.SetupFromFEN(fen, repairs)) {
				send("info string position: rejected FEN, board reset to the starting position");
				board_.SetDefaultBoard();
				return;
			}
			// A FEN that parsed can still have had metadata repaired (an en-passant square with
			// no pawn behind it, castling rights with no rook to back them). spdlog is off in
			// UCI mode, so this is the only channel that tells the client its position was not
			// applied verbatim.
			for (const auto& repair : repairs) {
				send("info string position: " + repair);
			}
		} else {
			send("info string position: no startpos or fen, position not applied");
			return;
		}
	}

	// Apply move list if present
	const auto moves_pos = line.find("moves ");
	if (moves_pos != std::string_view::npos) {
		Board replay = board_;
		const std::string moves_str(line.substr(moves_pos + 6));
		std::istringstream ss(moves_str);
		std::string token;
		size_t moveCount = 0;
		while (ss >> token) {
			// Same all-or-nothing transaction as an illegal token below: a move list past the
			// longest possible game (GameState.h) describes no real game, so board_ is left
			// untouched rather than replaying a prefix of it.
			if (++moveCount > MAX_UCI_REPLAY_PLIES) {
				send("info string position: move list too long (> " + std::to_string(MAX_UCI_REPLAY_PLIES) +
				     " plies), move list not applied");
				return;
			}
			const Move move = find_replay_move(token, replay);
			if (move.is_null() || !replay.DoMove(move)) {
				// A position move list is one transaction: later tokens describe a
				// continuation of every earlier token, so a bad token invalidates all of it.
				send("info string position: illegal move '" + token + "', move list not applied");
				return;
			}
			// After every move, not once after the loop: the repetition identity is settled per
			// position, and state_history_ holds only MAX_PLY entries, so a longer replay would
			// write out of bounds.
			replay.CommitPosition();
		}
		board_ = std::move(replay);
	}
	position_valid_ = true;
}

SearchLimits UciHandler::search_limits_for(const GoParams& p, eColor side_to_move) noexcept
{
	SearchLimits limits;
	if (p.movetime > 0) {
		limits.movetime = std::chrono::milliseconds(p.movetime);
	} else if (p.wtime > 0 || p.btime > 0) {
		const bool white = (side_to_move == WHITE);
		limits.clock = ClockInfo{std::chrono::milliseconds(white ? p.wtime : p.btime),
		                         std::chrono::milliseconds(white ? p.winc : p.binc), p.movestogo};
	} else if (!p.infinite && p.depth <= 0 && p.nodes <= 0) {
		// No constraints at all — apply a safe fallback. A node budget counts as a
		// constraint: 'go nodes N' must stop on N nodes, not 10 seconds before it.
		limits.movetime = std::chrono::seconds(10);
	}
	if (p.nodes > 0)
		limits.nodes = p.nodes;
	limits.infinite = p.infinite;
	// 'go nodes N' means search N nodes, so it must not inherit the default depth
	// cap — that would silently stop a large budget at UCI_DEFAULT_DEPTH instead.
	// It takes the same generous cap as 'infinite', leaving the node budget as the
	// operative limit. An explicit 'depth' still wins over both.
	const bool node_bounded = p.nodes > 0;
	limits.depth = (p.depth > 0)
	                   ? std::optional<int>(p.depth)
	                   : std::optional<int>((p.infinite || node_bounded) ? 50 : static_cast<int>(UCI_DEFAULT_DEPTH));
	return limits;
}

void UciHandler::cmd_go(std::string_view line)
{
	// A search still running sends its bestmove first, as StartAsync would make it, so a refusal's
	// bestmove below never overtakes it: bestmoves keep the order of the go commands.
	ai_->StopAndWait();
	// Answered at once, with UCI's null move, so a client waiting for bestmove is never left hanging.
	if (refuse_without_position("go")) {
		send("bestmove 0000");
		return;
	}
	const GoParams params = parse_go(line);
	SearchLimits limits = search_limits_for(params, board_.GetCurrentColor());

	// Read here, never from the search thread, and captured by value: setoption is refused mid-search,
	// but a previous search's completion can still run after IsSearching() clears. The user's N decides
	// what prints; while limiting the search ranks at least StrengthLimit::kMinMultiPV.
	const unsigned user_multipv = user_multipv_;
	const bool tag_ranks = user_multipv > 1;
	std::optional<StrengthPick> strength;
	if (limit_strength_) {
		const double level = StrengthLimit::level_for_elo(uci_elo_);
		// Stop at the pick depth: once the pick is made nothing after it changes the move, so searching
		// on (as Stockfish does) only burns the clock. 'go infinite' is analysis, not play, and is not
		// capped; its pick uses whatever set the search ends on.
		if (!params.infinite) {
			const int depth = StrengthLimit::pick_depth(level);
			limits.depth = std::min(limits.depth.value_or(depth), depth);
		}
		strength = StrengthPick{.level = level, .seed = strength_rng_()};
	}

	IterationObserver observer = [writer = writer_, tag_ranks, user_multipv](const IterationInfo& iter) {
		send_ranked_info(*writer, tag_ranks,
		                 {iter.depth, iter.seldepth, iter.nodes, iter.hashfull, iter.tbhits, iter.elapsed}, iter.score,
		                 iter.pv, shown_alternatives(iter.alternatives, user_multipv));
	};

	// IsSearching() is true once this returns, so a command arriving immediately after 'go' is
	// refused, and false before the handler runs, so the 'position' a client sends the instant it
	// reads bestmove is accepted. The callbacks hold the writer by shared_ptr, so their validity on
	// the search thread does not depend on the handler's destruction order.
	ai_->StartAsync(board_, limits, std::move(observer),
	                [writer = writer_, tag_ranks, user_multipv, strength](const SearchResult& result) {
		                const std::vector<RootLine> ranks = reported_ranks(result, strength);
		                const RootLine& played = ranks.front();

		                // 'nodes' covers both trees rather than the main tree alone, which is what the
		                // protocol means and what keeps the client's nps from charging quiescence work to
		                // the clock without counting it. See MEASUREMENT_CONTRACT for the unit.
		                // The whole accepted set again, with the final totals, so the last block before bestmove is
		                // complete on its own; its rank 1 is the move played.
		                send_ranked_info(
		                    *writer, tag_ranks,
		                    {result.depth_completed, result.seldepth, result.nodes_searched + result.qnodes_searched,
		                     result.hashfull, result.tbhits, result.elapsed},
		                    played.score, played.pv, shown_alternatives(std::span(ranks).subspan(1), user_multipv));

		                // The split, as an 'info string' so GUIs and match runners ignore it: without it a
		                // change that relocates work between the trees looks like one that simply got slower.
		                // The two must sum to 'nodes' above -- Run-Bench.ps1 refuses a run if they
		                // do not. 'main' not 'pv' because pvs() searches PV and non-PV nodes alike.
		                writer->send("info string treenodes main " + std::to_string(result.nodes_searched) + " qs " +
		                             std::to_string(result.qnodes_searched));

		                // Trigger counters; each feature decides its own wording and whether it prints.
		                result.telemetry.append_info(
		                    [&writer](const std::string& payload) { writer->send("info string " + payload); });

		                writer->send("bestmove " +
		                             (played.move.is_null() ? std::string("0000") : MoveFormatter::ToUCI(played.move)));
	                });
}

// UCI has no error channel, so the refusal goes out as 'info string' -- the
// convention every GUI records in its engine log. Stdout only, deliberately:
// stdout IS the protocol channel here, so a stderr copy would just duplicate
// the line for anyone merging the two streams, and land it out of order
// because stderr is unbuffered.
bool UciHandler::refuse_without_position(std::string_view command)
{
	if (position_valid_) {
		return false;
	}
	send("info string " + std::string(command) + ": no valid position");
	return true;
}

// The command is refused rather than honoured: abandoning a running search on a
// protocol violation would discard work the client did ask for, and a
// conforming GUI never sends these mid-search anyway.
bool UciHandler::refuse_while_searching(std::string_view command)
{
	if (!ai_->IsSearching()) {
		return false;
	}
	send("info string " + std::string(command) + ": ignored, a search is in progress -- send 'stop' first");
	return true;
}

// "perft <depth>" and "go perft <depth>": node counts per root move for the
// current position, in the divide format every UCI perft harness parses --
// "e2e4: 600" per move, then the total.
//
// Stops and joins first: a running search's completion handler would otherwise still be able to
// interleave 'info'/'bestmove' lines into this multi-line divide transcript. Per-line atomicity
// does not prevent that -- it only keeps each individual line whole.
void UciHandler::cmd_perft(std::string_view line)
{
	ai_->StopAndWait();

	// Depth is the last whitespace-separated token; anything unparseable, out of
	// range, or missing is ignored in keeping with the UCI convention for
	// malformed input.
	std::istringstream iss{std::string(line)};
	std::string token;
	int depth = -1;
	while (iss >> token) {
		if (token == "perft" || token == "go")
			continue;
		try {
			depth = std::stoi(token);
		} catch (const std::exception&) {
			return;
		}
	}

	if (depth < 0 || depth > PERFT_MAX_DEPTH)
		return;

	Testing::Perft::divide(board_, depth, [this](std::string_view l) { send(l); });
}

// Joins, so bestmove is out when this returns.
void UciHandler::cmd_stop() { ai_->StopAndWait(); }

void UciHandler::cmd_setoption(std::string_view line)
{
	// Every supported option changes state a search reads, the process-wide tablebases included, so all
	// are idle-only.
	if (refuse_while_searching("setoption")) {
		return;
	}
	// Minimal UCI 'setoption' parser — recognizes:
	//   setoption name Threads value N
	//   setoption name Hash value N
	//   setoption name MultiPV value N
	//   setoption name UCI_LimitStrength value true|false
	//   setoption name UCI_Elo value N
	//   setoption name SyzygyPath value <directories>|none|<empty>
	//   setoption name <tuning option> value V   (SearchTuning.def's UCI names)
	// An unknown option name, or a malformed/missing Threads, Hash, MultiPV or UCI_Elo value, is
	// silently ignored (standard UCI convention — same as unknown top-level
	// commands in run()). Names are case-sensitive and match exactly as
	// advertised (the UCI spec leaves case open; Stockfish ignores it).
	const auto trim = [](std::string_view s) {
		const size_t b = s.find_first_not_of(" \t");
		if (b == std::string_view::npos)
			return std::string_view{};
		const size_t e = s.find_last_not_of(" \t");
		return s.substr(b, e - b + 1);
	};

	const auto name_pos = line.find("name");
	if (name_pos == std::string_view::npos)
		return;

	const auto value_pos = line.find("value");
	const std::string_view name =
	    trim((value_pos != std::string_view::npos) ? line.substr(name_pos + 4, value_pos - (name_pos + 4))
	                                               : line.substr(name_pos + 4));
	const std::string_view value =
	    value_pos == std::string_view::npos ? std::string_view{} : trim(line.substr(value_pos + 5));

	if (name == "UCI_LimitStrength") {
		set_limit_strength(value);
		return;
	}
	if (name == "SyzygyPath") {
		set_syzygy_path(value);
		return;
	}
	if (name != "Threads" && name != "Hash" && name != "MultiPV" && name != "UCI_Elo") {
		set_tuning_option(name, value);
		return;
	}
	if (value.empty())
		return;
	for (const char c : value) {
		if (c < '0' || c > '9')
			return; // non-numeric — ignore malformed value
	}

	// Saturated rather than narrowed, so a huge value reaches each option's own cap on every platform
	// (unsigned long is 32 bits on Windows, 64 on LP64).
	unsigned n = 0;
	try {
		n = static_cast<unsigned>(
		    std::min<unsigned long long>(std::stoull(std::string(value)), std::numeric_limits<unsigned>::max()));
	} catch (...) {
		return; // past unsigned long long — ignore
	}

	if (name == "Threads") {
		ai_->SetThreads(n);
		return;
	}
	if (name == "MultiPV") {
		user_multipv_ = std::clamp(n, 1u, AIPerplex::MAX_MULTIPV);
		apply_multipv();
		return;
	}
	if (name == "UCI_Elo") {
		uci_elo_ = static_cast<int>(std::clamp(n, static_cast<unsigned>(StrengthLimit::kMinElo),
		                                       static_cast<unsigned>(StrengthLimit::kMaxElo)));
		return;
	}

	// IsSearching() can clear before bestmove, but only after Search() has joined
	// helper threads and returned, so an accepted replacement has no concurrent
	// transposition-table reader.
	const auto result = ai_->SetHash(n);
	if (!result.success) {
		send("info string hash " + std::to_string(result.requested_mb) +
		     " MiB not applied; previous configuration retained");
		return;
	}

	send("info string hash " + std::to_string(result.entry_mb) + " MiB (" + std::to_string(result.bucket_count) +
	     " buckets)");
}

// Empty means automatic, not off: Cute Chess, Scid vs PC and others send the advertised default back although
// the user never touched it, so an empty value cannot be told from an unset one. `none` is off. A GUI's own
// "disable" or a cleared field therefore restores the automatic folder. A directory called none is ./none.
void UciHandler::set_syzygy_path(std::string_view value)
{
	automatic_tables_due_ = false;
	if (value == "none") {
		(void)Syzygy::SetPath("");
		send("info string SyzygyPath: none, tablebases are off");
		return;
	}
	if (!value.empty() && value != "<empty>") {
		send_tables_report(Syzygy::SetPath(value));
		return;
	}
	send_tables_report(Syzygy::LoadFolder(tables_folder_));
	if (!Syzygy::Enabled())
		send("info string SyzygyPath: empty, tablebases are off");
}

void UciHandler::send_tables_report(const Syzygy::LoadReport& report)
{
	for (const std::string& message : report.messages)
		send("info string SyzygyPath: " + message);
}

// UCI defines a check option's values as exactly 'true' and 'false'.
void UciHandler::set_limit_strength(std::string_view value)
{
	if (value != "true" && value != "false") {
		send("info string UCI_LimitStrength: value must be true or false; previous value retained");
		return;
	}
	limit_strength_ = value == "true";
	// Perfect endgames would contradict the UCI_Elo calibration.
	ai_->SetUseTablebases(!limit_strength_);
	apply_multipv();
	apply_strength_tuning();
}

// The one place the strength limit overrides the user's tuning: razoring, ProbCut and LMR at PV nodes are
// off while limiting, and reverse futility keeps its calibrated margin. At a fixed pick depth the features, or a
// smaller margin, gain no plies and only keep their misses, and the UCI_Elo calibration was measured without them.
// The non-pawn correction keeps the weight tuned on the classical evaluation, which limiting plays.
// The network is off too: the calibration was measured with the classical evaluation, and a stronger one would raise
// every level. So the classical evaluation cannot be removed before UCI_Elo is recalibrated on the network.
SearchTuning UciHandler::effective_tuning(SearchTuning tuning) const
{
	if (limit_strength_) {
		tuning.razoring_enabled = false;
		tuning.probcut_enabled = false;
		tuning.lmr_pv_nodes_enabled = false;
		tuning.nnue_enabled = false;
		tuning.reverse_futility_margin = StrengthLimit::kReverseFutilityMargin;
		tuning.correction_history_non_pawn_weight = StrengthLimit::kCorrectionHistoryNonPawnWeight;
	}
	return tuning;
}

// Run when UCI_LimitStrength changes; set_tuning_option() applies the same override to every option.
// Both are idle-only. A change clears the TT, as any SetTuning() does; the toggle is rare.
void UciHandler::apply_strength_tuning()
{
	const SearchTuning tuning = effective_tuning(user_tuning_);
	if (tuning == ai_->Tuning())
		return;
	[[maybe_unused]] const auto error = ai_->SetTuning(tuning);
	assert(!error);
}

// Recomputed whenever MultiPV or UCI_LimitStrength changes. Both are idle-only, so the search never
// sees the value move.
void UciHandler::apply_multipv()
{
	ai_->SetMultiPV(limit_strength_ ? std::max(user_multipv_, StrengthLimit::kMinMultiPV) : user_multipv_);
}

// A recognised tuning option reports whether it was applied; any other name stays silent.
void UciHandler::set_tuning_option(std::string_view name, std::string_view value)
{
	// Parsed against the user's own tuning, then the strength override applied: an overridden option
	// set while limiting is kept for when limiting stops.
	SearchTuning candidate = user_tuning_;
	auto error = SearchTuningSchema::ParseUci(name, value, candidate);
	if (!error)
		error = ai_->SetTuning(effective_tuning(candidate));
	if (!error) {
		user_tuning_ = candidate;
		send("info string " + std::string(name) + " " + std::string(value));
		return;
	}
	if (error->code == SearchTuningSchema::TuningError::Code::UnknownSetting)
		return;
	send("info string " + std::string(name) + " not applied: " + error->message + "; previous value retained");
}

UciHandler::GoParams UciHandler::parse_go(std::string_view line)
{
	GoParams p;
	const std::string line_str(line);
	std::istringstream ss(line_str);
	std::string token;
	while (ss >> token) {
		if (token == "wtime") {
			ss >> p.wtime;
		} else if (token == "btime") {
			ss >> p.btime;
		} else if (token == "winc") {
			ss >> p.winc;
		} else if (token == "binc") {
			ss >> p.binc;
		} else if (token == "movestogo") {
			ss >> p.movestogo;
		} else if (token == "depth") {
			ss >> p.depth;
		} else if (token == "movetime") {
			ss >> p.movetime;
		} else if (token == "nodes") {
			ss >> p.nodes;
		} else if (token == "infinite") {
			p.infinite = true;
		}
	}
	return p;
}

// ---------------------------------------------------------------------------
// Main loop
// ---------------------------------------------------------------------------

bool UciHandler::dispatch(std::string_view line)
{
	// Logged BEFORE the command runs. The case this exists for is a command that hangs or crashes
	// the engine, and a line written afterwards is never written at all. The sink flushes per line
	// for the same reason. Never stdout — see Logger::CreateUciCommandLogger.
	if (command_log_)
		command_log_->debug(">> {}", line);

	if (line == "uci") {
		cmd_uci();
	} else if (line == "isready") {
		cmd_isready();
	} else if (line == "ucinewgame") {
		cmd_ucinewgame();
	} else if (line == "eval") {
		cmd_eval();
	} else if (line.starts_with("position")) {
		cmd_position(line);
	}
	// Both spellings, and both before the bare 'go': "go perft" would
	// otherwise be parsed as a search whose unknown tokens are skipped.
	else if (line.starts_with("go perft") || line.starts_with("perft")) {
		cmd_perft(line);
	} else if (line.starts_with("go")) {
		cmd_go(line);
	} else if (line.starts_with("setoption")) {
		cmd_setoption(line);
	} else if (line == "stop") {
		cmd_stop();
	} else if (line == "quit") {
		cmd_stop();
		return false;
	}
	// unknown commands: ignore silently (UCI spec)
	return true;
}

void UciHandler::run()
{
	std::string line;
	while (std::getline(std::cin, line)) {
		if (!dispatch(line))
			break;
	}
}
