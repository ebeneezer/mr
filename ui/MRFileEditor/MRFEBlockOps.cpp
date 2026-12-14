#define Uses_TKeys
#define Uses_TGroup
#define Uses_TEvent
#include <tvision/tv.h>

#include "MRFEBlockOps.hpp"
#include "MRFileEditor.hpp"
#include "../MREditWindow.hpp"
#include "../MRWindowSupport.hpp"
#include "../../config/settings/MRSettingsRuntime.hpp"
#include "../../piecetable/MRTextDocumentLineIndex.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


namespace {

struct ColumnLineReplacement {
	MRTextBufferModel::Range range;
	std::string text;
};

bool columnBlockTraceEnabled() noexcept {
	const char *value = std::getenv("MR_COLUMN_BLOCK_TRACE");
	return value != nullptr && value[0] != '\0' && value[0] != '0';
}

void appendColumnBlockTrace(std::string_view message) {
	if (!columnBlockTraceEnabled()) return;
	std::ofstream out(configuredLogFilePath(), std::ios::out | std::ios::app | std::ios::binary);
	if (out) out << "COLBLOCK ops " << message << '\n';
}

const char *blockModeName(MRFEBlockMode mode) noexcept {
	switch (mode) {
	case MRFEBlockMode::None:
		return "none";
	case MRFEBlockMode::Line:
		return "line";
	case MRFEBlockMode::Column:
		return "column";
	case MRFEBlockMode::Stream:
		return "stream";
	}
	return "unknown";
}

std::vector<std::size_t> lineStartsForText(const std::string &text) {
	std::vector<std::size_t> starts;
	starts.push_back(0);
	for (std::size_t offset = 0; offset < text.size();) {
		offset = mr::editor::lineindex::directFindNextLineBreak(text.data(), text.size(), offset);
		if (offset == text.size()) break;
		const bool cr = text[offset] == '\r';
		++offset;
		if (cr && offset < text.size() && text[offset] == '\n') ++offset;
		starts.push_back(offset);
	}
	return starts;
}

std::size_t lineIndexForOffset(const std::vector<std::size_t> &starts, std::size_t offset) {
	const auto next = std::upper_bound(starts.begin(), starts.end(), offset);
	return next == starts.begin() ? 0 : static_cast<std::size_t>(next - starts.begin() - 1);
}

std::size_t lineBlockEndpointOffset(MRFileEditor &editor, std::size_t offset) {
	const std::size_t length = editor.bufferLength();
	offset = std::min(offset, length);
	if (offset != 0 && offset == length && editor.lineStartOffset(offset) == offset) return offset - 1;
	return offset;
}

bool blockGeometryIsEmpty(const MRFEBlockGeometry &geometry) {
	switch (geometry.mode) {
	case MRFEBlockMode::Stream:
		return geometry.rangeStart >= geometry.rangeEnd;
	case MRFEBlockMode::Column:
		return geometry.col1 >= geometry.col2;
	case MRFEBlockMode::Line:
		return geometry.rangeStart >= geometry.rangeEnd;
	case MRFEBlockMode::None:
		return true;
	}
	return true;
}

enum class BlockOffsetAffinity {
	Start,
	End,
	EndWithinReplacement
};

std::size_t remapBlockOffsetForDocumentChange(std::size_t offset, std::size_t oldLength, std::size_t newLength, std::size_t editStart, std::size_t oldEditEnd, long long delta, BlockOffsetAffinity affinity) noexcept {
	offset = std::min(offset, oldLength);
	if (offset < editStart || (offset == editStart && (oldEditEnd != editStart || affinity != BlockOffsetAffinity::Start))) return std::min(offset, newLength);
	if (offset >= oldEditEnd) {
		const long long shifted = static_cast<long long>(offset) + delta;
		if (shifted <= 0) return 0;
		return std::min(static_cast<std::size_t>(shifted), newLength);
	}
	if (affinity != BlockOffsetAffinity::Start) {
		const long long shiftedEnd = static_cast<long long>(oldEditEnd) + delta;
		if (shiftedEnd <= 0) return 0;
		std::size_t mapped = std::min(static_cast<std::size_t>(shiftedEnd), newLength);
		if (affinity == BlockOffsetAffinity::EndWithinReplacement && mapped > editStart) --mapped;
		return mapped;
	}
	return std::min(editStart, newLength);
}

std::size_t lineContentEndForIndex(const std::string &text, const std::vector<std::size_t> &starts, std::size_t lineIndex) {
	if (lineIndex + 1 < starts.size()) {
		std::size_t end = starts[lineIndex + 1];
		if (end > starts[lineIndex] && text[end - 1] == '\n') --end;
		if (end > starts[lineIndex] && text[end - 1] == '\r') --end;
		return end;
	}
	return text.size();
}

int blockTabDisplayWidth(const MREditSetupSettings &settings, int visualColumn) noexcept {
	const int currentColumn = std::max(1, visualColumn + 1);
	const int targetColumn = resolvedEditFormatTabDisplayColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, currentColumn);
	return std::max(1, targetColumn - currentColumn);
}

enum class ColumnFormat { FixedBytes, DisplayCells };

bool nextBlockDisplayChar(std::string_view text, std::size_t lineStart, std::size_t lineEnd, std::size_t &offset, std::size_t &width, int visualColumn,
                          const MREditSetupSettings &settings, ColumnFormat format = ColumnFormat::FixedBytes) noexcept {
	if (offset >= lineEnd) return false;
	if (text[offset] == '\t') {
		++offset;
		width = static_cast<std::size_t>(blockTabDisplayWidth(settings, visualColumn));
		return true;
	}

	TStringView line(text.data() + lineStart, lineEnd - lineStart);
	std::size_t local = offset - lineStart;
	if (!TText::next(line, local, width)) return false;
	// Keep trailing combining marks with their cell at either rectangle edge.
	while (format == ColumnFormat::DisplayCells && local < line.size() && static_cast<unsigned char>(line[local]) >= 0x80) {
		std::size_t next = local;
		std::size_t markWidth = 0;
		if (!TText::next(line, next, markWidth) || markWidth != 0) break;
		local = next;
	}
	offset = lineStart + local;
	return true;
}

std::size_t offsetInVisualLine(std::string_view line, int visualColumn) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
	std::size_t offset = 0;
	int visual = 0;
	while (offset < line.size()) {
		std::size_t next = offset;
		std::size_t width = 0;
		if (!nextBlockDisplayChar(line, 0, line.size(), next, width, visual, settings)) break;
		if (visual + static_cast<int>(width) > std::max(visualColumn, 0)) break;
		visual += static_cast<int>(width);
		offset = next;
	}
	return offset;
}

std::size_t offsetAtLineVisualColumn(const std::string &text, const std::vector<std::size_t> &starts, std::size_t lineIndex, int visualColumn) {
	if (starts.empty()) return 0;
	lineIndex = std::min(lineIndex, starts.size() - 1);
	const std::size_t start = starts[lineIndex];
	const std::size_t end = lineContentEndForIndex(text, starts, lineIndex);
	return start + offsetInVisualLine(std::string_view(text.data() + start, end - start), visualColumn);
}

std::string eraseVisualColumnsFromLine(const MREditSetupSettings &settings, std::string_view line, int col1, int col2, ColumnFormat format = ColumnFormat::FixedBytes) {
	std::string result;
	const int fromColumn = std::max(col1, 0);
	const int toColumn = std::max(col2, 0);
	std::size_t offset = 0;
	int visual = 0;

	result.reserve(line.size());
	while (offset < line.size()) {
		std::size_t next = offset;
		std::size_t width = 0;

		if (!nextBlockDisplayChar(line, 0, line.size(), next, width, visual, settings, format)) break;
		const int charStart = visual;
		const int charEnd = visual + static_cast<int>(width);
		if (charEnd <= fromColumn || charStart >= toColumn)
			result.append(line.data() + offset, next - offset);
		else {
			const int leftKeep = std::max(0, fromColumn - charStart);
			const int rightKeep = std::max(0, charEnd - toColumn);

			if (leftKeep > 0) result.append(static_cast<std::size_t>(leftKeep), ' ');
			if (rightKeep > 0) result.append(static_cast<std::size_t>(rightKeep), ' ');
		}
		visual = charEnd;
		offset = next;
	}
	return result;
}

std::string clearVisualColumnsFromLine(const MREditSetupSettings &settings, std::string_view line, int col1, int col2) {
	std::string result;
	const int fromColumn = std::max(col1, 0);
	const int toColumn = std::max(col2, 0);
	std::size_t offset = 0;
	int visual = 0;

	result.reserve(line.size());
	while (offset < line.size()) {
		std::size_t next = offset;
		std::size_t width = 0;

		if (!nextBlockDisplayChar(line, 0, line.size(), next, width, visual, settings, ColumnFormat::DisplayCells)) break;
		const int charStart = visual;
		const int charEnd = visual + static_cast<int>(width);
		if (charEnd <= fromColumn || charStart >= toColumn)
			result.append(line.data() + offset, next - offset);
		else {
			const int emittedStart = charStart;
			const int emittedEnd = charEnd;

			result.append(static_cast<std::size_t>(emittedEnd - emittedStart), ' ');
		}
		visual = charEnd;
		offset = next;
	}
	if (visual < toColumn) {
		if (visual < fromColumn) {
			result.append(static_cast<std::size_t>(fromColumn - visual), ' ');
			visual = fromColumn;
		}
		result.append(static_cast<std::size_t>(toColumn - visual), ' ');
	}
	return result;
}

std::string insertVisualColumnsIntoLine(const MREditSetupSettings &settings, std::string_view line, int destCol, std::string_view payload) {
	const int target = std::max(destCol, 0);
	std::size_t offset = 0;
	int visual = 0;
	std::string result;
	result.reserve(line.size() + payload.size());
	while (offset < line.size() && visual < target) {
		std::size_t next = offset;
		std::size_t width = 0;
		if (!nextBlockDisplayChar(line, 0, line.size(), next, width, visual, settings, ColumnFormat::DisplayCells)) break;
		const int end = visual + static_cast<int>(width);
		if (end > target) {
			// A tab or a wide cell straddles the insertion point.
			result.append(line.substr(0, offset));
			result.append(static_cast<std::size_t>(target - visual), ' ');
			result.append(payload);
			result.append(static_cast<std::size_t>(end - target), ' ');
			result.append(line.substr(next));
			return result;
		}
		visual = end;
		offset = next;
	}
	result.append(line.substr(0, offset));
	result.append(static_cast<std::size_t>(target - visual), ' ');
	result.append(payload);
	result.append(line.substr(offset));
	return result;
}

std::string replaceVisualColumnsInLine(const MREditSetupSettings &settings, std::string_view lineText, int destCol, std::size_t width, std::string_view payload) {
	const int targetColumn = std::max(destCol, 0);
	std::string erased = eraseVisualColumnsFromLine(settings, lineText, targetColumn, targetColumn + static_cast<int>(width), ColumnFormat::DisplayCells);
	return insertVisualColumnsIntoLine(settings, erased, targetColumn, payload);
}

int visualWidthOfLine(const MREditSetupSettings &settings, std::string_view line) {
	std::size_t offset = 0;
	int visual = 0;

	while (offset < line.size()) {
		std::size_t next = offset;
		std::size_t width = 0;

		if (!nextBlockDisplayChar(line, 0, line.size(), next, width, visual, settings)) break;
		visual += static_cast<int>(width);
		offset = next;
	}
	return visual;
}

