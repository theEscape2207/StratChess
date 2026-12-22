#include "Common.h"
#include "Syzygy.h"
#include "Board.h"
#include "MoveGenerator.h"
#include <bit>
#include <filesystem>
#include <set>
#include <system_error>
#include <tbprobe.h>

namespace {
#ifdef _WIN32
	constexpr char kPathSeparator = ';';
#else
	constexpr char kPathSeparator = ':';
#endif

	// Fathom's rank for a certain win or loss is beyond this; at exactly this DTZ plus the clock is
	// 100, and its DTZ can be one ply off, so the result is open.
	constexpr int kDtzResultBorder = 900;
	constexpr int kWdlDecisiveRank = 1000;

	static_assert(Syzygy::kProvenScore < GameValues::Mate_Threshold);

	// Fathom keeps its table index after its path is cleared, so this flag, not Fathom, says whether
	// tables are on.
	bool tables_enabled = false;

	std::vector<std::string> split_path(std::string_view value)
	{
		std::vector<std::string> parts;
		while (!value.empty()) {
			const size_t end = value.find(kPathSeparator);
			if (const std::string_view part = value.substr(0, end); !part.empty())
				parts.emplace_back(part);
			if (end == std::string_view::npos)
				break;
			value.remove_prefix(end + 1);
		}
		return parts;
	}

	// The ending a file name such as KRPvKR stands for, when it is one Fathom would open and it has
	// at most kMaxMen men; else empty. Generic over the path's native character type, so a name that
	// has no narrow form is rejected rather than thrown on.
	template <class Char> std::string material_name(const std::basic_string<Char>& stem)
	{
		static constexpr std::string_view kPieces = "QRBNP";
		std::string name;
		std::array<std::string, 2> sides; // piece indices, strongest first
		size_t side = 0;
		for (size_t i = 0; i < stem.size(); ++i) {
			if (stem[i] < Char{' '} || stem[i] > Char{'~'})
				return {};
			const char c = static_cast<char>(stem[i]);
			name += c;
			const bool side_start = i == 0 || stem[i - 1] == Char{'v'};
			if (side_start) {
				if (c != 'K')
					return {};
			} else if (c == 'v') {
				if (++side == sides.size())
					return {};
			} else {
				const size_t piece = kPieces.find(c);
				if (piece == std::string_view::npos)
					return {};
				const char index = static_cast<char>('0' + piece);
				if (!sides[side].empty() && sides[side].back() > index)
					return {};
				sides[side] += index;
			}
		}
		if (side != 1 || name.back() == 'v' || sides[0].empty())
			return {};
		// The stronger side comes first.
		if (sides[0].size() < sides[1].size() || (sides[0].size() == sides[1].size() && sides[0] > sides[1]))
			return {};
		if (static_cast<int>(sides[0].size() + sides[1].size()) + 2 > Syzygy::kMaxMen)
			return {};
		return name;
	}

	// Adds the directory's table names; false if it cannot be read as a directory.
	bool scan_directory(const std::string& directory, std::set<std::string>& wdl, std::set<std::string>& dtz)
	{
		// The path conversion throws on bytes the code page does not have.
		try {
			std::error_code error;
			std::filesystem::directory_iterator entry(std::filesystem::path(directory), error);
			if (error)
				return false;
			for (; entry != std::filesystem::directory_iterator(); entry.increment(error)) {
				const std::filesystem::path extension = entry->path().extension();
				const bool is_wdl = extension == ".rtbw";
				if (!is_wdl && extension != ".rtbz")
					continue;
				if (std::string name = material_name(entry->path().stem().native()); !name.empty())
					(is_wdl ? wdl : dtz).insert(std::move(name));
			}
			return true;
		} catch (const std::system_error&) {
			return false;
		}
	}

	// Fathom counts squares from a1, this engine from a8.
	unsigned fathom_square(eSquare square) { return static_cast<unsigned>(square) ^ 56U; }

