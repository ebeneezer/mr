#include "MRTextDocumentLineIndex.hpp"

#if defined(__SSE2__) && (defined(__x86_64__) || defined(__i386__))
#include <emmintrin.h>
#elif defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
#include <arm_neon.h>
#endif

namespace mr {
namespace editor {
namespace {

// Each set bit identifies the last byte of a line ending. The caller provides
// one lookahead byte so CRLF also works across two consecutive blocks.
inline unsigned int lineEndMask32(const char *data) noexcept {
#if defined(__SSE2__) && (defined(__x86_64__) || defined(__i386__))
	const __m128i first = _mm_loadu_si128(reinterpret_cast<const __m128i *>(data));
	const __m128i second = _mm_loadu_si128(reinterpret_cast<const __m128i *>(data + 16));
	const __m128i cr = _mm_set1_epi8('\r');
	const __m128i lf = _mm_set1_epi8('\n');
	// A saturated bias sets the high bit for every byte above CR.
	const __m128i biased = _mm_adds_epu8(_mm_min_epu8(first, second), _mm_set1_epi8(128 - 14));
	if (_mm_movemask_epi8(biased) == 0xffff) return 0;
	const __m128i crFirst = _mm_cmpeq_epi8(first, cr);
	const __m128i crSecond = _mm_cmpeq_epi8(second, cr);
	const __m128i lfFirst = _mm_cmpeq_epi8(first, lf);
	const __m128i lfSecond = _mm_cmpeq_epi8(second, lf);
	const unsigned int crMask = static_cast<unsigned int>(_mm_movemask_epi8(crFirst)) | (static_cast<unsigned int>(_mm_movemask_epi8(crSecond)) << 16);
	const unsigned int lfMask = static_cast<unsigned int>(_mm_movemask_epi8(lfFirst)) | (static_cast<unsigned int>(_mm_movemask_epi8(lfSecond)) << 16);
	const unsigned int beforeLf = (lfMask >> 1) | (static_cast<unsigned int>(data[32] == '\n') << 31);
	return lfMask | (crMask & ~beforeLf);
#elif defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
	const uint8x16_t first = vld1q_u8(reinterpret_cast<const uint8_t *>(data));
	const uint8x16_t second = vld1q_u8(reinterpret_cast<const uint8_t *>(data + 16));
	const uint8x16_t cr = vdupq_n_u8('\r');
	const uint8x16_t lf = vdupq_n_u8('\n');
	const uint8x16_t lfLow = vceqq_u8(first, lf);
	const uint8x16_t lfHigh = vceqq_u8(second, lf);
	const uint8x16_t low = vorrq_u8(lfLow, vbicq_u8(vceqq_u8(first, cr), vextq_u8(lfLow, lfHigh, 1)));
	const uint8x16_t afterSecond = vld1q_u8(reinterpret_cast<const uint8_t *>(data + 17));
	const uint8x16_t high = vorrq_u8(lfHigh, vbicq_u8(vceqq_u8(second, cr), vceqq_u8(afterSecond, lf)));
	const uint8x16_t bits = {1, 2, 4, 8, 16, 32, 64, 128, 1, 2, 4, 8, 16, 32, 64, 128};
	const uint8x16_t pairs = vpaddq_u8(vandq_u8(low, bits), vandq_u8(high, bits));
	const uint8x8_t groups = vpadd_u8(vget_low_u8(pairs), vget_high_u8(pairs));
	return vget_lane_u32(vreinterpret_u32_u8(vpadd_u8(groups, groups)), 0);
#else
	unsigned int mask = 0;
	for (unsigned int i = 0; i < 32; ++i)
		if (data[i] == '\n' || (data[i] == '\r' && data[i + 1] != '\n')) mask |= 1u << i;
	return mask;
#endif
}

// A block can cross at most one checkpoint. A result of zero means none.
inline Offset countBlockLines(unsigned int mask, std::size_t &lines) noexcept {
	static_assert(lineindex::kLazyLineIndexStride >= 32);
	const std::size_t first = lines + 1;
	const std::size_t boundary = (lines / lineindex::kLazyLineIndexStride + 1) * lineindex::kLazyLineIndexStride;
	lines += static_cast<std::size_t>(__builtin_popcount(mask));
	if (lines < boundary) return 0;
	for (std::size_t i = first; i < boundary; ++i)
		mask &= mask - 1;
	return static_cast<Offset>(__builtin_ctz(mask)) + 1;
}

} // namespace

namespace lineindex {

namespace {

inline bool isLineBreakByte(char ch) noexcept {
	return ch == '\n' || ch == '\r';
}

inline std::size_t countLineBreaksScalar(const char *data, Offset length, bool &prevWasCR) noexcept {
	std::size_t count = 0;
	for (Offset i = 0; i < length; ++i) {
		const char ch = data[i];
		if (ch == '\n') {
			if (!prevWasCR) ++count;
			prevWasCR = false;
		} else if (ch == '\r') {
			++count;
			prevWasCR = true;
		} else
			prevWasCR = false;
	}
	return count;
}

} // namespace

Offset directFindNextLineBreak(const char *data, Offset length, Offset start) noexcept {
	if (data == nullptr || start >= length) return length;
	Offset i = start;

#if defined(__SSE2__) && (defined(__x86_64__) || defined(__i386__))
	const __m128i cr = _mm_set1_epi8('\r');
	const __m128i lf = _mm_set1_epi8('\n');

	for (; i + 16 <= length; i += 16) {
		const __m128i bytes = _mm_loadu_si128(reinterpret_cast<const __m128i *>(data + i));
		const __m128i maskVec = _mm_or_si128(_mm_cmpeq_epi8(bytes, cr), _mm_cmpeq_epi8(bytes, lf));
		const unsigned int mask = static_cast<unsigned int>(_mm_movemask_epi8(maskVec));
		if (mask != 0) return i + static_cast<Offset>(__builtin_ctz(mask));
	}
#elif defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
	const uint8x16_t cr = vdupq_n_u8('\r');
	const uint8x16_t lf = vdupq_n_u8('\n');
	if (length - i >= 16) {
		for (Offset j = 0; j < 16; ++j)
			if (isLineBreakByte(data[i + j])) return i + j;
		i += 16;
	}
	for (; length - i >= 16; i += 16) {
		const uint8x16_t bytes = vld1q_u8(reinterpret_cast<const uint8_t *>(data + i));
		const uint8x16_t matches = vorrq_u8(vceqq_u8(bytes, cr), vceqq_u8(bytes, lf));
		// Narrow each pair of byte masks to two nibbles in memory order.
		const uint64_t mask = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(matches), 4)), 0);
		if (mask != 0) return i + static_cast<Offset>(__builtin_ctzll(mask) / 4);
	}
#endif
	for (; i < length; ++i)
		if (isLineBreakByte(data[i])) return i;
	return length;
}

