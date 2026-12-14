#ifndef MRHEXUTF8_HPP
#define MRHEXUTF8_HPP

#include "../MRTextBufferModel.hpp"

#include <cstddef>

// A projection owns its cursor. The immutable snapshot outlives the reader.
// UTF-8 validation and string detection can look in both directions.
class MRHexByteReader {
 public:
	explicit MRHexByteReader(const MRTextBufferModel::ReadSnapshot &snapshot) noexcept;
	MRHexByteReader(MRTextBufferModel::ReadSnapshot &&) = delete;

	[[nodiscard]] std::size_t length() const noexcept { return mLength; }
	[[nodiscard]] char charAt(std::size_t offset) noexcept {
		if (offset - mStart < mPiece.length) return mPiece.data[offset - mStart];
		return seek(offset);
	}

 private:
	char seek(std::size_t offset) noexcept;

	const MRTextBufferModel::ReadSnapshot &mSnapshot;
	std::size_t mLength;
	std::size_t mIndex = 0;
	std::size_t mStart = 0;
	mr::editor::PieceChunkView mPiece;
};

[[nodiscard]] bool mrHexUtf8CodePointAt(MRHexByteReader &snapshot, std::size_t offset, std::size_t &width) noexcept;

#endif