	TbMove fathom_move(const Move& move)
	{
		unsigned promotes = TB_PROMOTES_NONE;
		if (MoveHelper::IsPromote(move)) // the flags' low bits run knight to queen, Fathom's queen to knight
			promotes = TB_PROMOTES_KNIGHT - (move.flags() & 3U);
		return static_cast<TbMove>((promotes << 12) | (fathom_square(move.from()) << 6) | fathom_square(move.to()));
	}

	enum class Tables : uint8_t { Dtz, Wdl };

	bool probe_tables(const Board& root, Tables tables, TbRootMoves& ranked)
	{
		const auto boards = root.GetBitBoards();
		const auto both = [&boards](ePiece white, ePiece black) {
			return std::byteswap(boards[white] | boards[black]);
		};
		const uint64_t white = std::byteswap(boards[ALL_WHITE_PIECES]);
		const uint64_t black = std::byteswap(boards[ALL_BLACK_PIECES]);
		const uint64_t kings = both(WHITE_KING, BLACK_KING);
		const uint64_t queens = both(WHITE_QUEEN, BLACK_QUEEN);
		const uint64_t rooks = both(WHITE_ROOK, BLACK_ROOK);
		const uint64_t bishops = both(WHITE_BISHOP, BLACK_BISHOP);
		const uint64_t knights = both(WHITE_KNIGHT, BLACK_KNIGHT);
		const uint64_t pawns = both(WHITE_PAWN, BLACK_PAWN);
		// Fathom keeps the clock in 8 bits; every value from 100 up means the same to it.
		const auto clock = static_cast<unsigned>(std::min(root.halfmove_clock(), 100));
		const unsigned ep = root.ep_square() == NO_SQUARE ? 0 : fathom_square(root.ep_square());
		const bool white_to_move = root.GetCurrentColor() == WHITE;
		if (tables == Tables::Dtz)
			return tb_probe_root_dtz(white, black, kings, queens, rooks, bishops, knights, pawns, clock, 0, ep,
			                         white_to_move, root.has_repeated_since_irreversible(), true, &ranked) != 0;
		return tb_probe_root_wdl(white, black, kings, queens, rooks, bishops, knights, pawns, clock, 0, ep,
		                         white_to_move, true, &ranked) != 0;
	}

	// Each legal move's rank, in order; empty if the probe failed or Fathom's moves are not ours.
	std::vector<int> rank_moves(const Board& root, const std::vector<Move>& legal, Tables tables)
	{
		// About 100 KB, too much for the stack of a search thread.
		const auto ranked = std::make_unique<TbRootMoves>();
		if (!probe_tables(root, tables, *ranked) || ranked->size != legal.size())
			return {};
		const std::span<const TbRootMove> entries(ranked->moves, ranked->size);
		std::vector<int> ranks;
		ranks.reserve(legal.size());
		for (const Move& move : legal) {
			const auto entry = std::ranges::find(entries, fathom_move(move), &TbRootMove::move);
			if (entry == entries.end())
				return {};
			ranks.push_back(entry->tbRank);
		}
		return ranks;
	}

	Syzygy::Result result_of(int best_rank, Tables tables)
	{
		using enum Syzygy::Result;
		// WDL alone ignores the clock, so its wins and losses may already be draws.
		if (tables == Tables::Wdl)
			return std::abs(best_rank) == kWdlDecisiveRank ? Unproven : Draw;
		if (std::abs(best_rank) == kDtzResultBorder)
			return Unproven;
		if (best_rank > kDtzResultBorder)
			return Win; // below 1000 after a repetition, so never test for 1000
		return best_rank < -kDtzResultBorder ? Loss : Draw;
	}
} // namespace