Offset directFindPrevLineBreak(const char *data, Offset endExclusive) noexcept {
	if (data == nullptr || endExclusive == 0) return static_cast<Offset>(-1);
	Offset i = endExclusive;

#if defined(__SSE2__) && (defined(__x86_64__) || defined(__i386__))
	const __m128i cr = _mm_set1_epi8('\r');
	const __m128i lf = _mm_set1_epi8('\n');

	while (i >= 16) {
		const Offset blockStart = i - 16;
		const __m128i bytes = _mm_loadu_si128(reinterpret_cast<const __m128i *>(data + blockStart));
		const __m128i maskVec = _mm_or_si128(_mm_cmpeq_epi8(bytes, cr), _mm_cmpeq_epi8(bytes, lf));
		const unsigned int mask = static_cast<unsigned int>(_mm_movemask_epi8(maskVec));
		if (mask != 0) {
			const unsigned int highestBit = 31u - static_cast<unsigned int>(__builtin_clz(mask));
			return blockStart + static_cast<Offset>(highestBit);
		}
		i = blockStart;
	}
#elif defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
	const uint8x16_t cr = vdupq_n_u8('\r');
	const uint8x16_t lf = vdupq_n_u8('\n');
	if (i >= 16) {
		for (Offset j = 1; j <= 16; ++j)
			if (isLineBreakByte(data[i - j])) return i - j;
		i -= 16;
	}
	while (i >= 16) {
		i -= 16;
		const uint8x16_t bytes = vld1q_u8(reinterpret_cast<const uint8_t *>(data + i));
		const uint8x16_t matches = vorrq_u8(vceqq_u8(bytes, cr), vceqq_u8(bytes, lf));
		const uint64_t mask = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(matches), 4)), 0);
		if (mask != 0) return i + static_cast<Offset>(15 - __builtin_clzll(mask) / 4);
	}
