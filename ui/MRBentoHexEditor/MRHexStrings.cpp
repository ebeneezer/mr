#include "MRHexStrings.hpp"

namespace {

bool isPrintableAscii(unsigned char value) noexcept {
	return value >= 0x20 && value <= 0x7E;
}

// A visible multibyte character needs just one valid immediate neighbor.
// Continuation bytes are never leading bytes, so only one previous width can fit.
bool utf8SpanAt(MRHexByteReader &snapshot, std::size_t offset, std::size_t &width) noexcept {
	if (!mrHexUtf8CodePointAt(snapshot, offset, width)) return false;
	std::size_t neighbor = 0;
	if (mrHexUtf8CodePointAt(snapshot, offset + width, neighbor)) return true;
	for (std::size_t distance = 2; distance <= 4 && distance <= offset; ++distance)
		if (mrHexUtf8CodePointAt(snapshot, offset - distance, neighbor) && neighbor == distance) return true;
	return false;
}

} // namespace

MRHexStringCell mrHexStringCellAt(MRHexByteReader &snapshot, std::size_t offset, bool classifyTerminator) noexcept {
	MRHexStringCell cell{};
	const std::size_t length = snapshot.length();
	if (offset >= length) return cell;
	const unsigned char byte = static_cast<unsigned char>(snapshot.charAt(offset));
	if (isPrintableAscii(byte)) {
		// Four adjacent printable bytes suffice. The strings pane draws ASCII
		// and C strings identically, so only classification needs the full tail.
		std::size_t first = offset;
		std::size_t last = offset + 1;
		while (first > 0 && last - first < 4 && isPrintableAscii(snapshot.charAt(first - 1))) --first;
		while (last < length && last - first < 4 && isPrintableAscii(snapshot.charAt(last))) ++last;
		if (last - first < 4) return cell;
		cell.text[0] = static_cast<char>(byte);
		cell.kind = MRHexStringSpanKind::Ascii;
		if (classifyTerminator) {
			while (last < length && last - offset < kMrHexMaximumStringProbe && isPrintableAscii(snapshot.charAt(last))) ++last;
			if (last < length && snapshot.charAt(last) == '\0') cell.kind = MRHexStringSpanKind::CString;
		}
		return cell;
	}
	std::size_t width = 0;
	if (byte < 0xC2 || !utf8SpanAt(snapshot, offset, width)) return cell;
	cell.kind = MRHexStringSpanKind::Utf8;
	for (std::size_t index = 0; index < width; ++index)
		cell.text[index] = snapshot.charAt(offset + index);
	return cell;
}

MRHexStringCell mrHexStringCellAt(const MRTextBufferModel::ReadSnapshot &snapshot, std::size_t offset, bool classifyTerminator) noexcept {
	MRHexByteReader reader(snapshot);
	return mrHexStringCellAt(reader, offset, classifyTerminator);
}
