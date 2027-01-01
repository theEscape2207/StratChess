#include "Common.h"
#include "Nnue.h"
#include "Utils/BitTools.h"
#include <cstring>
#include <immintrin.h>

namespace {
	using Nnue::kHidden;
	using Nnue::kKingBuckets;
	using Nnue::kOutputBuckets;
	using Nnue::PieceSet;

	constexpr size_t kPerSide = size_t{6} * NUM_SQUARES; // one input per piece type and square
	constexpr size_t kInputs = NUM_COLORS * kPerSide;
	constexpr int kQA = 255;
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
	// Little-endian int16: feature weights [9 king buckets][768][1536], feature biases [1536], output
	// weights [8 output buckets][2][1536] with the side to move first, output biases [8], zero padding
	// to 64 bytes.
	alignas(64) const unsigned char kNetwork[] = {
#embed "nnue/semiotic-4515e89a.nnue"
	};
#ifdef __clang__
#	pragma clang diagnostic pop
#elif defined(__GNUC__)
#	pragma GCC diagnostic pop
#endif

	constexpr size_t kRowBytes = kHidden * sizeof(int16_t);
	constexpr size_t kBiasOffset = kKingBuckets * kInputs * kRowBytes;
	constexpr size_t kOutputOffset = kBiasOffset + kRowBytes;
	constexpr size_t kOutputBucketBytes = NUM_COLORS * kRowBytes;
	constexpr size_t kOutputBiasOffset = kOutputOffset + kOutputBuckets * kOutputBucketBytes;
	static_assert(sizeof(kNetwork) == (kOutputBiasOffset + kOutputBuckets * sizeof(int16_t) + 63) / 64 * 64);

	int16_t weight_at(size_t byte_offset) noexcept
	{
		int16_t value = 0;
		std::memcpy(&value, kNetwork + byte_offset, sizeof(value));
		return value;
	}

	// How one side sees the board. The network numbers squares from a1, flips the ranks for Black, and
	// mirrors the files when the side's own king stands on e-h, so its king is always on a-d.
	struct View {
		eColor side;
		int key;           // king bucket, plus kKingBuckets when mirrored
		size_t first_row;  // of the king bucket's weights
		size_t square_xor; // from eSquare, which starts at a8
	};

	View view_of(eColor side, std::span<const BITBOARD> pieces) noexcept
	{
		// By rank from the side's own first, and file from a to d.
		static constexpr std::array<std::array<uint8_t, 4>, 8> kBucket = {{{0, 1, 2, 3},
		                                                                   {4, 4, 5, 5},
		                                                                   {6, 6, 6, 6},
		                                                                   {7, 7, 7, 7},
		                                                                   {8, 8, 8, 8},
		                                                                   {8, 8, 8, 8},
		                                                                   {8, 8, 8, 8},
		                                                                   {8, 8, 8, 8}}};
		const size_t rank_flip = side == WHITE ? 56 : 0;
		const size_t king = Board::GetFirstPiece(pieces[side == WHITE ? WHITE_KING : BLACK_KING]) ^ rank_flip;
		const bool mirrored = (king & 7) >= 4;
		const size_t file_flip = mirrored ? 7 : 0;
		const size_t bucket = kBucket[king >> 3][(king & 7) ^ file_flip];
		return {.side = side,
		        .key = static_cast<int>(bucket) + (mirrored ? kKingBuckets : 0),
		        .first_row = bucket * kInputs,
		        .square_xor = rank_flip ^ file_flip};
	}

	size_t feature_index(const View& view, ePiece piece, eSquare square) noexcept
	{
		const size_t enemy = PieceHelper::Color(piece) == view.side ? 0 : 1;
		return view.first_row + enemy * kPerSide + static_cast<size_t>(piece >> 1) * NUM_SQUARES +
		       (static_cast<size_t>(square) ^ view.square_xor);
	}

	// Chosen by the number of pieces, kings included: 2 to 32, as FEN parsing refuses anything else.
	size_t output_bucket(std::span<const BITBOARD> pieces) noexcept
	{
		int count = 0;
		for (size_t p = 0; p < ALL_PIECETYPES; ++p)
			count += std::popcount(pieces[p]);
		assert(count >= 2 && count <= 32);
		return static_cast<size_t>(count - 2) / 4;
	}

	// Points into the byte array: for load_row() only, never read as int16_t.
	const int16_t* row(const View& view, ePiece piece, eSquare square) noexcept
	{
		return reinterpret_cast<const int16_t*>(kNetwork + feature_index(view, piece, square) * kRowBytes);
	}

	__m256i load_row(const int16_t* row, size_t vector) noexcept
	{
		return _mm256_load_si256(reinterpret_cast<const __m256i*>(row) + vector);
	}

	int scale_output(int64_t sum, size_t bucket) noexcept
	{
		const int bias = weight_at(kOutputBiasOffset + bucket * sizeof(int16_t));
		return static_cast<int>((sum / kQA + bias) * kOutputScale / (int64_t{kQA} * kQB));
	}

