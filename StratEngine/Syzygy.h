#pragma once

#include "Move.h"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Board;

// Syzygy tablebases at the search root, through the vendored Fathom library. The tables are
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
		int probed = 0; // legal root moves, each probed once
	};

	// Replaces the table path: directories separated by ';' on Windows and ':' elsewhere. An empty
	// value or "<empty>" turns tables off. Must not overlap a search.
	LoadReport SetPath(std::string_view value);

	// Ranks the root's legal moves. Empty when the root cannot be probed: no path, too many men,
	// castling rights, no legal move, or a table missing. One caller at a time.
	std::optional<RootVerdict> ProbeRoot(const Board& root);

	// The score to report for a search score under a table result: a proven win or loss shows
	// +-kProvenScore unless the search has the mate, a draw shows 0.
	inline constexpr int kProvenScore = 20000;
	int ReportedScore(Result result, int search_score) noexcept;
	// The search score itself when the root was not probed.
	inline int ReportedScore(const std::optional<RootVerdict>& verdict, int search_score) noexcept
	{
		return verdict ? ReportedScore(verdict->result, search_score) : search_score;
	}
} // namespace Syzygy