#endif
	for (; i > 0; --i)
		if (isLineBreakByte(data[i - 1])) return i - 1;
	return static_cast<Offset>(-1);
}

std::size_t directCountLineBreaksInRange(const char *data, Offset length, Offset start, Offset end) noexcept {
	if (data == nullptr || length == 0) return 0;
	start = std::min(start, length);
	end = std::min(end, length);
	if (end <= start) return 0;
	bool prevWasCR = start > 0 && data[start - 1] == '\r';
	std::size_t count = countLineBreaksChunk(data + start, end - start, prevWasCR);
	if (count > 0 && end < length && end > start && data[end] == '\n' && data[end - 1] == '\r') --count;
	return count;
}

#if defined(__x86_64__) && (defined(__clang__) || defined(__GNUC__))
__attribute__((target_clones("default", "popcnt", "arch=x86-64-v3")))
#endif
std::size_t countLineBreaksChunk(const char *data, Offset length, bool &prevWasCR) noexcept {
	if (data == nullptr || length == 0) return 0;
	Offset i = 0;
	std::size_t count = 0;
#if defined(__SSE2__) && (defined(__x86_64__) || defined(__i386__))
	const __m128i cr = _mm_set1_epi8('\r');
	const __m128i lf = _mm_set1_epi8('\n');
	unsigned int carry = prevWasCR;
	for (; length - i >= 16; i += 16) {
		const __m128i bytes = _mm_loadu_si128(reinterpret_cast<const __m128i *>(data + i));
		const unsigned int crMask = static_cast<unsigned int>(_mm_movemask_epi8(_mm_cmpeq_epi8(bytes, cr)));
		const unsigned int lfMask = static_cast<unsigned int>(_mm_movemask_epi8(_mm_cmpeq_epi8(bytes, lf)));
		const unsigned int breaks = crMask | (lfMask & ~((crMask << 1) | carry));
		count += static_cast<std::size_t>(__builtin_popcount(breaks));
		carry = crMask >> 15;
	}
	prevWasCR = carry != 0;
#elif defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
	const uint8x16_t cr = vdupq_n_u8('\r');
	const uint8x16_t lf = vdupq_n_u8('\n');
	uint8x16_t previous = vdupq_n_u8(prevWasCR ? 0xff : 0);
	while (length - i >= 16) {
		// An unsigned byte lane can accumulate at most 255 matches before reduction.
		const Offset end = i + std::min<Offset>((length - i) / 16, 255) * 16;
		uint8x16_t totals = vdupq_n_u8(0);
		for (; i < end; i += 16) {
			const uint8x16_t bytes = vld1q_u8(reinterpret_cast<const uint8_t *>(data + i));
			const uint8x16_t crMask = vceqq_u8(bytes, cr);
			const uint8x16_t lfMask = vceqq_u8(bytes, lf);
			const uint8x16_t afterCr = vextq_u8(previous, crMask, 15);
			totals = vsubq_u8(totals, vorrq_u8(crMask, vbicq_u8(lfMask, afterCr)));
			previous = crMask;
		}
		count += vaddlvq_u8(totals);
	}
	prevWasCR = vgetq_lane_u8(previous, 15) != 0;
#endif
	return count + countLineBreaksScalar(data + i, length - i, prevWasCR);
}

void buildDirectInitialLineIndex(const char *data, Offset length, std::vector<LineIndexCheckpoint> &checkpoints, Offset &indexedOffset, std::size_t &indexedLine, std::size_t &totalLines) {
	checkpoints.clear();
	checkpoints.push_back(LineIndexCheckpoint(0, 0));
	indexedOffset = 0;
	indexedLine = 0;

	if (data == nullptr) {
		totalLines = 1;
		return;
	}
	Offset cursor = 0;
	for (; length - cursor > 32; cursor += 32) {
		const unsigned int mask = lineEndMask32(data + cursor);
		if (mask == 0) continue;
		indexedOffset = cursor + 32 - static_cast<Offset>(__builtin_clz(mask));
		const Offset checkpoint = countBlockLines(mask, indexedLine);
		if (checkpoint != 0) checkpoints.emplace_back(cursor + checkpoint, indexedLine - indexedLine % kLazyLineIndexStride);
	}
	while (cursor < length) {
		const Offset breakOffset = directFindNextLineBreak(data, length, cursor);
		if (breakOffset >= length) break;
		if (data[breakOffset] == '\r' && breakOffset + 1 < length && data[breakOffset + 1] == '\n') indexedOffset = breakOffset + 2;
		else
			indexedOffset = breakOffset + 1;
		cursor = indexedOffset;
		++indexedLine;
		if ((indexedLine % kLazyLineIndexStride) == 0) checkpoints.push_back(LineIndexCheckpoint(indexedOffset, indexedLine));
	}
	totalLines = indexedLine + 1;
}