std::string visualColumnsFromLine(const MREditSetupSettings &settings, std::string_view line, int col1, int col2, ColumnFormat format = ColumnFormat::FixedBytes) {
	std::string result;
	const int fromColumn = std::max(col1, 0);
	const int toColumn = std::max(col2, 0);
	std::size_t offset = 0;
	int visual = 0;
	int emitted = fromColumn;

	if (toColumn <= fromColumn) return result;
	result.reserve(static_cast<std::size_t>(toColumn - fromColumn));
	while (offset < line.size() && emitted < toColumn) {
		std::size_t next = offset;
		std::size_t width = 0;

		if (!nextBlockDisplayChar(line, 0, line.size(), next, width, visual, settings, format)) break;
		const int charStart = visual;
		const int charEnd = visual + static_cast<int>(width);
		if (charEnd > fromColumn && charStart < toColumn) {
			if (emitted < std::max(charStart, fromColumn)) {
				result.append(static_cast<std::size_t>(std::max(charStart, fromColumn) - emitted), ' ');
				emitted = std::max(charStart, fromColumn);
			}
			const int overlapStart = std::max(charStart, fromColumn);
			const int overlapEnd = std::min(charEnd, toColumn);
			const std::size_t byteWidth = next - offset;
			const bool whole = overlapStart == charStart && overlapEnd == charEnd;
			if (whole && (format == ColumnFormat::DisplayCells || (width == 1 && byteWidth == 1)) && line[offset] != '\t')
				result.append(line.data() + offset, byteWidth);
			else
				result.append(static_cast<std::size_t>(overlapEnd - overlapStart), ' ');
			emitted = overlapEnd;
		}
		visual = charEnd;
		offset = next;
	}
	if (emitted < toColumn) result.append(static_cast<std::size_t>(toColumn - emitted), ' ');
	return result;
}

// Exporters still consume one byte per cell. Editor transfers own whole
// glyphs and need row offsets only when bytes and columns differ.
bool captureColumnRows(const mr::editor::ReadSnapshot &snapshot, const MRFEBlockGeometry &block,
                       MRFEArenaAllocator &arena, std::vector<std::size_t> *rowEnds = nullptr) {
	const auto format = rowEnds ? ColumnFormat::DisplayCells : ColumnFormat::FixedBytes;
	const std::size_t width = static_cast<std::size_t>(block.col2 - block.col1);
	const std::size_t lineCount = snapshot.lineCount();
	if (block.line1 >= lineCount) return true;
	const MREditSetupSettings settings = configuredEditSetupSettings();
	mr::editor::SnapshotLineReader reader(snapshot, block.line1);
	for (std::size_t line = block.line1; line <= block.line2 && line < lineCount; ++line) {
		const std::string row = visualColumnsFromLine(settings, reader.next(), block.col1, block.col2, format);
		if (!arena.append(row)) return false;
		if (rowEnds && (row.size() != width || !rowEnds->empty())) {
			while (rowEnds->size() < line - block.line1) rowEnds->push_back((rowEnds->size() + 1) * width);
			rowEnds->push_back(arena.size());
		}
	}
	return true;
}

std::string prefixBeforeVisualColumn(const MREditSetupSettings &settings, std::string_view lineText, int visualColumn, ColumnFormat format = ColumnFormat::FixedBytes) {
	const int column = std::max(visualColumn, 0);
	const int width = visualWidthOfLine(settings, lineText);
	std::string prefix = eraseVisualColumnsFromLine(settings, lineText, column, std::max(column, width), format);

	if (width < column) prefix.append(static_cast<std::size_t>(column - width), ' ');
	return prefix;
}

std::string suffixFromVisualColumn(const MREditSetupSettings &settings, std::string_view lineText, int visualColumn, ColumnFormat format = ColumnFormat::FixedBytes) {
	const int column = std::max(visualColumn, 0);
	const int width = visualWidthOfLine(settings, lineText);

	if (column >= width) return std::string();
	return eraseVisualColumnsFromLine(settings, lineText, 0, column, format);
}

std::string moveVisualColumnsWithinLine(const MREditSetupSettings &settings, std::string_view line, const MRFEBlockGeometry &source, int destCol, std::string_view payload,
                                        bool insertMode, bool keepSpaces) {
	const int left = source.col1;
	const int right = source.col2;
	// Padding in the captured rectangle does not own the short line to its left.
	if (visualWidthOfLine(settings, line) <= left) return std::string(line);
	if (destCol < left) {
		std::string result = prefixBeforeVisualColumn(settings, line, destCol, ColumnFormat::DisplayCells);
		result.append(payload);
		if (keepSpaces) result.append(static_cast<std::size_t>(left - destCol), ' ');
		if (insertMode) result.append(visualColumnsFromLine(settings, line, destCol, left, ColumnFormat::DisplayCells));
		result.append(suffixFromVisualColumn(settings, line, right, ColumnFormat::DisplayCells));
		return result;
	}

	// For a move into the rectangle only the uncovered part of the source
	// becomes a gap. In insert mode the adjacent cells can fill that gap.
	const int width = right - left;
	const int gap = destCol - left;
	std::string result = prefixBeforeVisualColumn(settings, line, left, ColumnFormat::DisplayCells);
	int resume = right;
	if (keepSpaces || (!insertMode && destCol < right)) {
		result.append(static_cast<std::size_t>(std::min(gap, width)), ' ');
		resume = std::max(right, destCol);
	} else
		resume = insertMode ? destCol + width : destCol;
	if (resume > right) result.append(visualColumnsFromLine(settings, line, right, resume, ColumnFormat::DisplayCells));
	result.append(payload);
	result.append(suffixFromVisualColumn(settings, line, insertMode ? resume : destCol + width, ColumnFormat::DisplayCells));
	return result;
}

std::string moveStreamVisualColumnsWithinLine(const MREditSetupSettings &settings, std::string_view lineText, int sourceCol1, int sourceCol2, int destCol, std::string_view payload, bool insertMode, bool keepSpaces) {
	const int col1 = std::max(sourceCol1, 0);
	const int col2 = std::max(sourceCol2, col1);
	const int width = col2 - col1;
	int targetCol = std::max(destCol, 0);
	std::string base;
	std::string result;

	if (width <= 0 || targetCol == col1) return std::string(lineText);
	if (keepSpaces && !insertMode) {
		base = prefixBeforeVisualColumn(settings, lineText, col1);
		base.append(static_cast<std::size_t>(width), ' ');
		base.append(suffixFromVisualColumn(settings, lineText, col2));
	} else {
		base = eraseVisualColumnsFromLine(settings, lineText, col1, col2);
		if (targetCol > col2) targetCol -= width;
		else if (targetCol > col1)
			targetCol = col1;
	}
	result = prefixBeforeVisualColumn(settings, base, targetCol);
	result.append(payload.data(), payload.size());
	if (insertMode)
		result.append(suffixFromVisualColumn(settings, base, targetCol));
	else
		result.append(suffixFromVisualColumn(settings, base, targetCol + width));
	return result;
}

std::string indentStreamVisualColumnsWithinLine(const MREditSetupSettings &settings, std::string_view lineText, int sourceCol1, int sourceCol2, int destCol, std::string_view payload, bool insertMode, bool keepSpaces) {
	const int col1 = std::max(sourceCol1, 0);
	const int col2 = std::max(sourceCol2, col1);
	const int width = col2 - col1;
	const int targetCol = std::max(destCol, 0);
	std::string result;

	if (width <= 0 || targetCol == col1) return std::string(lineText);
	if (targetCol > col1) {
		const int gapWidth = targetCol - col1;

		result = prefixBeforeVisualColumn(settings, lineText, col1);
		if (keepSpaces && !insertMode) result.append(static_cast<std::size_t>(width), ' ');
		else
			result.append(static_cast<std::size_t>(gapWidth), ' ');
		result.append(payload.data(), payload.size());
		if (insertMode)
			result.append(suffixFromVisualColumn(settings, lineText, col2));
		else
			result.append(suffixFromVisualColumn(settings, lineText, targetCol + width));
		return result;
	}

	result = prefixBeforeVisualColumn(settings, lineText, targetCol);
	result.append(payload.data(), payload.size());
	if (keepSpaces && !insertMode) result.append(static_cast<std::size_t>(col1 - targetCol), ' ');
	result.append(suffixFromVisualColumn(settings, lineText, col2));
	return result;
}

int nextBlockNumericTabColumn(int column, int tabSize) noexcept {
	const int normalizedTabSize = clampEditFormatTabSize(tabSize);
	const int safeColumn = std::max(1, column);
	return ((safeColumn - 1) / normalizedTabSize + 1) * normalizedTabSize + 1;
}

int prevBlockNumericTabColumn(int column, int tabSize) noexcept {
	const int normalizedTabSize = clampEditFormatTabSize(tabSize);
	const int safeColumn = std::max(1, column);
	if (safeColumn <= 1) return 1;
	return ((safeColumn - 2) / normalizedTabSize) * normalizedTabSize + 1;
}

int blockTabTargetColumn(const MREditSetupSettings &settings, int currentColumn, bool shiftRight) {
	std::string normalizedFormatLine;
	int resolvedLeftMargin = settings.leftMargin;
	int resolvedRightMargin = settings.rightMargin;
	const int safeColumn = std::max(1, currentColumn);

	static_cast<void>(normalizeEditFormatLine(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, normalizedFormatLine, &resolvedLeftMargin, &resolvedRightMargin, nullptr));
	if (shiftRight) {
		const int resolvedTarget = nextResolvedEditFormatTabStopColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, safeColumn);

		if (resolvedTarget > safeColumn) return resolvedTarget;
		return nextBlockNumericTabColumn(safeColumn, settings.tabSize);
	}
	if (safeColumn > resolvedRightMargin) return prevBlockNumericTabColumn(safeColumn, settings.tabSize);
	return prevResolvedEditFormatTabStopColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, safeColumn);
}

int shiftedStreamTabColumn(const MREditSetupSettings &settings, int sourceColumn, bool shiftRight) {
	const int targetColumn = blockTabTargetColumn(settings, sourceColumn + 1, shiftRight);
	return std::max(0, targetColumn - 1);
}

int leadingIndentColumn(const MREditSetupSettings &settings, std::string_view lineText) {
	int visual = 0;

	for (char ch : lineText) {
		if (ch == ' ')
			++visual;
		else if (ch == '\t')
			visual += blockTabDisplayWidth(settings, visual);
		else
			break;
	}
	return visual + 1;
}

int streamLastPartialPrefixUndentWidth(std::string_view lineText, int sourceCol2, const MREditSetupSettings &settings) {
	const int prefixWidth = std::max(sourceCol2, 0);
	const int leadingWidth = std::min(std::max(0, leadingIndentColumn(settings, lineText) - 1), prefixWidth);

	if (leadingWidth <= 0) return 0;
	return leadingWidth - std::min(shiftedStreamTabColumn(settings, leadingWidth, false), leadingWidth);
}

std::string undentStreamLastPartialPrefix(const MREditSetupSettings &settings, std::string_view lineText, int sourceCol2, int removeWidth, bool insertMode, bool keepSpaces) {
	const int width = std::max(removeWidth, 0);

	if (width <= 0) return std::string(lineText);
	if (keepSpaces && !insertMode) {
		std::string result = visualColumnsFromLine(settings, lineText, width, std::max(sourceCol2, width));

		result.append(static_cast<std::size_t>(width), ' ');
		result.append(suffixFromVisualColumn(settings, lineText, sourceCol2));
		return result;
	}
	return eraseVisualColumnsFromLine(settings, lineText, 0, width);
}

std::size_t leadingIndentByteCount(std::string_view lineText) noexcept {
	std::size_t count = 0;

	while (count < lineText.size() && (lineText[count] == ' ' || lineText[count] == '\t'))
		++count;
	return count;
}

std::string lineWithIndentColumn(const MREditSetupSettings &settings, std::string_view lineText, int targetColumn) {
	const std::size_t prefixBytes = leadingIndentByteCount(lineText);
	std::string result = buildEditIndentFill(settings, 1, std::max(1, targetColumn), configuredTabExpandSetting());

	result.append(lineText.data() + prefixBytes, lineText.size() - prefixBytes);
	return result;
}

int visualColumnForLineOffset(const std::string &text, const std::vector<std::size_t> &starts, std::size_t lineIndex, std::size_t targetOffset) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
	if (starts.empty()) return 0;
	lineIndex = std::min(lineIndex, starts.size() - 1);
	const std::size_t lineStart = starts[lineIndex];
	const std::size_t lineEnd = lineContentEndForIndex(text, starts, lineIndex);
	std::size_t offset = lineStart;
	int visual = 0;

	targetOffset = std::min(std::max(targetOffset, lineStart), lineEnd);
	while (offset < targetOffset) {
		std::size_t next = offset;
		std::size_t width = 0;

		if (!nextBlockDisplayChar(text, lineStart, lineEnd, next, width, visual, settings)) break;
		if (next > targetOffset) break;
		visual += static_cast<int>(width);
		offset = next;
	}
	return visual;
}