	int distance(const PieceSet& from, std::span<const BITBOARD> to) noexcept
	{
		int count = 0;
		for (size_t p = 0; p < ALL_PIECETYPES; ++p)
			count += std::popcount(from[p] ^ to[p]);
		return count;
	}

	struct PlacedPiece {
		ePiece piece;
		eSquare square;
	};

	struct PieceList {
		std::array<PlacedPiece, 64> placed; // the first count are set
		size_t count = 0;

		void append(ePiece piece, BITBOARD squares) noexcept
		{
			for (; squares != 0; squares = Bits::clearLsb(squares))
				placed[count++] = {piece, Board::GetFirstPiece(squares)};
		}
	};

	// The pieces that turn one position into another.
	struct Difference {
		PieceList added;
		PieceList removed;

		void set(const PieceSet& from, std::span<const BITBOARD> to) noexcept
		{
			added.count = 0;
			removed.count = 0;
			for (size_t p = 0; p < ALL_PIECETYPES; ++p) {
				const BITBOARD changed = from[p] ^ to[p];
				if (changed == 0)
					continue;
				added.append(static_cast<ePiece>(p), changed & to[p]);
				removed.append(static_cast<ePiece>(p), changed & from[p]);
			}
			assert(added.count + removed.count <= 64);
		}
	};

	// Fills rows with the weights of every listed piece in this view.
	void collect_rows(const PieceList& list, const View& view, std::array<const int16_t*, 64>& rows) noexcept
	{
		for (size_t i = 0; i < list.count; ++i)
			rows[i] = row(view, list.placed[i].piece, list.placed[i].square);
	}

	// Writes one side's sums into out: in, summed under the same view key, with the difference applied. out
	// may be in. Sums that pass through more than 32 pieces on the way may wrap; the additions are modular,
	// so the end is exact.
	//
	// The rows are int16_t pointers, in one array per direction, because GCC 15.2 rejects a std::array
	// of const __m256i* under -Werror and crashes on one array filled from both ends.
	void patch(const int16_t* in, int16_t* out, const Difference& difference, const View& view) noexcept
	{
		std::array<const int16_t*, 64> added_rows;
		std::array<const int16_t*, 64> removed_rows;
		collect_rows(difference.added, view, added_rows);
		collect_rows(difference.removed, view, removed_rows);
		const size_t added = difference.added.count;
		const size_t removed = difference.removed.count;

		constexpr size_t kTile = 12; // registers, leaving some for the operands
		constexpr size_t kVectors = kHidden / 16;
		static_assert(kVectors % kTile == 0);
		const auto* src = reinterpret_cast<const __m256i*>(in);
		auto* dst = reinterpret_cast<__m256i*>(out);
		for (size_t base = 0; base < kVectors; base += kTile) {
			__m256i v[kTile];
			for (size_t k = 0; k < kTile; ++k)
				v[k] = _mm256_load_si256(src + base + k);
			for (size_t i = 0; i < added; ++i)
				for (size_t k = 0; k < kTile; ++k)
					v[k] = _mm256_add_epi16(v[k], load_row(added_rows[i], base + k));
			for (size_t i = 0; i < removed; ++i)
				for (size_t k = 0; k < kTile; ++k)
					v[k] = _mm256_sub_epi16(v[k], load_row(removed_rows[i], base + k));
			for (size_t k = 0; k < kTile; ++k)
				_mm256_store_si256(dst + base + k, v[k]);
		}
	}