void appendLineStartsFromInsertedText(std::vector<Offset> &starts, Offset baseOffset, std::string_view text, bool includeTerminalStart) {
	bool endedWithBreak = false;
	for (std::size_t i = 0; i < text.size();) {
		if (text[i] == '\r') {
			++i;
			if (i < text.size() && text[i] == '\n') ++i;
			endedWithBreak = true;
			if (i < text.size()) starts.push_back(baseOffset + static_cast<Offset>(i));
			continue;
		}
		if (text[i] == '\n') {
			++i;
			endedWithBreak = true;
			if (i < text.size()) starts.push_back(baseOffset + static_cast<Offset>(i));
			continue;
		}
		endedWithBreak = false;
		++i;
	}
	if (includeTerminalStart && endedWithBreak && !text.empty()) starts.push_back(baseOffset + static_cast<Offset>(text.size()));
}

} // namespace lineindex

namespace {

class LineIndexSpanScanner {
  public:
	LineIndexSpanScanner(LineIndexScanPacket &aPacket, bool previousByteWasCr, const std::atomic_bool *aCancelFlag) noexcept
	    : packet(aPacket), previousWasCr(previousByteWasCr), pendingCr(false), pendingCrOffset(0), firstByte(true), cancelled(false), nextCancelCheckOffset(aPacket.startOffset), cancelFlag(aCancelFlag) {
	}

	void consume(const char *data, Offset length, Offset globalOffset) noexcept {
		if (data == nullptr || length == 0 || cancelled) return;
		Offset cursor = 0;
		if (firstByte) {
			if (previousWasCr && data[0] == '\n') {
				rememberLineBreak(globalOffset + 1);
				cursor = 1;
			}
			firstByte = false;
		}
		if (pendingCr) {
			if (cursor < length && data[cursor] == '\n') {
				rememberLineBreak(globalOffset + cursor + 1);
				++cursor;
			} else
				rememberLineBreak(pendingCrOffset + 1);
			pendingCr = false;
		}

		while (cursor < length) {
			const Offset absoluteCursor = globalOffset + cursor;
			if (absoluteCursor >= nextCancelCheckOffset) {
				if (cancelRequested()) {
					cancelled = true;
					return;
				}
				nextCancelCheckOffset = absoluteCursor + static_cast<Offset>(256 * 1024);
			}
			const Offset searchEnd = std::min(length, nextCancelCheckOffset - globalOffset);
			while (searchEnd - cursor > 32) {
				const unsigned int mask = lineEndMask32(data + cursor);
				if (mask != 0) {
					const Offset checkpoint = countBlockLines(mask, packet.lineBreakCount);
					if (checkpoint != 0) {
						const std::size_t line = packet.lineBreakCount - packet.lineBreakCount % lineindex::kLazyLineIndexStride;
						packet.checkpoints.emplace_back(globalOffset + cursor + checkpoint, line);
					}
				}
				cursor += 32;
			}
			const Offset breakOffset = lineindex::directFindNextLineBreak(data, searchEnd, cursor);
			if (breakOffset >= searchEnd) {
				cursor = searchEnd;
				continue;
			}
			if (data[breakOffset] == '\r') {
				if (breakOffset + 1 < length) {
					if (data[breakOffset + 1] == '\n') {
						rememberLineBreak(globalOffset + breakOffset + 2);
						cursor = breakOffset + 2;
					} else {
						rememberLineBreak(globalOffset + breakOffset + 1);
						cursor = breakOffset + 1;
					}
				} else {
					pendingCr = true;
					pendingCrOffset = globalOffset + breakOffset;
					cursor = length;
				}
			} else {
				rememberLineBreak(globalOffset + breakOffset + 1);
				cursor = breakOffset + 1;
			}
		}
	}

	void finish(bool nextByteIsLf) noexcept {
		if (pendingCr && !nextByteIsLf) rememberLineBreak(pendingCrOffset + 1);
		pendingCr = false;
	}

	bool succeeded() const noexcept {
		return !cancelled && !cancelRequested();
	}