void setCommittedLineGeometry(MRFEBlockGeometry &geometry, std::size_t firstLine, std::size_t lastLine,
                              MRTextBufferModel::Range range, std::size_t lastContentEnd) {
	geometry = MRFEBlockGeometry();
	geometry.mode = MRFEBlockMode::Line;
	geometry.status = MRFEBlockStatus::Committed;
	geometry.line1 = firstLine;
	geometry.line2 = lastLine;
	geometry.rangeStart = range.start;
	geometry.rangeEnd = range.end;
	geometry.anchor = range.start;
	geometry.cursor = lastContentEnd;
}

void setCommittedStreamGeometry(MRFEBlockGeometry &geometry, const std::string &text, const std::vector<std::size_t> &starts,
                                std::size_t rangeStart, std::size_t rangeEnd, std::size_t base, std::size_t baseLine) {
	// Measure columns inside the slice, then store both corners in document coordinates.
	rangeStart = std::min(rangeStart, text.size());
	rangeEnd = std::clamp(rangeEnd, rangeStart, text.size());
	const std::size_t first = lineIndexForOffset(starts, rangeStart);
	const std::size_t last = lineIndexForOffset(starts, rangeEnd);
	geometry = MRFEBlockGeometry();
	geometry.mode = MRFEBlockMode::Stream;
	geometry.status = MRFEBlockStatus::Committed;
	geometry.hidden = false;
	geometry.rangeStart = geometry.anchor = base + rangeStart;
	geometry.rangeEnd = geometry.cursor = base + rangeEnd;
	geometry.line1 = baseLine + first;
	geometry.line2 = baseLine + last;
	geometry.anchorColumn = visualColumnForLineOffset(text, starts, first, rangeStart);
	geometry.cursorColumn = visualColumnForLineOffset(text, starts, last, rangeEnd);
	geometry.col1 = std::min(geometry.anchorColumn, geometry.cursorColumn);
	geometry.col2 = std::max(geometry.anchorColumn, geometry.cursorColumn);
}

std::string streamKeepSpaceText(std::string_view payload) {
	std::string replacement;

	replacement.reserve(payload.size());
	for (char ch : payload) {
		if (ch == '\r' || ch == '\n') replacement.push_back(ch);
		else
			replacement.push_back(' ');
	}
	return replacement;
}

std::size_t nextTextCharOffset(const std::string &text, std::size_t pos) noexcept {
	char bytes[4];
	std::size_t count = 0;

	if (pos >= text.size()) return text.size();
	if (text[pos] == '\r' && pos + 1 < text.size() && text[pos + 1] == '\n') return std::min(text.size(), pos + 2);
	for (; count < sizeof(bytes) && pos + count < text.size(); ++count)
		bytes[count] = text[pos + count];
	const std::size_t step = TText::next(TStringView(bytes, count));
	return std::min(text.size(), pos + std::max<std::size_t>(step, 1));
}

std::size_t firstTransferCell(const MRTextBufferModel &model, std::size_t start, std::string_view inserted) {
	// An initial LF can complete the destination's CR. The byte boundary
	// inside that pair has no display cell. Retain the exact payload range.
	const bool joinsCR = inserted.front() == '\n' && start != 0 && model.charAt(start - 1) == '\r';
	return start + (joinsCR ? 1 : 0);
}

std::size_t overwriteEndForStreamPayload(const MRTextBufferModel &model, std::size_t start, std::size_t payloadSize) {
	// nextTextCharOffset reads up to four bytes for each overwrite step.
	const std::size_t available = model.lineEnd(start) - start;
	const std::size_t bytes = payloadSize > available / 4 ? available : payloadSize * 4;
	const std::string text = model.document().rangeText({start, start + bytes});
	std::size_t end = 0;
	for (std::size_t i = 0; i < payloadSize && end < text.size(); ++i)
		end = nextTextCharOffset(text, end);
	return start + end;
}

void collectColumnRemoval(const mr::editor::ReadSnapshot &snapshot, const MRFEBlockGeometry &geometry,
                          const MREditSetupSettings &settings, std::vector<ColumnLineReplacement> &replacements) {
	replacements.clear();
	if (geometry.col2 <= geometry.col1) return;
	const bool keepSpaces = settings.columnBlockMove == "LEAVE_SPACE";
	const std::size_t last = snapshot.lineCount() - 1;
	const std::size_t firstLine = std::min(geometry.line1, last);
	const std::size_t lastLine = std::min(geometry.line2, last);
	mr::editor::SnapshotLineReader reader(snapshot, firstLine);
	for (std::size_t line = firstLine; line <= lastLine; ++line) {
		const std::size_t start = reader.offset();
		const std::string_view content = reader.next();
		const std::size_t end = start + content.size();
		std::string replacement = keepSpaces ? clearVisualColumnsFromLine(settings, content, geometry.col1, geometry.col2)
		                                     : eraseVisualColumnsFromLine(settings, content, geometry.col1, geometry.col2, ColumnFormat::DisplayCells);
		if (replacement != content) replacements.push_back({MRTextBufferModel::Range(start, end), std::move(replacement)});
	}
}

void stageColumnLineReplacements(MRTextBufferModel::StagedTransaction &transaction, const std::vector<ColumnLineReplacement> &replacements) {
	for (std::size_t index = replacements.size(); index > 0; --index) {
		const ColumnLineReplacement &replacement = replacements[index - 1];
		transaction.replace(replacement.range, replacement.text);
	}
}

std::string_view payloadView(const std::vector<char> &payload) {
	if (payload.empty()) return std::string_view();
	return std::string_view(payload.data(), payload.size());
}

// Byte offsets track subsequent edits. Normalization and redraw use the two
// logical rows and the half-open display columns, including for a single row.
void commitColumnCorners(MRFEBlockGeometry &block) {
	block.mode = MRFEBlockMode::Column;
	block.status = MRFEBlockStatus::Committed;
	block.anchor = block.rangeStart;
	block.cursor = block.rangeEnd;
	block.virtualAnchorLine = false;
	block.virtualCursorLine = false;
	block.anchorLine = block.line1;
	block.cursorLine = block.line2;
	block.anchorColumn = block.col1;
	block.cursorColumn = block.col2;
}

MRFEBlockGeometry placeColumnRows(std::string &text, const std::vector<std::size_t> &starts, std::size_t targetLine, int destCol,
                                  const std::vector<char> &payload, const std::vector<std::size_t> &rowEnds, std::size_t rowCount,
                                  std::size_t width, bool insertMode,
                                  const std::string &separator, MRTextBufferModel::StagedTransaction *transaction, std::size_t targetOffset) {
	MRFEBlockGeometry block;
	block.line1 = targetLine;
	block.line2 = targetLine + rowCount - 1;
	block.col1 = destCol;
	block.col2 = destCol + static_cast<int>(width);

	// The text contains only the target rows. Output offsets are absolute.
	const MREditSetupSettings settings = configuredEditSetupSettings();
	std::size_t output = targetOffset;
	std::size_t end = 0;
	std::string moved;
	std::size_t payloadStart = 0;
	for (std::size_t row = 0; row < rowCount; ++row) {
		const std::size_t start = row < starts.size() ? starts[row] : text.size();
		if (row != 0) {
			if (row < starts.size()) {
				if (!transaction) moved.append(text, end, start - end);
				output += start - end;
			} else {
				if (transaction) transaction->insert(output, separator);
				else moved.append(separator);
				output += separator.size();
			}
		}
		end = row < starts.size() ? lineContentEndForIndex(text, starts, row) : text.size();
		const std::string_view content(text.data() + start, end - start);
		const std::size_t payloadEnd = rowEnds.empty() ? payloadStart + width : rowEnds[row];
		const std::string_view cells(payload.data() + payloadStart, payloadEnd - payloadStart);
		payloadStart = payloadEnd;
		const std::string replacement = insertMode ? insertVisualColumnsIntoLine(settings, content, destCol, cells)
		                                           : replaceVisualColumnsInLine(settings, content, destCol, width, cells);
		if (row == 0) block.rangeStart = output + offsetInVisualLine(replacement, block.col1);
		if (row + 1 == rowCount) block.rangeEnd = output + offsetInVisualLine(replacement, block.col2);
		if (transaction) transaction->replace(MRTextBufferModel::Range(output, output + content.size()), replacement);
		else moved.append(replacement);
		output += replacement.size();
	}
	if (!transaction) text.replace(0, end, moved);
	commitColumnCorners(block);
	return block;
}

// A move can reproduce the original bytes. In that case the cursor and
// mark change, but the document version and undo history must not.
bool sameBlockMoveText(const MRTextBufferModel::Document &before, const MRTextBufferModel::Document &after) {
	if (before.length() != after.length()) return false;
	std::size_t i = 0, j = 0;
	mr::editor::PieceChunkView left, right;
	for (std::size_t remaining = before.length(); remaining != 0;) {
		if (left.length == 0) left = before.pieceChunk(i++);
		if (right.length == 0) right = after.pieceChunk(j++);
		const std::size_t bytes = std::min(left.length, right.length);
		if (bytes == 0 || (left.data != right.data && std::memcmp(left.data, right.data, bytes) != 0)) return false;
		left.data += bytes;
		right.data += bytes;
		left.length -= bytes;
		right.length -= bytes;
		remaining -= bytes;
	}
	return true;
}

} // namespace


MRFEArenaAllocator::MRFEArenaAllocator() : mStorage() {
}

void MRFEArenaAllocator::clear() noexcept {
	mStorage.clear();
}

bool MRFEArenaAllocator::assign(std::string_view text) {
	mStorage.assign(text.begin(), text.end());
	return true;
}

bool MRFEArenaAllocator::append(std::string_view text) {
	mStorage.insert(mStorage.end(), text.begin(), text.end());
	return true;
}

bool MRFEArenaAllocator::appendFill(std::size_t count, char value) {
	mStorage.insert(mStorage.end(), count, value);
	return true;
}

bool MRFEArenaAllocator::loadFile(const std::string &path, std::string *errorText) {
	std::ifstream in(path, std::ios::in | std::ios::binary | std::ios::ate);
	std::streamoff length = 0;

	clear();
	if (errorText != nullptr) errorText->clear();
	if (!in.is_open()) {
		if (errorText != nullptr) *errorText = "Unable to open block file: " + path;
		return false;
	}
	length = in.tellg();
	if (length < 0) {
		if (errorText != nullptr) *errorText = "Unable to read block file size: " + path;
		return false;
	}
	in.seekg(0, std::ios::beg);
	mStorage.resize(static_cast<std::size_t>(length));
	if (!mStorage.empty()) in.read(mStorage.data(), static_cast<std::streamsize>(mStorage.size()));
	if (!in.good() && !in.eof()) {
		clear();
		if (errorText != nullptr) *errorText = "Error while reading block file: " + path;
		return false;
	}
	return true;
}

bool MRFEArenaAllocator::writeFile(const std::string &path, std::string *errorText) const {
	std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);

	if (errorText != nullptr) errorText->clear();
	if (!out.is_open()) {
		if (errorText != nullptr) *errorText = "Unable to create block file: " + path;
		return false;
	}
	if (!mStorage.empty()) out.write(mStorage.data(), static_cast<std::streamsize>(mStorage.size()));
	if (!out.good()) {
		if (errorText != nullptr) *errorText = "Error while writing block file: " + path;
		return false;
	}
	return true;
}

std::vector<char> MRFEArenaAllocator::release() noexcept {
	std::vector<char> released;

	released.swap(mStorage);
	return released;
}

const char *MRFEArenaAllocator::data() const noexcept {
	return mStorage.empty() ? nullptr : mStorage.data();
}

std::size_t MRFEArenaAllocator::size() const noexcept {
	return mStorage.size();
}

bool MRFEArenaAllocator::empty() const noexcept {
	return mStorage.empty();
}

std::string_view MRFEArenaAllocator::view() const noexcept {
	if (mStorage.empty()) return std::string_view();
	return std::string_view(mStorage.data(), mStorage.size());
}

MRFEBlockOps::MRFEBlockOps() : mGeometry(), mArena() {
}

