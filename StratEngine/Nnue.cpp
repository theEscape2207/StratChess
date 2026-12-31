#include "Common.h"
#include "Nnue.h"
#include "Utils/BitTools.h"
#include <cstring>
#include <immintrin.h>

namespace {
	using Nnue::Accumulator;
	using Nnue::kHidden;

	constexpr size_t kPerSide = size_t{6} * NUM_SQUARES; // one input per piece type and square
	constexpr size_t kInputs = NUM_COLORS * kPerSide;
	constexpr int kQA = 181;
	constexpr int kQB = 64;
	constexpr int kOutputScale = 400;

#ifdef __clang__
#	pragma clang diagnostic push
#	pragma clang diagnostic ignored "-Wc23-extensions"
#elif defined(__GNUC__)
#	pragma GCC diagnostic push
#	pragma GCC diagnostic ignored "-Wpedantic"
#endif
	// Never edit or replace the file under its name: the build does not see that it changed. A new
	// network gets a new name, which changes this line (Docs/Dependencies.md, The evaluation network).
	//
	// Little-endian int16: feature weights [768][1536], feature biases [1536], output weights [2][1536]
	// with the side to move first, output bias, zero padding to 64 bytes.
	alignas(64) const unsigned char kNetwork[] = {
#embed "nnue/artemis-988c1dd1.nnue"
	};
#ifdef __clang__
#	pragma clang diagnostic pop
#elif defined(__GNUC__)
#	pragma GCC diagnostic pop
#endif

	constexpr size_t kRowBytes = kHidden * sizeof(int16_t);
	constexpr size_t kBiasOffset = kInputs * kRowBytes;
	constexpr size_t kOutputOffset = kBiasOffset + kRowBytes;
	constexpr size_t kOutputBiasOffset = kOutputOffset + NUM_COLORS * kRowBytes;
	static_assert(sizeof(kNetwork) == (kOutputBiasOffset + sizeof(int16_t) + 63) / 64 * 64);

	int16_t weight_at(size_t byte_offset) noexcept
	{
		int16_t value = 0;
		std::memcpy(&value, kNetwork + byte_offset, sizeof(value));
		return value;
	}

	// The network numbers squares from a1 and mirrors the board for Black; eSquare starts at a8.
	size_t feature_index(eColor perspective, ePiece piece, eSquare square) noexcept
	{
		const size_t enemy = PieceHelper::Color(piece) == perspective ? 0 : 1;
		const size_t sq = perspective == WHITE ? static_cast<size_t>(square) ^ 56U : static_cast<size_t>(square);
		return enemy * kPerSide + static_cast<size_t>(piece >> 1) * NUM_SQUARES + sq;
	}

	// Points into the byte array: for load_row() only, never read as int16_t.
	const int16_t* row(eColor perspective, ePiece piece, eSquare square) noexcept
	{
		return reinterpret_cast<const int16_t*>(kNetwork + feature_index(perspective, piece, square) * kRowBytes);
	}

	__m256i load_row(const int16_t* row, size_t vector) noexcept
	{
		return _mm256_load_si256(reinterpret_cast<const __m256i*>(row) + vector);
	}

	int scale_output(int64_t sum) noexcept
	{
		return static_cast<int>((sum / kQA + weight_at(kOutputBiasOffset)) * kOutputScale / (int64_t{kQA} * kQB));
	}

	int distance(const Accumulator& from, std::span<const BITBOARD> to) noexcept
	{
		int count = 0;
		for (size_t p = 0; p < ALL_PIECETYPES; ++p)
			count += std::popcount(from.pieces[p] ^ to[p]);
		return count;
	}

	struct PlacedPiece {
		ePiece piece;
		eSquare square;
	};

	// The pieces patch() adds, or removes.
	struct PieceList {
		std::array<PlacedPiece, 64> placed{};
		size_t count = 0;

		void append(ePiece piece, BITBOARD squares) noexcept
		{
			for (; squares != 0; squares = Bits::clearLsb(squares))
				placed[count++] = {piece, Board::GetFirstPiece(squares)};
		}
	};

	// Fills rows with the weights of every listed piece, seen from side.
	void collect_rows(const PieceList& list, eColor side, std::array<const int16_t*, 64>& rows) noexcept
	{
		for (size_t i = 0; i < list.count; ++i)
			rows[i] = row(side, list.placed[i].piece, list.placed[i].square);
	}