	// Sum of clamp(x, 0, 255)^2 * w over the side to move's sums, then the other's. x * w fits int16
	// because every output weight is at most 126 in magnitude. A 32-bit lane fits because of the weights
	// that land in it: 255^2 times the sum of their magnitudes is at most 1.03e9 for any bucket and lane,
	// though 384 weights of 126 would overflow. NnueTests.cpp checks both, so a network that breaks a bound fails there.
	int64_t forward(const int16_t* us, const int16_t* them, size_t bucket) noexcept
	{
		const __m256i zero = _mm256_setzero_si256();
		const __m256i cap = _mm256_set1_epi16(kQA);
		__m256i sum = zero;
		const auto* weights = reinterpret_cast<const __m256i*>(kNetwork + kOutputOffset + bucket * kOutputBucketBytes);
		for (const size_t half : {size_t{0}, size_t{1}}) {
			const auto* x = reinterpret_cast<const __m256i*>(half == 0 ? us : them);
			const auto* w = weights + half * (kHidden / 16);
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
	const size_t bucket = output_bucket(board.GetBitBoards());
	int64_t sum = 0;
	for (const int half : {0, 1}) {
		const View view = view_of(static_cast<eColor>(board.GetCurrentColor() ^ half), board.GetBitBoards());
		std::array<int, kHidden> hidden{};
		for (size_t i = 0; i < kHidden; ++i)
			hidden[i] = weight_at(kBiasOffset + i * sizeof(int16_t));
		for (int sq = 0; sq < NUM_SQUARES; ++sq) {
			const ePiece piece = board.GetPiece(sq);
			if (!PieceHelper::IsActual(piece))
				continue;
			const size_t offset = feature_index(view, piece, static_cast<eSquare>(sq)) * kRowBytes;
			for (size_t i = 0; i < kHidden; ++i)
				hidden[i] += weight_at(offset + i * sizeof(int16_t));
		}
		const size_t weights = kOutputOffset + bucket * kOutputBucketBytes + static_cast<size_t>(half) * kRowBytes;
		for (size_t i = 0; i < kHidden; ++i) {
			const int64_t x = std::clamp(hidden[i], 0, kQA);
			sum += x * x * weight_at(weights + i * sizeof(int16_t));
		}
	}
	return scale_output(sum, bucket);
}

#ifdef STRAT_ENABLE_TEST_ACCESS
std::span<const unsigned char> Nnue::NetworkBytes() noexcept { return kNetwork; }
#endif

Nnue::State::State()
    : slots_(std::make_unique_for_overwrite<Slot[]>(MAX_PLY + 1)),
      cache_(std::make_unique_for_overwrite<CacheEntry[][kViewKeys]>(NUM_COLORS))
{
	for (size_t ply = 0; ply <= MAX_PLY; ++ply) {
		slots_[ply].keys.fill(kNoKey);
		slots_[ply].pieces.fill(0);
	}
	// The empty board is the bias alone, so every entry is a valid source from the start.
	for (size_t side = 0; side < NUM_COLORS; ++side)
		for (CacheEntry& entry : cache_[side]) {
			entry.pieces.fill(0);
			std::memcpy(entry.sums, kNetwork + kBiasOffset, kRowBytes);
		}
}

int Nnue::State::Evaluate(const Board& board) noexcept
{
	const auto pieces = board.GetBitBoards();
	const size_t ply = board.GetSearchDepth();
	const std::array<View, NUM_COLORS> views = {view_of(WHITE, pieces), view_of(BLACK, pieces)};
	Slot& target = slots_[ply];

	struct Choice {
		const Slot* slot = nullptr; // null: this side's cache entry
		int distance = std::numeric_limits<int>::max();
	};
	const int target_distance = distance(target.pieces, pieces); // usually read for both sides
	const auto choose = [&](const View& view) {
		Choice best;
		if (target.keys[view.side] == view.key)
			best = {&target, target_distance};
		const auto consider = [&](const Slot& slot) {
			if (slot.keys[view.side] != view.key)
				return;
			if (const int d = distance(slot.pieces, pieces); d < best.distance)
				best = {&slot, d};
		};
		if (best.distance > 2 && ply > 0)
			consider(slots_[ply - 1]);
		if (best.distance > 3) {
			if (ply > 1)
				consider(slots_[ply - 2]);
			consider(slots_[last_]);
			if (const int d = distance(cache_[view.side][view.key].pieces, pieces); d < best.distance)
				best = {nullptr, d};
		}
		return best;
	};

	// The order matters. The target slot can be a source for either side, so both are chosen and summed
	// before its pieces are written; otherwise the second side would find itself already up to date.
	const std::array<Choice, NUM_COLORS> choices = {choose(views[WHITE]), choose(views[BLACK])};
	Difference difference;
	const Slot* difference_from = nullptr; // the two sides usually share a source
	for (const View& view : views) {
		const Choice& choice = choices[view.side];
		int16_t* const sums = target.sums[view.side];
		if (choice.slot == nullptr) {
			CacheEntry& entry = cache_[view.side][view.key];
			difference.set(entry.pieces, pieces);
			difference_from = nullptr;
			patch(entry.sums, entry.sums, difference, view);
			std::copy_n(pieces.begin(), ALL_PIECETYPES, entry.pieces.begin());
			std::memcpy(sums, entry.sums, kRowBytes);
		} else if (choice.slot != &target || choice.distance != 0) {
			if (choice.slot != difference_from)
				difference.set(choice.slot->pieces, pieces);
			difference_from = choice.slot;
			patch(choice.slot->sums[view.side], sums, difference, view);
		}
	}
	std::copy_n(pieces.begin(), ALL_PIECETYPES, target.pieces.begin());
	target.keys = {views[WHITE].key, views[BLACK].key};
	last_ = ply;
#ifdef STRAT_ENABLE_TEST_ACCESS
	for (const size_t side : {size_t{WHITE}, size_t{BLACK}})
		last_sources_[side] = {views[side].key, choices[side].distance, choices[side].slot == nullptr};
#endif

	const eColor us = board.GetCurrentColor();
	const size_t bucket = output_bucket(pieces);
	return scale_output(forward(target.sums[us], target.sums[us ^ 1], bucket), bucket);
}