bool MRFEBlockOps::begin(MRFileEditor &editor, MRFEBlockMode mode) {
	mGeometry = MRFEBlockGeometry();
	mGeometry.mode = mode;
	mGeometry.status = MRFEBlockStatus::Marking;
	mGeometry.hidden = false;
	mGeometry.anchor = editor.cursorOffset();
	mGeometry.cursor = mGeometry.anchor;
	mGeometry.anchorLine = mode == MRFEBlockMode::Column ? editor.blockCursorLineIndex() : editor.displayedCursorLineIndex();
	mGeometry.cursorLine = mGeometry.anchorLine;
	mGeometry.documentVersion = editor.documentVersion();
	switch (mode) {
	case MRFEBlockMode::Column:
		mGeometry.anchorColumn = std::max(0, editor.displayedCursorColumn());
		break;
	case MRFEBlockMode::Line:
	case MRFEBlockMode::Stream:
	case MRFEBlockMode::None:
		mGeometry.anchorColumn = std::max(0, static_cast<int>(editor.columnOfOffset(mGeometry.anchor)));
		break;
	}
	mGeometry.cursorColumn = mGeometry.anchorColumn;
	normalize(editor);
	applySelection(editor);
	applyOverlay(editor);
	return true;
}

bool MRFEBlockOps::beginLine(MRFileEditor &editor) {
	return begin(editor, MRFEBlockMode::Line);
}

bool MRFEBlockOps::beginColumn(MRFileEditor &editor) {
	return begin(editor, MRFEBlockMode::Column);
}

bool MRFEBlockOps::beginStream(MRFileEditor &editor) {
	return begin(editor, MRFEBlockMode::Stream);
}

bool MRFEBlockOps::end(MRFileEditor &editor) {
	if (mGeometry.status == MRFEBlockStatus::Inactive) return false;
	updateFromEditor(editor);
	if (blockGeometryIsEmpty(mGeometry)) {
		clear(editor);
		return true;
	}
	mGeometry.status = MRFEBlockStatus::Committed;
	applySelection(editor);
	applyOverlay(editor);
	return true;
}

bool MRFEBlockOps::clear(MRFileEditor &editor) {
	mGeometry = MRFEBlockGeometry();
	deactivateVisual(editor);
	return true;
}

bool MRFEBlockOps::toggleVisibility(MRFileEditor &editor) {
	if (mGeometry.status == MRFEBlockStatus::Inactive) return false;
	mGeometry.hidden = !mGeometry.hidden;
	if (mGeometry.hidden) deactivateVisual(editor);
	else {
		applySelection(editor);
		applyOverlay(editor);
	}
	return true;
}

bool MRFEBlockOps::updateFromEditor(MRFileEditor &editor) {
	if (mGeometry.status == MRFEBlockStatus::Inactive) return false;
	mGeometry.cursor = editor.cursorOffset();
	mGeometry.cursorLine = mGeometry.mode == MRFEBlockMode::Column ? editor.blockCursorLineIndex() : editor.displayedCursorLineIndex();
	switch (mGeometry.mode) {
	case MRFEBlockMode::Column:
		mGeometry.cursorColumn = std::max(0, editor.displayedCursorColumn());
		break;
	case MRFEBlockMode::Line:
	case MRFEBlockMode::Stream:
	case MRFEBlockMode::None:
		mGeometry.cursorColumn = std::max(0, static_cast<int>(editor.columnOfOffset(mGeometry.cursor)));
		break;
	}
	normalize(editor);
	if (!mGeometry.hidden) {
		applySelection(editor);
		applyOverlay(editor);
	}
	return true;
}

bool MRFEBlockOps::adoptMouseSelection(MRFileEditor &editor, unsigned short modifiers) {
	const bool ctrl = (modifiers & kbCtrlShift) != 0;
	const bool alt = (modifiers & kbAltShift) != 0;
	const bool line = ctrl && alt;
	const bool column = !line && alt;
	const bool stream = !line && !column && (ctrl || (modifiers & kbShift) != 0);
	if (!column && !line && !stream) return false;
	if (columnBlockTraceEnabled()) {
		std::ostringstream trace;
		trace << "adopt-input modifiers=" << modifiers << " mode=" << (column ? "column" : line ? "line" : "stream")
		      << " selectionAnchor=" << editor.selectionAnchorOffset() << " selectionCursor=" << editor.selectionCursorOffset()
		      << " cursor=" << editor.cursorOffset() << " lineCount=" << editor.bufferModel().lineCount() << " length=" << editor.bufferModel().length();
		appendColumnBlockTrace(trace.str());
	}

	mGeometry = MRFEBlockGeometry();
	mGeometry.mode = column ? MRFEBlockMode::Column : line ? MRFEBlockMode::Line : MRFEBlockMode::Stream;
	mGeometry.status = MRFEBlockStatus::Committed;
	mGeometry.hidden = false;
	mGeometry.documentVersion = editor.documentVersion();
	mGeometry.anchor = editor.selectionAnchorOffset();
	mGeometry.cursor = editor.selectionCursorOffset();
	mGeometry.anchorLine = editor.lineIndexOfOffset(mGeometry.anchor);
	mGeometry.cursorLine = editor.lineIndexOfOffset(mGeometry.cursor);
	if (column) {
		int anchorColumn = 0;
		int cursorColumn = 0;
		std::size_t anchorLine = 0;
		std::size_t cursorLine = 0;
		if (editor.lastMouseSelectionColumns(anchorColumn, cursorColumn)) {
			mGeometry.anchorColumn = std::max(anchorColumn, 0);
			mGeometry.cursorColumn = std::max(cursorColumn, 0);
		}
		if (editor.lastMouseSelectionLines(anchorLine, cursorLine)) {
			mGeometry.anchorLine = anchorLine;
			mGeometry.cursorLine = cursorLine;
		}
	} else {
		if (line && mGeometry.anchor != mGeometry.cursor) {
			if (mGeometry.anchor > mGeometry.cursor)
				mGeometry.anchor = lineBlockEndpointOffset(editor, mGeometry.anchor);
			else
				mGeometry.cursor = lineBlockEndpointOffset(editor, mGeometry.cursor);
		}
		mGeometry.anchorColumn = std::max(0, static_cast<int>(editor.columnOfOffset(mGeometry.anchor)));
		mGeometry.cursorColumn = std::max(0, static_cast<int>(editor.columnOfOffset(mGeometry.cursor)));
	}
	normalize(editor);
	if (columnBlockTraceEnabled()) {
		std::ostringstream trace;
		trace << "adopt-normalized mode=" << blockModeName(mGeometry.mode) << " anchor=" << mGeometry.anchor << " cursor=" << mGeometry.cursor
		      << " anchorColumn=" << mGeometry.anchorColumn << " cursorColumn=" << mGeometry.cursorColumn << " line1=" << mGeometry.line1 << " line2=" << mGeometry.line2
		      << " col1=" << mGeometry.col1 << " col2=" << mGeometry.col2 << " rangeStart=" << mGeometry.rangeStart << " rangeEnd=" << mGeometry.rangeEnd;
		appendColumnBlockTrace(trace.str());
	}
	if (blockGeometryIsEmpty(mGeometry)) {
		clear(editor);
		return true;
	}
	applySelection(editor);
	applyOverlay(editor);
	return true;
}

bool MRFEBlockOps::refreshVisual(MRFileEditor &editor) {
	if (mGeometry.status == MRFEBlockStatus::Inactive) return false;
	if (mGeometry.hidden) deactivateVisual(editor);
	else {
		normalize(editor);
		applySelection(editor);
		applyOverlay(editor);
	}
	return true;
}

bool MRFEBlockOps::remapAfterEditorChange(MRFileEditor &editor) {
	const MRTextBufferModel::DocumentChangeSet &change = editor.lastDocumentChangeSet();
	const std::size_t oldLength = change.oldLength;
	const std::size_t newLength = change.newLength;
	const MRTextBufferModel::Range touched = change.touchedRange.normalized();
	const long long delta = static_cast<long long>(newLength) - static_cast<long long>(oldLength);
	const std::size_t touchedLength = touched.length();
	const std::size_t editStart = std::min(touched.start, oldLength);
	std::size_t replacedOldLength = touchedLength;

	if (mGeometry.status == MRFEBlockStatus::Inactive || !change.changed || mGeometry.documentVersion != change.oldVersion || editor.documentVersion() != change.newVersion) return false;
	if (delta >= 0) {
		const std::size_t deltaUnsigned = static_cast<std::size_t>(delta);
		replacedOldLength = touchedLength > deltaUnsigned ? touchedLength - deltaUnsigned : 0;
	}
	if (replacedOldLength > oldLength - editStart) replacedOldLength = oldLength - editStart;
	const std::size_t oldEditEnd = editStart + replacedOldLength;

	const bool emptyEndpoints = mGeometry.anchor == mGeometry.cursor;
	const bool anchorStartsBlock = mGeometry.anchor < mGeometry.cursor;
	const BlockOffsetAffinity endAffinity = mGeometry.mode == MRFEBlockMode::Stream ? BlockOffsetAffinity::End : BlockOffsetAffinity::EndWithinReplacement;
	const BlockOffsetAffinity anchorAffinity = !emptyEndpoints && !anchorStartsBlock ? endAffinity : BlockOffsetAffinity::Start;
	const BlockOffsetAffinity cursorAffinity = !emptyEndpoints && anchorStartsBlock ? endAffinity : BlockOffsetAffinity::Start;
	mGeometry.anchor = remapBlockOffsetForDocumentChange(mGeometry.anchor, oldLength, newLength, editStart, oldEditEnd, delta, anchorAffinity);
	mGeometry.cursor = remapBlockOffsetForDocumentChange(mGeometry.cursor, oldLength, newLength, editStart, oldEditEnd, delta, cursorAffinity);
	if (mGeometry.mode != MRFEBlockMode::Column) {
		mGeometry.anchorColumn = std::max(0, static_cast<int>(editor.columnOfOffset(mGeometry.anchor)));
		mGeometry.cursorColumn = std::max(0, static_cast<int>(editor.columnOfOffset(mGeometry.cursor)));
	} else {
		const std::size_t realLineCount = std::max<std::size_t>(1, editor.bufferModel().lineCount());
		// Only a deliberately virtual row may remain beyond the new EOF.
		// A real last row can move up when an earlier line break is deleted.
		if (!mGeometry.virtualAnchorLine || mGeometry.anchorLine < realLineCount) {
			mGeometry.anchorLine = editor.lineIndexOfOffset(mGeometry.anchor);
			mGeometry.virtualAnchorLine = false;
		}
		if (!mGeometry.virtualCursorLine || mGeometry.cursorLine < realLineCount) {
			mGeometry.cursorLine = editor.lineIndexOfOffset(mGeometry.cursor);
			mGeometry.virtualCursorLine = false;
		}
	}
	mGeometry.documentVersion = change.newVersion;
	if (mGeometry.hidden) return true;
	normalize(editor);
	applySelection(editor);
	applyOverlay(editor);
	return true;
}

bool MRFEBlockOps::moveCursorToStart(MRFileEditor &editor) {
	if (!hasVisibleBlock()) return false;
	editor.setCursorOffset(mGeometry.rangeStart);
	return true;
}

bool MRFEBlockOps::moveCursorToEnd(MRFileEditor &editor) {
	if (!hasVisibleBlock()) return false;
	editor.setCursorOffset(mGeometry.rangeEnd);
	return true;
}

bool MRFEBlockOps::captureCurrentBlockPayload(MRFileEditor &editor, MRFEArenaAllocator &arena, std::string *errorText) {
	if (hasVisibleBlock() && mGeometry.mode != MRFEBlockMode::Stream) {
		arena.clear();
		if (errorText != nullptr) *errorText = "Only stream blocks can be saved to a file.";
		return false;
	}
	return captureTransferPayload(editor, arena, errorText);
}

