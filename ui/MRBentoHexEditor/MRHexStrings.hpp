#ifndef MRHEXSTRINGS_HPP
#define MRHEXSTRINGS_HPP

#include "MRHexUtf8.hpp"

#include <cstddef>

constexpr std::size_t kMrHexMaximumStringProbe = 512;

enum class MRHexStringSpanKind {
	Hidden,
	Ascii,
	CString,
	Utf8
};

struct MRHexStringCell {
	MRHexStringSpanKind kind;
	char text[5];
};

[[nodiscard]] MRHexStringCell mrHexStringCellAt(MRHexByteReader &snapshot, std::size_t offset, bool classifyTerminator) noexcept;
[[nodiscard]] MRHexStringCell mrHexStringCellAt(const MRTextBufferModel::ReadSnapshot &snapshot, std::size_t offset, bool classifyTerminator = true) noexcept;

#endif
