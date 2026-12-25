#pragma once

#include "Move.h"
#include "defines.h"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Board;

// Syzygy tablebases at the search root and inside the main search, through the vendored Fathom library. The tables are
// process-wide: Fathom keeps its state in globals, so they belong to no AIPerplex.
namespace Syzygy {
	// 6- and 7-man tables on the path are ignored.
	inline constexpr int kMaxMen = 5;

	// The result every surviving root move keeps, for the side to move under the fifty-move rule.
	// Draw includes cursed wins and blessed losses. Unproven: the tables cannot settle it, because
	// only WDL was available or DTZ plus the clock is exactly 100.
	enum class Result : uint8_t { Unproven, Loss, Draw, Win };

	struct LoadReport {
		bool enabled = false;
		// Distinct endings of kMaxMen or fewer with a WDL file, and those of them with a DTZ file too.
		// Files found, not files known to be readable.
		int wdl_tables = 0;
		int dtz_tables = 0;
		// One diagnostic per line, for the client.
		std::vector<std::string> messages;
	};

	struct RootVerdict {
		std::vector<Move> dropped; // legal moves that rank below the best; never all of them
		Result result = Result::Unproven;
		int probed = 0; // distinct legal root moves
	};

	// Replaces the table path: directories separated by ';' on Windows and ':' elsewhere, read without
	// their subdirectories. An empty value or "<empty>" turns tables off; what an empty UCI option means is
	// UciHandler's business. Must not overlap a search.
	LoadReport SetPath(std::string_view value);

	// Replaces the table path with the folder and its direct subfolders, those that hold tables, in name
	// order. No message if there are none. Must not overlap a search.
	LoadReport LoadFolder(const std::filesystem::path& folder);

	// Ranks the root's legal moves. Empty when the root cannot be probed: no path, too many men,
	// castling rights, no legal move, or a table missing. One caller at a time.
	std::optional<RootVerdict> ProbeRoot(const Board& root);

	// Whether the last SetPath() or LoadFolder() loaded tables to probe.
	bool Enabled() noexcept;

	// What a WDL table says for the side to move with the halfmove clock at zero. A cursed win and a
	// blessed loss take more than 100 plies to the next capture or pawn move.
	enum class Wdl : uint8_t { Loss, BlessedLoss, Draw, CursedWin, Win };

	// Empty when the position cannot be probed: no path, castling rights or a table missing. The caller
	// checks the man count and the clock. Safe from several threads at once.
	std::optional<Wdl> ProbeWdl(const Board& board) noexcept;

	// The search score of a node the tables answer, ply plies from the root. A cursed win is a draw: from a
	// clock of zero the fifty-move rule always gets there first. The distance makes the search prefer
	// the shorter way into the tables.
	constexpr int NodeScore(Wdl wdl, int ply, int draw_score) noexcept
	{
		if (wdl == Wdl::Win)
			return GameValues::Table_Win - ply;
		if (wdl == Wdl::Loss)
			return ply - GameValues::Table_Win;
		return draw_score;
	}

	// The score to report for a search score under a table result at the root: a proven win or loss shows
	// +-kProvenScore unless the search has the mate, a draw shows 0.
	inline constexpr int kProvenScore = 20000;
	int ReportedScore(Result result, int search_score) noexcept;
	// The same scale for a root that was not probed: a table result n plies away shows +-(kProvenScore - n).
	// Any other score is unchanged.
	int ReportedScore(int search_score) noexcept;
	inline int ReportedScore(const std::optional<RootVerdict>& verdict, int search_score) noexcept
	{
		return verdict ? ReportedScore(verdict->result, search_score) : ReportedScore(search_score);
	}
} // namespace Syzygy