bool MRFEBlockOps::insertPayloadAsStreamBlock(MRFileEditor &editor, const MRFEArenaAllocator &arena, std::string *errorText) {
	std::size_t start = editor.selectionStartOffset();
	std::size_t end = editor.selectionEndOffset();
	const int paddingColumns = editor.hasTextSelection() ? 0 : editor.paddingColumnsBeforeInsertAtCursor();
	MRFEArenaAllocator insertArena;
	MRTextBufferModel::StagedTransaction transaction(editor.readSnapshot(), "load-stream-block");

	if (errorText != nullptr) errorText->clear();
	if (editor.isReadOnly()) {
		if (errorText != nullptr) *errorText = "Editor is read-only.";
		return false;
	}
	if (paddingColumns > 0) static_cast<void>(insertArena.appendFill(static_cast<std::size_t>(paddingColumns), ' '));
	static_cast<void>(insertArena.append(arena.view()));
	if (end < start) std::swap(start, end);
	transaction.replace(MRTextBufferModel::Range(start, end), insertArena.view());
	if (!editor.applyStagedTransaction(transaction, start + insertArena.size(), start + insertArena.size(), start + insertArena.size(), true).applied()) {
		if (errorText != nullptr) *errorText = "Unable to insert block payload.";
		return false;
	}
	start += static_cast<std::size_t>(std::max(0, paddingColumns));
	return setCommittedStream(editor, start, start + arena.size());
}

bool MRFEBlockOps::runBlockOperation(MRFileEditor &editor, BlockOperation operation, std::string *errorText) {
	switch (operation) {
	case BlockOperation::Copy:
		return runWindowBlockOperation(editor, *this, editor, 0, 0, BlockOperation::Copy, errorText);
	case BlockOperation::Move:
		return executeCursorMove(editor, errorText);
	case BlockOperation::Delete:
		return removeCurrentBlock(editor, operation, errorText);
	case BlockOperation::Indent:
		return shiftCurrentBlockToTab(editor, true, errorText);
	case BlockOperation::Undent:
		return shiftCurrentBlockToTab(editor, false, errorText);
	}
	if (errorText != nullptr) *errorText = "No block operation selected.";
	return false;
}

bool MRFEBlockOps::executeCursorMove(MRFileEditor &editor, std::string *errorText) {
	std::vector<ColumnLineReplacement> columnReplacements;
	MRFEArenaAllocator transferArena;
	std::vector<std::size_t> columnRowEnds;
	std::vector<char> payloadStorage;
	MRFEBlockGeometry sourceGeometry;
	MRFEBlockGeometry targetGeometry;
	std::size_t targetCursor = 0;
	std::size_t cursor = 0;

	if (errorText != nullptr) errorText->clear();
	if (editor.isReadOnly()) {
		if (errorText != nullptr) *errorText = "Editor is read-only.";
		return false;
	}
	if (!hasVisibleBlock()) {
		if (errorText != nullptr) *errorText = "No visible block marked.";
		return false;
	}
	normalize(editor);
	sourceGeometry = mGeometry;
	targetCursor = editor.cursorOffset();
	const bool singleLineStream = sourceGeometry.mode == MRFEBlockMode::Stream && sourceGeometry.line1 == sourceGeometry.line2;
	if ((sourceGeometry.mode == MRFEBlockMode::Column || singleLineStream) && editor.lineIndexOfOffset(targetCursor) == sourceGeometry.line1) {
		const int destCol = std::max(0, editor.displayedCursorColumn());
		if (singleLineStream) return shiftCurrentStreamBlockHorizontally(editor, destCol, StreamHorizontalShiftMode::MoveToCursor, errorText);
		return shiftCurrentColumnBlockHorizontally(editor, destCol, ColumnHorizontalShiftMode::UseEditorInsertMode, errorText);
	}
	const auto snapshot = editor.readSnapshot();
	if (sourceGeometry.mode == MRFEBlockMode::Column) {
		if (!captureColumnRows(snapshot, sourceGeometry, transferArena, &columnRowEnds)) return false;
	} else if (!captureTransferPayload(editor, transferArena, errorText)) return false;
	payloadStorage = transferArena.release();
	const std::string_view payload = payloadView(payloadStorage);
	if (payload.empty()) {
		if (errorText != nullptr) *errorText = "Block payload is empty.";
		return false;
	}

	// Resolve the destination after removal on a private piece table. Replay
	// the same ranges as a single version-checked edit on the live document.
	MRTextBufferModel::Document working;
	working.restoreFromSnapshot(snapshot);
	MRTextBufferModel::StagedTransaction transaction(snapshot, "move-block");
	auto replace = [&](MRTextBufferModel::Range range, std::string_view bytes) {
		transaction.replace(range, bytes);
		working.replace(range, bytes);
	};
	switch (sourceGeometry.mode) {
	case MRFEBlockMode::Stream: {
		const std::size_t eraseStart = sourceGeometry.rangeStart;
		const std::size_t eraseEnd = sourceGeometry.rangeEnd;
		const std::size_t eraseLength = eraseEnd - eraseStart;
		const int paddingColumns = editor.paddingColumnsBeforeInsertAtCursor();
		const bool keepSpaces = configuredEditSetupSettings().columnBlockMove == "LEAVE_SPACE";
		std::string insertion;
		std::string sourceReplacement;
		std::size_t insertOffset = targetCursor;

		if (targetCursor > eraseStart && targetCursor < eraseEnd) {
			if (errorText != nullptr) *errorText = "Move target is inside the block.";
			return false;
		}
		if (targetCursor >= eraseEnd && !keepSpaces) insertOffset = targetCursor - eraseLength;
		else if (targetCursor >= eraseStart && !keepSpaces)
			insertOffset = eraseStart;
		if (paddingColumns > 0) insertion.append(static_cast<std::size_t>(paddingColumns), ' ');
		insertion.append(payload.data(), payload.size());
		if (keepSpaces) sourceReplacement = streamKeepSpaceText(payload);
		replace({eraseStart, eraseEnd}, sourceReplacement);
		const std::size_t overwrite = editor.insertModeEnabled() ? 0 : std::min(working.length() - insertOffset, insertion.size());
		replace({insertOffset, insertOffset + overwrite}, insertion);

		const std::size_t start = insertOffset + static_cast<std::size_t>(std::max(0, paddingColumns));
		const std::size_t end = insertOffset + insertion.size();
		const std::size_t base = working.lineStart(start);
		const std::size_t first = working.lineIndex(base);
		const std::string rows = working.rangeText({base, working.nextLine(end)});
		setCommittedStreamGeometry(targetGeometry, rows, lineStartsForText(rows), start - base, end - base, base, first);
		cursor = targetGeometry.rangeStart;
		break;
	}
	case MRFEBlockMode::Line: {
		const std::size_t insertStart = editor.bufferModel().lineStart(targetCursor);
		const std::size_t eraseStart = sourceGeometry.rangeStart;
		const std::size_t eraseEnd = sourceGeometry.rangeEnd;
		const std::size_t eraseLength = eraseEnd - eraseStart;
		std::size_t insertOffset = insertStart;

		if (insertStart > eraseStart && insertStart < eraseEnd) {
			if (errorText != nullptr) *errorText = "Move target is inside the block.";
			return false;
		}
		if (insertStart >= eraseEnd) insertOffset = insertStart - eraseLength;
		else if (insertStart >= eraseStart)
			insertOffset = eraseStart;
		replace({eraseStart, eraseEnd}, {});
		const std::size_t rows = sourceGeometry.line2 - sourceGeometry.line1 + 1;
		std::size_t end = insertOffset;
		if (!editor.insertModeEnabled()) end = mr::editor::lineindex::advanceAcrossPieces(working, working.lineStart(insertOffset), rows);
		replace({insertOffset, end}, payload);
		const std::size_t base = working.lineStart(insertOffset);
		const std::size_t first = working.lineIndex(base);
		std::size_t lastStart = rows == 1 ? base : mr::editor::lineindex::advanceAcrossPieces(working, base, rows - 1);
		std::size_t last = first + rows - 1;
		if (lastStart == working.length()) {
			lastStart = working.lineStart(lastStart);
			last = working.lineIndex(lastStart);
		}
		setCommittedLineGeometry(targetGeometry, first, last, {base, working.nextLine(lastStart)}, working.lineEnd(lastStart));
		cursor = targetGeometry.rangeStart;
		break;
	}
	case MRFEBlockMode::Column: {
		const std::size_t targetLine = editor.lineIndexOfOffset(targetCursor);
		const std::size_t rowCount = sourceGeometry.line2 >= sourceGeometry.line1 ? sourceGeometry.line2 - sourceGeometry.line1 + 1 : 0;
		const std::size_t width = sourceGeometry.col2 > sourceGeometry.col1 ? static_cast<std::size_t>(sourceGeometry.col2 - sourceGeometry.col1) : 0;
		const bool rowsOverlap = targetLine <= sourceGeometry.line2 && targetLine + (rowCount == 0 ? 0 : rowCount - 1) >= sourceGeometry.line1;
		const MREditSetupSettings settings = configuredEditSetupSettings();
		const bool leaveColumnSpace = settings.columnBlockMove == "LEAVE_SPACE";
		int destCol = std::max(0, editor.displayedCursorColumn());

		if (rowCount == 0 || width == 0 || rowCount > payloadStorage.size() / width || (!columnRowEnds.empty() && columnRowEnds.size() != rowCount)) {
			if (errorText != nullptr) *errorText = "Column block payload geometry is invalid.";
			return false;
		}
		if (rowsOverlap && destCol > sourceGeometry.col1 && destCol < sourceGeometry.col2) {
			if (errorText != nullptr) *errorText = "Move target overlaps the column block.";
			return false;
		}
		if (!leaveColumnSpace && rowsOverlap && destCol >= sourceGeometry.col2) destCol -= static_cast<int>(width);
		collectColumnRemoval(snapshot, sourceGeometry, settings, columnReplacements);
		if (!columnReplacements.empty()) {
			const std::size_t begin = columnReplacements.front().range.start;
			const std::size_t end = columnReplacements.back().range.end;
			const std::string original = working.rangeText({begin, end});
			std::string removed;
			removed.reserve(original.size());
			std::size_t offset = begin;
			for (const ColumnLineReplacement &replacement : columnReplacements) {
				removed.append(original, offset - begin, replacement.range.start - offset);
				removed.append(replacement.text);
				offset = replacement.range.end;
			}
			replace({begin, end}, removed);
		}

		// Removing a short row can join CR and LF across two pieces.
		std::size_t base = working.lineStartByIndex(targetLine);
		const std::size_t end = mr::editor::lineindex::advanceAcrossPieces(working, base, rowCount);
		std::string separator;
		std::string padding;
		if (end == working.length()) {
			const auto &document = editor.bufferModel().document();
			separator = document.rangeText({document.lineEnd(0), document.nextLine(0)});
			if (separator.empty()) separator = "\n";
			const std::size_t lines = working.lineCount();
			if (targetLine >= lines) {
				base = end;
				if (separator == "\n" && base > 0 && working.charAt(base - 1) == '\r') padding += separator;
				for (std::size_t line = lines; line <= targetLine; ++line) padding += separator;
			}
		}
		std::string rows = working.rangeText({base, end});
		targetGeometry = placeColumnRows(rows, lineStartsForText(rows), targetLine, destCol, payloadStorage, columnRowEnds, rowCount, width,
		                                 editor.insertModeEnabled(), separator, nullptr, base + padding.size());
		if (!padding.empty()) rows.insert(0, padding);
		replace({base, end}, rows);
		cursor = targetGeometry.rangeStart;
		break;
	}
	case MRFEBlockMode::None:
		if (errorText != nullptr) *errorText = "No block mode selected.";
		return false;
	}

	if (!sameBlockMoveText(editor.bufferModel().document(), working)) {
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true, MRFileEditor::ChangeScope::WholeDocument).applied()) {
			if (errorText != nullptr) *errorText = "Unable to move block.";
			return false;
		}
	} else
		editor.setCursorOffset(cursor);
	mGeometry = targetGeometry;
	mGeometry.documentVersion = editor.documentVersion();
	applySelection(editor);
	applyOverlay(editor);
	return true;
}