Syzygy::LoadReport Syzygy::SetPath(std::string_view value)
{
	LoadReport report;
	tables_enabled = false;
	const std::vector<std::string> directories = split_path(value == "<empty>" ? std::string_view{} : value);
	std::set<std::string> wdl;
	std::set<std::string> dtz;
	// Rejoined rather than passed on: a trailing separator makes tb_init read past its buffer.
	std::string usable;
	for (const std::string& directory : directories) {
		if (!scan_directory(directory, wdl, dtz)) {
			report.messages.push_back("cannot read directory: " + directory);
			continue;
		}
		if (!usable.empty())
			usable += kPathSeparator;
		usable += directory;
	}
	report.wdl_tables = static_cast<int>(wdl.size());
	report.dtz_tables =
	    static_cast<int>(std::ranges::count_if(wdl, [&dtz](const std::string& name) { return dtz.contains(name); }));

	if (wdl.empty()) {
		(void)tb_init(""); // releases the previous path's tables
		report.messages.emplace_back(directories.empty() ? "empty, tablebases are off"
		                                                 : "no WDL tables of 5 men or fewer found, tablebases are off");
		return report;
	}
	tables_enabled = report.enabled = tb_init(usable.c_str());
	report.messages.push_back("found " + std::to_string(report.wdl_tables) + " WDL and " +
	                          std::to_string(report.dtz_tables) + " DTZ files, 5 men or fewer");
	if (report.dtz_tables < report.wdl_tables)
		report.messages.push_back(
		    std::to_string(report.wdl_tables - report.dtz_tables) +
		    " WDL files have no DTZ file: there results are kept only as if the fifty-move clock were at zero, "
		    "and wins may not be converted");
	return report;
}

// Keeps the moves that share the best rank and lets the search pick among them. Always playing the
// lowest DTZ would be safe but poor: DTZ counts to the next capture or pawn move, so it gives material
// away to reset the clock, and in a drawn or lost root it says nothing about which move is hardest to meet.
//
// A win still converts. While nothing has repeated, Fathom gives every move with DTZ + clock <= 99 the
// same rank, so the search can spend slack but never the win. Once a position has repeated, only the
// lowest DTZ has the best rank, and from there DTZ falls on each of our moves, so nothing recurs a third
// time. This assumes the tables were on for the whole ending.
std::optional<Syzygy::RootVerdict> Syzygy::ProbeRoot(const Board& root)
{
	if (!tables_enabled || std::popcount(root.GetBitBoards()[ALL_PIECES]) > kMaxMen ||
	    root.castling_rights() != CastlingRights::NONE)
		return std::nullopt;

	Board board = root;
	MoveList generated;
	MoveGenerator::ComputeLegalMoves(board, generated);
	std::vector<Move> legal;
	std::ranges::copy_if(generated, std::back_inserter(legal),
	                     [&board](const Move& m) { return board.IsLegalMove(m); });
	if (legal.empty())
		return std::nullopt;

	Tables tables = Tables::Dtz;
	std::vector<int> ranks = rank_moves(root, legal, tables);
	if (ranks.empty()) {
		tables = Tables::Wdl;
		ranks = rank_moves(root, legal, tables);
	}
	if (ranks.empty())
		return std::nullopt;

	// Fathom does not see the game's history: a third occurrence is a draw, whatever the tables say.
	for (size_t i = 0; i < legal.size(); ++i) {
		(void)board.DoMove(legal[i]);
		if (board.is_repetition(0))
			ranks[i] = 0;
		board.UndoMove(legal[i]);
	}

	const int best = std::ranges::max(ranks);
	RootVerdict verdict{.dropped = {}, .result = result_of(best, tables), .probed = static_cast<int>(legal.size())};
	for (size_t i = 0; i < legal.size(); ++i)
		if (ranks[i] != best)
			verdict.dropped.push_back(legal[i]);
	return verdict;
}

int Syzygy::ReportedScore(Result result, int search_score) noexcept
{
	switch (result) {
	case Result::Win:
		return search_score >= GameValues::Mate_Threshold ? search_score : kProvenScore;
	case Result::Loss:
		return search_score <= -GameValues::Mate_Threshold ? search_score : -kProvenScore;
	case Result::Draw:
		return GameValues::Draw;
	case Result::Unproven:
		break;
	}
	return search_score;
}