  private:
	bool cancelRequested() const noexcept {
		return cancelFlag != nullptr && cancelFlag->load(std::memory_order_acquire);
	}

	void rememberLineBreak(Offset lineStartOffset) noexcept {
		++packet.lineBreakCount;
		if ((packet.lineBreakCount % lineindex::kLazyLineIndexStride) == 0) packet.checkpoints.push_back(LineIndexScanCheckpoint(lineStartOffset, packet.lineBreakCount));
	}

	LineIndexScanPacket &packet;
	bool previousWasCr;
	bool pendingCr;
	Offset pendingCrOffset;
	bool firstByte;
	bool cancelled;
	Offset nextCancelCheckOffset;
	const std::atomic_bool *cancelFlag;
};

} // namespace

bool ReadSnapshot::scanLineIndexSpan(LineIndexScanPacket &packet, std::uint64_t reservationId, Offset startOffset, Offset endOffset, const std::atomic_bool *cancelFlag) const {
	startOffset = std::min(startOffset, mLength);
	endOffset = std::min(endOffset, mLength);
	if (endOffset < startOffset) std::swap(startOffset, endOffset);
	packet = LineIndexScanPacket();
	packet.reservationId = reservationId;
	packet.startOffset = startOffset;
	packet.endOffset = endOffset;
	if (endOffset <= startOffset) return true;

	LineIndexSpanScanner scanner(packet, startOffset > 0 && charAt(startOffset - 1) == '\r', cancelFlag);
	if (const char *data = directTextData()) {
		scanner.consume(data + startOffset, endOffset - startOffset, startOffset);
	} else {
		Offset logicalOffset = 0;
		for (std::size_t pieceIndex = 0; pieceIndex < pieceCount() && logicalOffset < endOffset; ++pieceIndex) {
			const PieceChunkView chunk = pieceChunk(pieceIndex);
			if (chunk.data == nullptr || chunk.length == 0) continue;
			const Offset chunkStart = logicalOffset;
			const Offset chunkEnd = logicalOffset + chunk.length;
			logicalOffset = chunkEnd;
			if (chunkEnd <= startOffset) continue;
			const Offset takeStart = std::max(startOffset, chunkStart);
			const Offset takeEnd = std::min(endOffset, chunkEnd);
			if (takeEnd > takeStart) scanner.consume(chunk.data + (takeStart - chunkStart), takeEnd - takeStart, takeStart);
			if (!scanner.succeeded()) return false;
		}
	}
	const bool nextByteIsLf = endOffset < mLength && charAt(endOffset) == '\n';
	scanner.finish(nextByteIsLf);
	return scanner.succeeded();
}

bool ReadSnapshot::hasDirectOriginalView() const noexcept {
	if (mPieces == nullptr || mPieces->size() != 1) return false;

	const Piece &piece = (*mPieces)[0];
	if (piece.span.start != 0 || piece.span.length != mLength) return false;
	if (piece.source == BufferKind::Original) return originalData() != nullptr;
	if (piece.source == BufferKind::Add) return mAddBuffer != nullptr;
	return false;
}

const char *ReadSnapshot::directTextData() const noexcept {
	if (!hasDirectOriginalView() || mPieces == nullptr || mPieces->empty()) return nullptr;

	const Piece &piece = (*mPieces)[0];
	if (piece.source == BufferKind::Original) return originalData();
	return mAddBuffer != nullptr ? mAddBuffer->data() : nullptr;
}

const char *ReadSnapshot::originalData() const noexcept {
	if (mMappedOriginal.mapped()) return mMappedOriginal.data();
	return mOriginalBuffer != nullptr ? mOriginalBuffer->data() : nullptr;
}

bool TextDocument::hasDirectOriginalView() const noexcept {
	if (mPieces == nullptr || mPieces->size() != 1) return false;

	const Piece &piece = (*mPieces)[0];
	if (piece.span.start != 0 || piece.span.length != mLength) return false;
	if (piece.source == BufferKind::Original) return originalData() != nullptr;
	if (piece.source == BufferKind::Add) return mAddBuffer.size() >= piece.span.length;
	return false;
}

const char *TextDocument::directTextData() const noexcept {
	if (!hasDirectOriginalView() || mPieces == nullptr || mPieces->empty()) return nullptr;

	const Piece &piece = (*mPieces)[0];
	if (piece.source == BufferKind::Original) return originalData();
	return mAddBuffer.text().data();
}

} // namespace editor
} // namespace mr