bool MRFEBlockOps::runWindowBlockOperation(MRFileEditor &sourceEditor, MRFEBlockOps &targetOps, MRFileEditor &targetEditor, int sourceWindowId, int targetWindowId, BlockOperation operation, std::string *errorText) {
	MRFEArenaAllocator transferArena;
	TransferMessage message;

	if (operation == BlockOperation::Copy) {
		if (!prepareTransferMessage(sourceEditor, sourceWindowId, targetWindowId, TransferMode::Copy, transferArena, message, errorText)) return false;
		return targetOps.insertTransferMessage(targetEditor, message, errorText);
	}
	if (operation != BlockOperation::Move) {
		if (errorText != nullptr) *errorText = "Window block operation must be copy or move.";
		return false;
	}
	if (&sourceEditor == &targetEditor) return executeCursorMove(sourceEditor, errorText);
	if (sourceEditor.isReadOnly()) {
		if (errorText != nullptr) *errorText = "Source editor is read-only.";
		return false;
	}
	if (!prepareTransferMessage(sourceEditor, sourceWindowId, targetWindowId, TransferMode::Move, transferArena, message, errorText)) return false;
	if (!targetOps.insertTransferMessage(targetEditor, message, errorText)) return false;
	return removeCurrentBlock(sourceEditor, operation, errorText);
}

bool MRFEBlockOps::removeCurrentBlock(MRFileEditor &editor, BlockOperation operation, std::string *errorText) {
	const bool moving = operation == BlockOperation::Move;
	MRTextBufferModel::StagedTransaction transaction(editor.readSnapshot(), moving ? "move-block" : "delete-block");

	if (errorText != nullptr) errorText->clear();
	if (editor.isReadOnly()) {
		if (errorText != nullptr) *errorText = "Editor is read-only.";
		return false;
	}
	if (!hasVisibleBlock()) {
		if (errorText != nullptr) *errorText = "No visible block marked.";
		return false;
	}
	normalize(editor);
	const MRTextBufferModel::Range range(mGeometry.rangeStart, mGeometry.rangeEnd);
	if (range.start > range.end || range.end > editor.bufferLength()) {
		if (errorText != nullptr) *errorText = "Block range is outside the editor buffer.";
		return false;
	}
	std::size_t cursor = range.start;
	switch (mGeometry.mode) {
	case MRFEBlockMode::Stream:
	case MRFEBlockMode::Line:
		if (!range.empty()) {
			if (mGeometry.mode == MRFEBlockMode::Stream && configuredEditSetupSettings().columnBlockMove == "LEAVE_SPACE")
				transaction.replace(range, streamKeepSpaceText(editor.bufferModel().document().rangeText(range)));
			else
				transaction.erase(range);
		}
		break;
	case MRFEBlockMode::Column: {
		std::vector<ColumnLineReplacement> replacements;
		collectColumnRemoval(editor.readSnapshot(), mGeometry, configuredEditSetupSettings(), replacements);
		if (!replacements.empty()) cursor = replacements.front().range.start;
		stageColumnLineReplacements(transaction, replacements);
		break;
	}
	case MRFEBlockMode::None:
		if (errorText != nullptr) *errorText = "No block mode selected.";
		return false;
	}
	if (transaction.empty()) {
		clear(editor);
		editor.setCursorOffset(cursor);
		return true;
	}
	if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
		if (errorText != nullptr) *errorText = moving ? "Unable to move block." : "Unable to delete block.";
		return false;
	}
	mGeometry = MRFEBlockGeometry();
	deactivateVisual(editor);
	editor.setCursorOffset(cursor);
	return true;
}

bool MRFEBlockOps::shiftCurrentColumnBlockToTab(MRFileEditor &editor, bool indent, std::string *errorText) {
	const MREditSetupSettings settings = configuredEditSetupSettings();

	if (errorText != nullptr) errorText->clear();
	normalize(editor);
	if (mGeometry.mode != MRFEBlockMode::Column) {
		if (errorText != nullptr) *errorText = "Column block required.";
		return false;
	}
	const int targetColumn = blockTabTargetColumn(settings, mGeometry.col1 + 1, indent);
	const int destCol = std::max(0, targetColumn - 1);
	return shiftCurrentColumnBlockHorizontally(editor, destCol, ColumnHorizontalShiftMode::UseEditorInsertMode, errorText);
}

bool MRFEBlockOps::shiftCurrentStreamBlockHorizontally(MRFileEditor &editor, int destCol, StreamHorizontalShiftMode mode, std::string *errorText) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
	std::string text;
	std::vector<std::size_t> starts;
	std::vector<ColumnLineReplacement> replacements;
	MRFEBlockGeometry sourceGeometry;
	MRFEBlockGeometry targetGeometry;
	MRTextBufferModel::StagedTransaction transaction(editor.readSnapshot(), destCol > mGeometry.col1 ? "indent-stream-block" : "shift-stream-block");

	if (errorText != nullptr) errorText->clear();
	if (editor.isReadOnly()) {
		if (errorText != nullptr) *errorText = "Editor is read-only.";
		return false;
	}
	if (!hasVisibleBlock()) {
		if (errorText != nullptr) *errorText = "No visible block marked.";
		return false;
	}
	normalize(editor);
	if (mGeometry.mode != MRFEBlockMode::Stream) {
		if (errorText != nullptr) *errorText = "Stream block required.";
		return false;
	}
	sourceGeometry = mGeometry;
	// Include the preceding row so a deletion that joins CR and LF can
	// change the line number inside the slice without moving its origin.
	const auto &document = editor.bufferModel().document();
	const std::size_t baseLine = sourceGeometry.line1 == 0 ? 0 : sourceGeometry.line1 - 1;
	const std::size_t base = document.lineStartByIndex(baseLine);
	sourceGeometry.line1 -= baseLine;
	sourceGeometry.line2 -= baseLine;
	sourceGeometry.rangeStart -= base;
	sourceGeometry.rangeEnd -= base;
	auto readRows = [&]() {
		const std::size_t end = mr::editor::lineindex::advanceAcrossPieces(document, base, sourceGeometry.line2 + 2);
		text = document.rangeText({base, end});
		starts = lineStartsForText(text);
	};
	readRows();
	if (starts.empty() || sourceGeometry.rangeStart > text.size() || sourceGeometry.rangeEnd > text.size() || sourceGeometry.rangeStart >= sourceGeometry.rangeEnd) {
		if (errorText != nullptr) *errorText = "Stream block range is outside the editor buffer.";
		return false;
	}
	const bool insertMode = editor.insertModeEnabled();
	const bool keepSpaces = settings.columnBlockMove == "LEAVE_SPACE";
	const bool indentToTab = mode == StreamHorizontalShiftMode::IndentToTab;
	const bool shiftRight = destCol > sourceGeometry.col1;
	const std::size_t firstLine = sourceGeometry.line1;
	const std::size_t lastLine = std::min(sourceGeometry.line2, starts.size() - 1);
	const std::size_t firstLineStart = starts[std::min(firstLine, starts.size() - 1)];
	const std::size_t lastLineStart = starts[lastLine];
	const std::size_t lastLineBlockEnd = lastLine + 1 < starts.size() ? starts[lastLine + 1] : text.size();
	const bool targetStartAtLineStart = sourceGeometry.rangeStart <= firstLineStart;
	const bool targetEndAtLineStart = sourceGeometry.rangeEnd <= lastLineStart;
	const bool targetEndAfterWholeLine = !targetEndAtLineStart && sourceGeometry.rangeEnd >= lastLineBlockEnd;
	int targetStartColumn = 0;
	int targetEndColumn = 0;
	int wholeLineIndentColumn = 0;
	for (std::size_t line = firstLine; line <= lastLine; ++line) {
		const std::size_t lineStart = starts[line];
		const std::size_t lineContentEnd = lineContentEndForIndex(text, starts, line);
		const std::size_t lineBlockEnd = line + 1 < starts.size() ? starts[line + 1] : text.size();
		if (sourceGeometry.rangeStart > lineStart || sourceGeometry.rangeEnd < lineBlockEnd) continue;
		const std::string_view lineText(text.data() + lineStart, lineContentEnd - lineStart);
		if (lineText.find_first_not_of(" \t") == std::string_view::npos) continue;
		const int currentColumn = leadingIndentColumn(settings, lineText);
		if (wholeLineIndentColumn == 0 || currentColumn < wholeLineIndentColumn) wholeLineIndentColumn = currentColumn;
	}
	const int wholeLineTargetColumn = wholeLineIndentColumn == 0 ? 0 : blockTabTargetColumn(settings, wholeLineIndentColumn, shiftRight);
	const int wholeLineIndentDelta = wholeLineTargetColumn - wholeLineIndentColumn;

	for (std::size_t line = firstLine; line <= lastLine; ++line) {
		const std::size_t lineStart = starts[line];
		const std::size_t lineContentEnd = lineContentEndForIndex(text, starts, line);
		const std::size_t lineBlockEnd = line + 1 < starts.size() ? starts[line + 1] : text.size();
		const bool wholeLine = sourceGeometry.rangeStart <= lineStart && sourceGeometry.rangeEnd >= lineBlockEnd;
		const bool firstPartial = line == firstLine && sourceGeometry.rangeStart > lineStart && sourceGeometry.rangeStart < lineContentEnd;
		const bool lastPartial = line == lastLine && sourceGeometry.rangeEnd > lineStart && sourceGeometry.rangeEnd <= lineContentEnd;

		if (wholeLine) {
			const std::string_view lineText(text.data() + lineStart, lineContentEnd - lineStart);
			if (lineText.find_first_not_of(" \t") == std::string_view::npos) continue;
			const int currentColumn = leadingIndentColumn(settings, lineText);
			const int targetColumn = std::max(1, currentColumn + wholeLineIndentDelta);
			const std::string replacement = lineWithIndentColumn(settings, lineText, targetColumn);

			if (replacement.size() != lineContentEnd - lineStart || replacement != lineText) replacements.push_back(ColumnLineReplacement{MRTextBufferModel::Range(base + lineStart, base + lineContentEnd), replacement});
		} else if (firstPartial || (firstLine == lastLine && sourceGeometry.rangeStart < sourceGeometry.rangeEnd)) {
			const std::string_view lineText(text.data() + lineStart, lineContentEnd - lineStart);
			const int sourceCol1 = visualColumnForLineOffset(text, starts, line, sourceGeometry.rangeStart);
			const int sourceCol2 = firstLine == lastLine ? visualColumnForLineOffset(text, starts, line, sourceGeometry.rangeEnd) : visualWidthOfLine(settings, lineText);
			int targetCol = indentToTab ? shiftedStreamTabColumn(settings, sourceCol1, shiftRight) : std::max(0, destCol);
			int targetGeometryCol = targetCol;
			const std::string payload = visualColumnsFromLine(settings, lineText, sourceCol1, sourceCol2);

			if (!indentToTab && !(keepSpaces && !insertMode)) {
				const int width = std::max(0, sourceCol2 - sourceCol1);

				if (targetGeometryCol > sourceCol2) targetGeometryCol -= width;
				else if (targetGeometryCol > sourceCol1)
					targetGeometryCol = sourceCol1;
			}
			const std::string replacement = indentToTab ? indentStreamVisualColumnsWithinLine(settings, lineText, sourceCol1, sourceCol2, targetCol, payload, insertMode, keepSpaces)
			                                            : moveStreamVisualColumnsWithinLine(settings, lineText, sourceCol1, sourceCol2, targetCol, payload, insertMode, keepSpaces);

			if (line == firstLine) targetStartColumn = targetGeometryCol;
			if (line == lastLine) targetEndColumn = targetGeometryCol + std::max(0, sourceCol2 - sourceCol1);
			if (replacement.size() != lineContentEnd - lineStart || replacement != lineText) replacements.push_back(ColumnLineReplacement{MRTextBufferModel::Range(base + lineStart, base + lineContentEnd), replacement});
			if (firstLine == lastLine) break;
		} else if (lastPartial) {
			const std::string_view lineText(text.data() + lineStart, lineContentEnd - lineStart);
			const int sourceCol1 = 0;
			const int sourceCol2 = visualColumnForLineOffset(text, starts, line, sourceGeometry.rangeEnd);
			int targetCol = indentToTab ? shiftedStreamTabColumn(settings, sourceCol1, shiftRight) : std::max(0, destCol);
			int targetGeometryCol = targetCol;
			int targetWidth = std::max(0, sourceCol2 - sourceCol1);
			const std::string payload = visualColumnsFromLine(settings, lineText, sourceCol1, sourceCol2);
			std::string replacement;

			if (!indentToTab && !(keepSpaces && !insertMode)) {
				if (targetGeometryCol > sourceCol2) targetGeometryCol -= targetWidth;
				else if (targetGeometryCol > sourceCol1)
					targetGeometryCol = sourceCol1;
			}
			if (indentToTab && !shiftRight) {
				const int removedWidth = streamLastPartialPrefixUndentWidth(lineText, sourceCol2, settings);

				replacement = undentStreamLastPartialPrefix(settings, lineText, sourceCol2, removedWidth, insertMode, keepSpaces);
				if (!(keepSpaces && !insertMode)) targetWidth = std::max(0, targetWidth - removedWidth);
			} else
				replacement = indentToTab ? indentStreamVisualColumnsWithinLine(settings, lineText, sourceCol1, sourceCol2, targetCol, payload, insertMode, keepSpaces)
				                          : moveStreamVisualColumnsWithinLine(settings, lineText, sourceCol1, sourceCol2, targetCol, payload, insertMode, keepSpaces);

			targetEndColumn = targetGeometryCol + targetWidth;
			if (replacement.size() != lineContentEnd - lineStart || replacement != lineText) replacements.push_back(ColumnLineReplacement{MRTextBufferModel::Range(base + lineStart, base + lineContentEnd), replacement});
		}
	}
	if (!replacements.empty()) {
		stageColumnLineReplacements(transaction, replacements);
		const std::size_t cursor = base + sourceGeometry.rangeStart;
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
			if (errorText != nullptr) *errorText = "Unable to shift stream block.";
			return false;
		}
		readRows();
	}
	if (starts.empty()) {
		if (errorText != nullptr) *errorText = "Stream block range is outside the editor buffer.";
		return false;
	}
	const std::size_t targetFirstLine = std::min(firstLine, starts.size() - 1);
	const std::size_t targetLastLine = std::min(lastLine, starts.size() - 1);
	const std::size_t targetRangeStart = targetStartAtLineStart ? starts[targetFirstLine] : offsetAtLineVisualColumn(text, starts, targetFirstLine, targetStartColumn);
	std::size_t targetRangeEnd = starts[targetLastLine];

	if (targetEndAtLineStart)
		targetRangeEnd = starts[targetLastLine];
	else if (targetEndAfterWholeLine)
		targetRangeEnd = targetLastLine + 1 < starts.size() ? starts[targetLastLine + 1] : text.size();
	else
		targetRangeEnd = offsetAtLineVisualColumn(text, starts, targetLastLine, targetEndColumn);
	setCommittedStreamGeometry(targetGeometry, text, starts, targetRangeStart, targetRangeEnd, base, baseLine);
	mGeometry = targetGeometry;
	mGeometry.documentVersion = editor.documentVersion();
	applySelection(editor);
	applyOverlay(editor);
	editor.setCursorOffset(mGeometry.rangeStart);
	return true;
}