	// Writes the accumulator for the pieces `to` into out, starting from in. out may be in. Sums that
	// pass through more than 32 pieces on the way may wrap; the additions are modular, so the end is exact.
	//
	// The rows are int16_t pointers, in one array per direction, because GCC 15.2 rejects a std::array
	// of const __m256i* under -Werror and crashes on one array filled from both ends.
	void patch(const Accumulator& in, Accumulator& out, std::span<const BITBOARD> to) noexcept
	{
		PieceList added;
		PieceList removed;
		for (size_t p = 0; p < ALL_PIECETYPES; ++p) {
			added.append(static_cast<ePiece>(p), to[p] & ~in.pieces[p]);
			removed.append(static_cast<ePiece>(p), in.pieces[p] & ~to[p]);
		}
		assert(added.count + removed.count <= 64);

		constexpr size_t kTile = 12; // registers, leaving some for the operands
		constexpr size_t kVectors = kHidden / 16;
		static_assert(kVectors % kTile == 0);
		for (const eColor side : {WHITE, BLACK}) {
			std::array<const int16_t*, 64> added_rows{};
			std::array<const int16_t*, 64> removed_rows{};
			collect_rows(added, side, added_rows);
			collect_rows(removed, side, removed_rows);

			const auto* src = reinterpret_cast<const __m256i*>(in.side[side]);
			auto* dst = reinterpret_cast<__m256i*>(out.side[side]);
			for (size_t base = 0; base < kVectors; base += kTile) {
				__m256i v[kTile];
				for (size_t k = 0; k < kTile; ++k)
					v[k] = _mm256_load_si256(src + base + k);
				for (size_t i = 0; i < added.count; ++i)
					for (size_t k = 0; k < kTile; ++k)
						v[k] = _mm256_add_epi16(v[k], load_row(added_rows[i], base + k));
				for (size_t i = 0; i < removed.count; ++i)
					for (size_t k = 0; k < kTile; ++k)
						v[k] = _mm256_sub_epi16(v[k], load_row(removed_rows[i], base + k));
				for (size_t k = 0; k < kTile; ++k)
					_mm256_store_si256(dst + base + k, v[k]);
			}
		}
		std::copy_n(to.begin(), ALL_PIECETYPES, out.pieces.begin());
	}

	// Sum of clamp(x, 0, 181)^2 * w. x * w fits int16 because every output weight is at most 126 in
	// magnitude, and each 32-bit lane takes 192 products of at most 2 * 181^2 * 126. NnueTests.cpp
	// checks the weights, so a network that breaks the bound fails there.
	int64_t forward(const Accumulator& acc, eColor us) noexcept
	{
		const __m256i zero = _mm256_setzero_si256();
		const __m256i cap = _mm256_set1_epi16(kQA);
		__m256i sum = zero;
		for (const size_t half : {size_t{0}, size_t{1}}) {
			const auto* x = reinterpret_cast<const __m256i*>(acc.side[static_cast<size_t>(us) ^ half]);
			const auto* w = reinterpret_cast<const __m256i*>(kNetwork + kOutputOffset) + half * (kHidden / 16);
			for (int i = 0; i < kHidden / 16; ++i) {
				const __m256i v = _mm256_min_epi16(_mm256_max_epi16(_mm256_load_si256(x + i), zero), cap);
				const __m256i vw = _mm256_mullo_epi16(v, _mm256_load_si256(w + i));
				sum = _mm256_add_epi32(sum, _mm256_madd_epi16(vw, v));
			}
		}
		alignas(32) std::array<int32_t, 8> lanes{};
		_mm256_store_si256(reinterpret_cast<__m256i*>(lanes.data()), sum);
		int64_t total = 0;
		for (const int32_t lane : lanes)
			total += lane;
		return total;
	}
} // namespace

int Nnue::EvaluateReference(const Board& board) noexcept
{
	int64_t sum = 0;
	for (const int half : {0, 1}) {
		const auto perspective = static_cast<eColor>(board.GetCurrentColor() ^ half);
		std::array<int, kHidden> hidden{};
		for (size_t i = 0; i < kHidden; ++i)
			hidden[i] = weight_at(kBiasOffset + i * sizeof(int16_t));
		for (int sq = 0; sq < NUM_SQUARES; ++sq) {
			const ePiece piece = board.GetPiece(sq);
			if (!PieceHelper::IsActual(piece))
				continue;
			const size_t offset = feature_index(perspective, piece, static_cast<eSquare>(sq)) * kRowBytes;
			for (size_t i = 0; i < kHidden; ++i)
				hidden[i] += weight_at(offset + i * sizeof(int16_t));
		}
		const size_t weights = kOutputOffset + static_cast<size_t>(half) * kRowBytes;
		for (size_t i = 0; i < kHidden; ++i) {
			const int64_t x = std::clamp(hidden[i], 0, kQA);
			sum += x * x * weight_at(weights + i * sizeof(int16_t));
		}
	}
	return scale_output(sum);
}

#ifdef STRAT_ENABLE_TEST_ACCESS
std::span<const unsigned char> Nnue::NetworkBytes() noexcept { return kNetwork; }
#endif

Nnue::State::State() : slots_(std::make_unique_for_overwrite<Accumulator[]>(MAX_PLY + 2))
{
	// Every piece on every square: farther from any position than the empty slot is, so never chosen.
	for (size_t i = 0; i < kEmptySlot; ++i)
		slots_[i].pieces.fill(~BITBOARD{0});
	Accumulator& empty = slots_[kEmptySlot];
	empty.pieces.fill(0);
	for (auto& side : empty.side)
		std::memcpy(side, kNetwork + kBiasOffset, kRowBytes);
}

int Nnue::State::Evaluate(const Board& board) noexcept
{
	const auto pieces = board.GetBitBoards();
	const size_t ply = board.GetSearchDepth();

	size_t best = ply;
	int best_distance = distance(slots_[ply], pieces);
	const auto consider = [&](size_t slot) {
		if (const int d = distance(slots_[slot], pieces); d < best_distance) {
			best = slot;
			best_distance = d;
		}
	};
	if (best_distance > 2 && ply > 0)
		consider(ply - 1);
	if (best_distance > 3) {
		if (ply > 1)
			consider(ply - 2);
		consider(last_);
		consider(kEmptySlot);
	}
	if (best != ply || best_distance != 0)
		patch(slots_[best], slots_[ply], pieces);
	last_ = ply;
	return scale_output(forward(slots_[ply], board.GetCurrentColor()));
}