bool MRFEBlockOps::shiftCurrentColumnBlockHorizontally(MRFileEditor &editor, int destCol, ColumnHorizontalShiftMode mode, std::string *errorText) {
	std::vector<ColumnLineReplacement> columnReplacements;
	MRFEBlockGeometry targetGeometry;
	std::size_t cursor = 0;
	MRTextBufferModel::StagedTransaction transaction(editor.readSnapshot(), destCol > mGeometry.col1 ? "indent-column-block" : "shift-column-block");

	if (errorText != nullptr) errorText->clear();
	if (editor.isReadOnly()) {
		if (errorText != nullptr) *errorText = "Editor is read-only.";
		return false;
	}
	if (!hasVisibleBlock()) {
		if (errorText != nullptr) *errorText = "No visible block marked.";
		return false;
	}
	normalize(editor);
	if (mGeometry.mode != MRFEBlockMode::Column) {
		if (errorText != nullptr) *errorText = "Column block required.";
		return false;
	}
	const std::size_t rowCount = mGeometry.line2 >= mGeometry.line1 ? mGeometry.line2 - mGeometry.line1 + 1 : 0;
	const std::size_t width = mGeometry.col2 > mGeometry.col1 ? static_cast<std::size_t>(mGeometry.col2 - mGeometry.col1) : 0;
	const int targetCol = std::max(0, destCol);
	if (rowCount == 0 || width == 0) {
		if (errorText != nullptr) *errorText = "Column block geometry is invalid.";
		return false;
	}
	if (targetCol == mGeometry.col1) {
		applySelection(editor);
		applyOverlay(editor);
		editor.setCursorOffset(mGeometry.rangeStart);
		return true;
	}
	if (mGeometry.line2 >= editor.bufferModel().lineCount()) {
		if (errorText != nullptr) *errorText = "Column block payload geometry is invalid.";
		return false;
	}
	const MREditSetupSettings settings = configuredEditSetupSettings();
	const bool keepSpaces = settings.columnBlockMove == "LEAVE_SPACE";
	const bool insertMode = mode == ColumnHorizontalShiftMode::UseEditorInsertMode && editor.insertModeEnabled();
	{
		const auto snapshot = editor.readSnapshot();
		mr::editor::SnapshotLineReader reader(snapshot, mGeometry.line1);
		for (std::size_t line = mGeometry.line1; line <= mGeometry.line2; ++line) {
			const std::size_t lineStart = reader.offset();
			const std::string_view content = reader.next();
			const std::size_t lineEnd = lineStart + content.size();
			const std::string rowPayload = visualColumnsFromLine(settings, content, mGeometry.col1, mGeometry.col2, ColumnFormat::DisplayCells);
			std::string replacement = moveVisualColumnsWithinLine(settings, content, mGeometry, targetCol, rowPayload, insertMode, keepSpaces);
			if (replacement != content) columnReplacements.push_back({MRTextBufferModel::Range(lineStart, lineEnd), std::move(replacement)});
		}
	}
	if (!columnReplacements.empty()) {
		stageColumnLineReplacements(transaction, columnReplacements);
		cursor = mGeometry.rangeStart;
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
			if (errorText != nullptr) *errorText = "Unable to shift column block.";
			return false;
		}
	}
	// Overwriting to the right after closing the source gap shifts the
	// insertion point left by the removed width.
	const bool closesGap = !insertMode && !keepSpaces && targetCol >= mGeometry.col2;
	targetGeometry = mGeometry;
	targetGeometry.col1 = closesGap ? targetCol - static_cast<int>(width) : targetCol;
	targetGeometry.col2 = targetGeometry.col1 + static_cast<int>(width);
	const auto &model = editor.bufferModel();
	const std::size_t first = model.lineStartByIndex(targetGeometry.line1);
	const std::size_t last = model.lineStartByIndex(targetGeometry.line2);
	targetGeometry.rangeStart = first + offsetInVisualLine(model.lineText(first), targetGeometry.col1);
	targetGeometry.rangeEnd = last + offsetInVisualLine(model.lineText(last), targetGeometry.col2);
	commitColumnCorners(targetGeometry);
	mGeometry = targetGeometry;
	mGeometry.documentVersion = editor.documentVersion();
	applySelection(editor);
	applyOverlay(editor);
	editor.setCursorOffset(mGeometry.rangeStart);
	return true;
}

bool MRFEBlockOps::loadBlockFromFile(MRFileEditor &editor, const std::string &path, std::string *errorText) {
	if (errorText != nullptr) errorText->clear();
	if (!mArena.loadFile(path, errorText)) return false;
	return insertPayloadAsStreamBlock(editor, mArena, errorText);
}

bool MRFEBlockOps::saveBlockToFile(MRFileEditor &editor, const std::string &path, std::string *errorText) {
	MRFEArenaAllocator arena;

	if (!captureCurrentBlockPayload(editor, arena, errorText)) return false;
	return arena.writeFile(path, errorText);
}

bool MRFEBlockOps::setCommittedStream(MRFileEditor &editor, std::size_t start, std::size_t end) {
	return setCommittedBlock(editor, MRFEBlockMode::Stream, start, end);
}

bool MRFEBlockOps::setCommittedBlock(MRFileEditor &editor, MRFEBlockMode mode, std::size_t anchor, std::size_t cursor, int anchorColumn, int cursorColumn) {
	MRFEBlockGeometry block;
	block.mode = mode;
	block.anchor = anchor;
	block.cursor = cursor;
	block.anchorLine = editor.lineIndexOfOffset(anchor);
	block.cursorLine = editor.lineIndexOfOffset(cursor);
	block.anchorColumn = anchorColumn >= 0 ? anchorColumn : std::max(0, static_cast<int>(editor.columnOfOffset(anchor)));
	block.cursorColumn = cursorColumn >= 0 ? cursorColumn : std::max(0, static_cast<int>(editor.columnOfOffset(cursor)));
	return setCommittedBlock(editor, block);
}

bool MRFEBlockOps::setCommittedBlock(MRFileEditor &editor, const MRFEBlockGeometry &block) {
	if (block.mode == MRFEBlockMode::None) return false;
	mGeometry = block;
	mGeometry.status = MRFEBlockStatus::Committed;
	mGeometry.documentVersion = editor.documentVersion();
	normalize(editor);
	if (blockGeometryIsEmpty(mGeometry)) {
		clear(editor);
		return false;
	}
	applySelection(editor);
	applyOverlay(editor);
	return true;
}

bool MRFEBlockOps::captureTransferPayload(MRFileEditor &editor, MRFEArenaAllocator &arena, std::string *errorText) {
	if (errorText != nullptr) errorText->clear();
	arena.clear();
	if (!hasVisibleBlock()) {
		if (errorText != nullptr) *errorText = "No visible block marked.";
		return false;
	}
	normalize(editor);
	const auto &document = editor.bufferModel().document();
	const MRTextBufferModel::Range range(mGeometry.rangeStart, mGeometry.rangeEnd);
	if (range.start > range.end || range.end > document.length()) {
		if (errorText != nullptr) *errorText = "Block range is outside the editor buffer.";
		return false;
	}
	switch (mGeometry.mode) {
	case MRFEBlockMode::Stream:
	case MRFEBlockMode::Line:
		if (document.pieceCount() == 1) {
			const mr::editor::PieceChunkView chunk = document.pieceChunk(0);
			return arena.assign(std::string_view(chunk.data + range.start, range.length()));
		}
		return arena.assign(document.rangeText(range));
	case MRFEBlockMode::Column:
		return captureColumnRows(editor.readSnapshot(), mGeometry, arena);
	case MRFEBlockMode::None:
		if (errorText != nullptr) *errorText = "No block mode selected.";
		return false;
	}
	if (errorText != nullptr) *errorText = "No block mode selected.";
	return false;
}

bool MRFEBlockOps::prepareTransferMessage(MRFileEditor &editor, int sourceWindowId, int targetWindowId, TransferMode mode, MRFEArenaAllocator &arena, TransferMessage &message, std::string *errorText) {
	message = TransferMessage();
	if (mGeometry.mode == MRFEBlockMode::Column && hasVisibleBlock()) {
		normalize(editor);
		arena.clear();
		if (!captureColumnRows(editor.readSnapshot(), mGeometry, arena, &message.columnRowEnds)) return false;
	} else if (!captureTransferPayload(editor, arena, errorText)) return false;
	message.sourceWindowId = sourceWindowId;
	message.targetWindowId = targetWindowId;
	message.mode = mode;
	message.blockMode = mGeometry.mode;
	message.geometry = mGeometry;
	switch (mGeometry.mode) {
	case MRFEBlockMode::Column:
		message.rowCount = mGeometry.line2 >= mGeometry.line1 ? mGeometry.line2 - mGeometry.line1 + 1 : 0;
		message.columnWidth = mGeometry.col2 > mGeometry.col1 ? static_cast<std::size_t>(mGeometry.col2 - mGeometry.col1) : 0;
		break;
	case MRFEBlockMode::Line:
		message.rowCount = mGeometry.line2 >= mGeometry.line1 ? mGeometry.line2 - mGeometry.line1 + 1 : 0;
		break;
	case MRFEBlockMode::Stream:
	case MRFEBlockMode::None:
		break;
	}
	message.payload = arena.release();
	if (errorText != nullptr) errorText->clear();
	return true;
}

bool MRFEBlockOps::insertTransferMessage(MRFileEditor &editor, const TransferMessage &message, std::string *errorText) {
	const std::string_view payload = payloadView(message.payload);
	const bool isMove = message.mode == TransferMode::Move;
	const char *operationError = isMove ? "Unable to move block." : "Unable to copy block.";
	MRTextBufferModel::StagedTransaction transaction(editor.readSnapshot(), isMove ? "move-block" : "copy-block");
	const bool crossWindow = message.sourceWindowId != message.targetWindowId;
	std::size_t cursor = editor.cursorOffset();
	std::size_t rangeStart = cursor;
	std::size_t rangeEnd = cursor;

	if (errorText != nullptr) errorText->clear();
	if (editor.isReadOnly()) {
		if (errorText != nullptr) *errorText = "Editor is read-only.";
		return false;
	}
	if (message.blockMode == MRFEBlockMode::None) {
		if (errorText != nullptr) *errorText = "No block mode selected.";
		return false;
	}
	if (payload.empty()) {
		if (errorText != nullptr) *errorText = "Block payload is empty.";
		return false;
	}
	switch (message.blockMode) {
	case MRFEBlockMode::Stream: {
		const int paddingColumns = editor.paddingColumnsBeforeInsertAtCursor();
		std::string padded;
		std::string_view inserted = payload;
		if (paddingColumns > 0) {
			padded.reserve(static_cast<std::size_t>(paddingColumns) + payload.size());
			padded.assign(static_cast<std::size_t>(paddingColumns), ' ');
			padded.append(payload);
			inserted = padded;
		}
		if (editor.insertModeEnabled())
			transaction.insert(rangeStart, inserted);
		else {
			rangeEnd = overwriteEndForStreamPayload(editor.bufferModel(), rangeStart, inserted.size());
			transaction.replace(MRTextBufferModel::Range(rangeStart, rangeEnd), inserted);
		}
		cursor = crossWindow ? firstTransferCell(editor.bufferModel(), rangeStart, inserted) + paddingColumns : rangeStart + inserted.size();
		rangeStart += static_cast<std::size_t>(paddingColumns);
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
			if (errorText != nullptr) *errorText = operationError;
			return false;
		}
		return setCommittedStream(editor, rangeStart, rangeStart + payload.size());
	}
	case MRFEBlockMode::Line: {
		const auto &model = editor.bufferModel();
		const std::size_t targetLine = model.lineIndex(cursor);
		rangeStart = model.lineStart(cursor);
		if (editor.insertModeEnabled())
			transaction.insert(rangeStart, payload);
		else {
			rangeEnd = rangeStart;
			for (std::size_t row = 0; row < message.rowCount && rangeEnd < model.length(); ++row)
				rangeEnd = model.nextLine(rangeEnd);
			if (message.rowCount == 0) rangeEnd = model.length();
			transaction.replace(MRTextBufferModel::Range(rangeStart, rangeEnd), payload);
		}
		cursor = crossWindow ? firstTransferCell(model, rangeStart, payload) : rangeStart + payload.size();
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
			if (errorText != nullptr) *errorText = operationError;
			return false;
		}
		const std::size_t last = model.lineCount() - 1;
		const std::size_t firstLine = std::min(targetLine, last);
		const std::size_t lastLine = std::min(targetLine + (message.rowCount == 0 ? 0 : message.rowCount - 1), last);
		const std::size_t lastStart = model.lineStartByIndex(lastLine);
		const MRTextBufferModel::Range range(model.lineStartByIndex(firstLine), model.nextLine(lastStart));
		setCommittedLineGeometry(mGeometry, firstLine, lastLine, range, model.lineEnd(lastStart));
		mGeometry.documentVersion = editor.documentVersion();
		applySelection(editor);
		applyOverlay(editor);
		return true;
	}
	case MRFEBlockMode::Column: {
		const std::size_t rowCount = message.rowCount;
		const std::size_t width = message.columnWidth;
		const int destCol = std::max(0, editor.displayedCursorColumn());

		if (rowCount == 0 || width == 0 || rowCount > message.payload.size() / width ||
		    (!message.columnRowEnds.empty() && message.columnRowEnds.size() != rowCount)) {
			if (errorText != nullptr) *errorText = "Column block payload geometry is invalid.";
			return false;
		}
		// Finish the index before each replacement fragments the destination.
		// A column edit preserves all existing line breaks.
		const auto &model = editor.bufferModel();
		const std::size_t lineCount = model.lineCount();
		const std::size_t targetLine = model.lineIndex(cursor);
		const std::size_t targetOffset = model.lineStartByIndex(targetLine);
		const std::size_t available = lineCount - targetLine;
		const std::size_t limit = rowCount < available ? model.lineStartByIndex(targetLine + rowCount) : model.length();
		std::string working = model.document().rangeText({targetOffset, limit});
		const auto starts = lineStartsForText(working);
		std::string separator;
		if (rowCount > available)
			separator = lineCount > 1 ? model.document().rangeText({model.lineEnd(0), model.nextLine(0)}) : "\n";
		const MRFEBlockGeometry target = placeColumnRows(working, starts, targetLine, destCol, message.payload, message.columnRowEnds,
		                                                 rowCount, width, editor.insertModeEnabled(), separator, &transaction, targetOffset);
		cursor = target.rangeStart;
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
			if (errorText != nullptr) *errorText = operationError;
			return false;
		}
		mGeometry = target;
		mGeometry.documentVersion = editor.documentVersion();
		applySelection(editor);
		applyOverlay(editor);
		return true;
	}
	case MRFEBlockMode::None:
		if (errorText != nullptr) *errorText = "No block mode selected.";
		return false;
	}
	if (errorText != nullptr) *errorText = "No block mode selected.";
	return false;
}

bool MRFEBlockOps::hasVisibleBlock() const noexcept {
	return mGeometry.status != MRFEBlockStatus::Inactive && !mGeometry.hidden;
}

bool MRFEBlockOps::isMarking() const noexcept {
	return mGeometry.status == MRFEBlockStatus::Marking && !mGeometry.hidden;
}

void MRFEBlockOps::normalize(MRFileEditor &editor) {
	const std::size_t length = editor.bufferLength();
	const int anchorColumn = std::max(mGeometry.anchorColumn, 0);
	const int cursorColumn = std::max(mGeometry.cursorColumn, 0);

	mGeometry.anchor = std::min(mGeometry.anchor, length);
	mGeometry.cursor = std::min(mGeometry.cursor, length);
	mGeometry.anchorColumn = anchorColumn;
	mGeometry.cursorColumn = cursorColumn;
	switch (mGeometry.mode) {
	case MRFEBlockMode::Stream:
		mGeometry.rangeStart = std::min(mGeometry.anchor, mGeometry.cursor);
		mGeometry.rangeEnd = std::max(mGeometry.anchor, mGeometry.cursor);
		mGeometry.line1 = editor.lineIndexOfOffset(mGeometry.rangeStart);
		mGeometry.line2 = editor.lineIndexOfOffset(mGeometry.rangeEnd);
		mGeometry.col1 = std::min(anchorColumn, cursorColumn);
		mGeometry.col2 = std::max(anchorColumn, cursorColumn);
		break;
	case MRFEBlockMode::Line: {
		if (mGeometry.anchor == mGeometry.cursor && mGeometry.anchor == length && length > 0) {
			mGeometry.line1 = editor.lineIndexOfOffset(mGeometry.anchor);
			mGeometry.line2 = mGeometry.line1;
			mGeometry.rangeStart = mGeometry.anchor;
			mGeometry.rangeEnd = mGeometry.anchor;
			mGeometry.col1 = 0;
			mGeometry.col2 = 0;
			break;
		}
		const std::size_t anchor = lineBlockEndpointOffset(editor, mGeometry.anchor);
		const std::size_t cursor = lineBlockEndpointOffset(editor, mGeometry.cursor);
		const std::size_t anchorLine = editor.lineIndexOfOffset(anchor);
		const std::size_t cursorLine = editor.lineIndexOfOffset(cursor);
		mGeometry.line1 = std::min(anchorLine, cursorLine);
		mGeometry.line2 = std::max(anchorLine, cursorLine);
		mGeometry.rangeStart = editor.bufferModel().lineStartByIndex(mGeometry.line1);
		mGeometry.rangeEnd = editor.nextLineOffset(editor.bufferModel().lineStartByIndex(mGeometry.line2));
		mGeometry.col1 = 0;
		mGeometry.col2 = 0;
		break;
	}
	case MRFEBlockMode::Column: {
		const std::size_t realLineCount = std::max<std::size_t>(1, editor.bufferModel().lineCount());
		const std::size_t anchorLine = mGeometry.anchorLine;
		const std::size_t cursorLine = mGeometry.cursorLine;
		mGeometry.virtualAnchorLine = anchorLine >= realLineCount;
		mGeometry.virtualCursorLine = cursorLine >= realLineCount;
		const std::size_t realLine1 = std::min(std::min(anchorLine, cursorLine), realLineCount - 1);
		const std::size_t realLine2 = std::min(std::max(anchorLine, cursorLine), realLineCount - 1);
		mGeometry.line1 = std::min(anchorLine, cursorLine);
		mGeometry.line2 = std::max(anchorLine, cursorLine);
		mGeometry.rangeStart = editor.bufferModel().lineStartByIndex(realLine1);
		mGeometry.rangeEnd = editor.nextLineOffset(editor.bufferModel().lineStartByIndex(realLine2));
		mGeometry.col1 = std::min(anchorColumn, cursorColumn);
		mGeometry.col2 = std::max(anchorColumn, cursorColumn);
		break;
	}
	case MRFEBlockMode::None:
		break;
	}
}

void MRFEBlockOps::applySelection(MRFileEditor &editor) {
	if (!hasVisibleBlock()) return;
	if (mGeometry.status == MRFEBlockStatus::Marking) editor.setSelectionOffsets(mGeometry.rangeStart, mGeometry.rangeEnd, False);
	else
		editor.setSelectionOffsets(editor.cursorOffset(), editor.cursorOffset(), False);
}

void MRFEBlockOps::applyOverlay(MRFileEditor &editor) {
	if (!hasVisibleBlock()) return;
	const bool trackCursor = mGeometry.status == MRFEBlockStatus::Marking;
	const std::size_t visualAnchor = trackCursor && mGeometry.mode == MRFEBlockMode::Stream ? mGeometry.anchor : mGeometry.rangeStart;
	std::size_t visualEnd = mGeometry.rangeEnd;
	switch (mGeometry.mode) {
	case MRFEBlockMode::Line:
		if (visualEnd > mGeometry.rangeStart) --visualEnd;
		break;
	case MRFEBlockMode::Column:
		if (visualEnd > mGeometry.rangeStart) {
			const MRTextBufferModel &model = editor.bufferModel();
			const bool endsAtLastKnownLine = mGeometry.line2 + 1 >= model.lineCount();
			if (visualEnd != model.length() || !endsAtLastKnownLine) --visualEnd;
		}
		break;
	case MRFEBlockMode::Stream:
	case MRFEBlockMode::None:
		break;
	}
	if (columnBlockTraceEnabled() && mGeometry.mode == MRFEBlockMode::Column) {
		const MRTextBufferModel &model = editor.bufferModel();
		std::ostringstream trace;
		trace << "apply-overlay mode=" << blockModeName(mGeometry.mode) << " line1=" << mGeometry.line1 << " line2=" << mGeometry.line2
		      << " col1=" << mGeometry.col1 << " col2=" << mGeometry.col2 << " rangeStart=" << mGeometry.rangeStart << " rangeEnd=" << mGeometry.rangeEnd
		      << " visualEnd=" << visualEnd << " lineCount=" << model.lineCount() << " length=" << model.length();
		appendColumnBlockTrace(trace.str());
	}
	editor.setBlockOverlayState(static_cast<int>(mGeometry.mode), visualAnchor, visualEnd, true, trackCursor, mGeometry.col1, mGeometry.col2, mGeometry.mode == MRFEBlockMode::Column, mGeometry.line1, mGeometry.line2);
}

void MRFEBlockOps::deactivateVisual(MRFileEditor &editor) {
	editor.setBlockOverlayState(0, 0, 0, false);
	editor.setSelectionOffsets(editor.cursorOffset(), editor.cursorOffset(), False);
}
