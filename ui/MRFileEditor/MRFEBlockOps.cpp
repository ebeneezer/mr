#define Uses_TKeys
#define Uses_TGroup
#define Uses_TEvent
#include <tvision/tv.h>

#include "MRFEBlockOps.hpp"
#include "MRFileEditor.hpp"
#include "../MREditWindow.hpp"
#include "../MRWindowSupport.hpp"
#include "../../config/settings/MRSettingsRuntime.hpp"

#include <algorithm>
#include <cstdio>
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
	for (std::size_t i = 0; i < text.size(); ++i) {
		if (text[i] == '\r') {
			if (i + 1 < text.size() && text[i + 1] == '\n') {
				starts.push_back(i + 2);
				++i;
			} else
				starts.push_back(i + 1);
		} else if (text[i] == '\n')
			starts.push_back(i + 1);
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

std::string eraseVisualColumnsFromLine(std::string_view line, int col1, int col2, ColumnFormat format = ColumnFormat::FixedBytes) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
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

std::string clearVisualColumnsFromLine(std::string_view line, int col1, int col2) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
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

std::string insertVisualColumnsIntoLine(std::string_view line, int destCol, std::string_view payload) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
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

std::string replaceVisualColumnsInLine(std::string_view lineText, int destCol, std::size_t width, std::string_view payload) {
	const int targetColumn = std::max(destCol, 0);
	std::string erased = eraseVisualColumnsFromLine(lineText, targetColumn, targetColumn + static_cast<int>(width), ColumnFormat::DisplayCells);
	return insertVisualColumnsIntoLine(erased, targetColumn, payload);
}

int visualWidthOfLine(std::string_view line) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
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

std::string visualColumnsFromLine(std::string_view line, int col1, int col2, ColumnFormat format = ColumnFormat::FixedBytes) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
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
bool captureColumnRows(const std::string &text, const std::vector<std::size_t> &starts, const MRFEBlockGeometry &block,
                       MRFEArenaAllocator &arena, std::vector<std::size_t> *rowEnds = nullptr) {
	const auto format = rowEnds ? ColumnFormat::DisplayCells : ColumnFormat::FixedBytes;
	const std::size_t width = static_cast<std::size_t>(block.col2 - block.col1);
	for (std::size_t line = block.line1; line <= block.line2 && line < starts.size(); ++line) {
		const std::size_t start = starts[line];
		const std::size_t end = lineContentEndForIndex(text, starts, line);
		const std::string_view content(text.data() + start, end - start);
		const std::string row = visualColumnsFromLine(content, block.col1, block.col2, format);
		if (!arena.append(row)) return false;
		if (rowEnds && (row.size() != width || !rowEnds->empty())) {
			while (rowEnds->size() < line - block.line1) rowEnds->push_back((rowEnds->size() + 1) * width);
			rowEnds->push_back(arena.size());
		}
	}
	return true;
}

std::string prefixBeforeVisualColumn(std::string_view lineText, int visualColumn, ColumnFormat format = ColumnFormat::FixedBytes) {
	const int column = std::max(visualColumn, 0);
	const int width = visualWidthOfLine(lineText);
	std::string prefix = eraseVisualColumnsFromLine(lineText, column, std::max(column, width), format);

	if (width < column) prefix.append(static_cast<std::size_t>(column - width), ' ');
	return prefix;
}

std::string suffixFromVisualColumn(std::string_view lineText, int visualColumn, ColumnFormat format = ColumnFormat::FixedBytes) {
	const int column = std::max(visualColumn, 0);
	const int width = visualWidthOfLine(lineText);

	if (column >= width) return std::string();
	return eraseVisualColumnsFromLine(lineText, 0, column, format);
}

std::string moveVisualColumnsWithinLine(std::string_view line, const MRFEBlockGeometry &source, int destCol, std::string_view payload,
                                        bool insertMode, bool keepSpaces) {
	const int left = source.col1;
	const int right = source.col2;
	// Padding in the captured rectangle does not own the short line to its left.
	if (visualWidthOfLine(line) <= left) return std::string(line);
	if (destCol < left) {
		std::string result = prefixBeforeVisualColumn(line, destCol, ColumnFormat::DisplayCells);
		result.append(payload);
		if (keepSpaces) result.append(static_cast<std::size_t>(left - destCol), ' ');
		if (insertMode) result.append(visualColumnsFromLine(line, destCol, left, ColumnFormat::DisplayCells));
		result.append(suffixFromVisualColumn(line, right, ColumnFormat::DisplayCells));
		return result;
	}

	// For a move into the rectangle only the uncovered part of the source
	// becomes a gap. In insert mode the adjacent cells can fill that gap.
	const int width = right - left;
	const int gap = destCol - left;
	std::string result = prefixBeforeVisualColumn(line, left, ColumnFormat::DisplayCells);
	int resume = right;
	if (keepSpaces || (!insertMode && destCol < right)) {
		result.append(static_cast<std::size_t>(std::min(gap, width)), ' ');
		resume = std::max(right, destCol);
	} else
		resume = insertMode ? destCol + width : destCol;
	if (resume > right) result.append(visualColumnsFromLine(line, right, resume, ColumnFormat::DisplayCells));
	result.append(payload);
	result.append(suffixFromVisualColumn(line, insertMode ? resume : destCol + width, ColumnFormat::DisplayCells));
	return result;
}

std::string moveStreamVisualColumnsWithinLine(std::string_view lineText, int sourceCol1, int sourceCol2, int destCol, std::string_view payload, bool insertMode, bool keepSpaces) {
	const int col1 = std::max(sourceCol1, 0);
	const int col2 = std::max(sourceCol2, col1);
	const int width = col2 - col1;
	int targetCol = std::max(destCol, 0);
	std::string base;
	std::string result;

	if (width <= 0 || targetCol == col1) return std::string(lineText);
	if (keepSpaces && !insertMode) {
		base = prefixBeforeVisualColumn(lineText, col1);
		base.append(static_cast<std::size_t>(width), ' ');
		base.append(suffixFromVisualColumn(lineText, col2));
	} else {
		base = eraseVisualColumnsFromLine(lineText, col1, col2);
		if (targetCol > col2) targetCol -= width;
		else if (targetCol > col1)
			targetCol = col1;
	}
	result = prefixBeforeVisualColumn(base, targetCol);
	result.append(payload.data(), payload.size());
	if (insertMode)
		result.append(suffixFromVisualColumn(base, targetCol));
	else
		result.append(suffixFromVisualColumn(base, targetCol + width));
	return result;
}

std::string indentStreamVisualColumnsWithinLine(std::string_view lineText, int sourceCol1, int sourceCol2, int destCol, std::string_view payload, bool insertMode, bool keepSpaces) {
	const int col1 = std::max(sourceCol1, 0);
	const int col2 = std::max(sourceCol2, col1);
	const int width = col2 - col1;
	const int targetCol = std::max(destCol, 0);
	std::string result;

	if (width <= 0 || targetCol == col1) return std::string(lineText);
	if (targetCol > col1) {
		const int gapWidth = targetCol - col1;

		result = prefixBeforeVisualColumn(lineText, col1);
		if (keepSpaces && !insertMode) result.append(static_cast<std::size_t>(width), ' ');
		else
			result.append(static_cast<std::size_t>(gapWidth), ' ');
		result.append(payload.data(), payload.size());
		if (insertMode)
			result.append(suffixFromVisualColumn(lineText, col2));
		else
			result.append(suffixFromVisualColumn(lineText, targetCol + width));
		return result;
	}

	result = prefixBeforeVisualColumn(lineText, targetCol);
	result.append(payload.data(), payload.size());
	if (keepSpaces && !insertMode) result.append(static_cast<std::size_t>(col1 - targetCol), ' ');
	result.append(suffixFromVisualColumn(lineText, col2));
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

int leadingIndentColumn(std::string_view lineText) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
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
	const int leadingWidth = std::min(std::max(0, leadingIndentColumn(lineText) - 1), prefixWidth);

	if (leadingWidth <= 0) return 0;
	return leadingWidth - std::min(shiftedStreamTabColumn(settings, leadingWidth, false), leadingWidth);
}

std::string undentStreamLastPartialPrefix(std::string_view lineText, int sourceCol2, int removeWidth, bool insertMode, bool keepSpaces) {
	const int width = std::max(removeWidth, 0);

	if (width <= 0) return std::string(lineText);
	if (keepSpaces && !insertMode) {
		std::string result = visualColumnsFromLine(lineText, width, std::max(sourceCol2, width));

		result.append(static_cast<std::size_t>(width), ' ');
		result.append(suffixFromVisualColumn(lineText, sourceCol2));
		return result;
	}
	return eraseVisualColumnsFromLine(lineText, 0, width);
}

std::size_t leadingIndentByteCount(std::string_view lineText) noexcept {
	std::size_t count = 0;

	while (count < lineText.size() && (lineText[count] == ' ' || lineText[count] == '\t'))
		++count;
	return count;
}

std::string lineWithIndentColumn(std::string_view lineText, int targetColumn) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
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

void setCommittedLineGeometry(MRFEBlockGeometry &geometry, const std::string &text, const std::vector<std::size_t> &starts, std::size_t firstLine, std::size_t lastLine) {
	if (starts.empty()) return;
	firstLine = std::min(firstLine, starts.size() - 1);
	lastLine = std::min(std::max(lastLine, firstLine), starts.size() - 1);
	geometry.mode = MRFEBlockMode::Line;
	geometry.status = MRFEBlockStatus::Committed;
	geometry.hidden = false;
	geometry.line1 = firstLine;
	geometry.line2 = lastLine;
	geometry.col1 = 0;
	geometry.col2 = 0;
	geometry.anchorColumn = 0;
	geometry.cursorColumn = 0;
	geometry.rangeStart = starts[firstLine];
	geometry.rangeEnd = lastLine + 1 < starts.size() ? starts[lastLine + 1] : text.size();
	geometry.anchor = geometry.rangeStart;
	geometry.cursor = lineContentEndForIndex(text, starts, lastLine);
}

void setCommittedStreamGeometry(MRFEBlockGeometry &geometry, const std::string &text, const std::vector<std::size_t> &starts, std::size_t rangeStart, std::size_t rangeEnd) {
	geometry = MRFEBlockGeometry();
	geometry.mode = MRFEBlockMode::Stream;
	geometry.status = MRFEBlockStatus::Committed;
	geometry.hidden = false;
	geometry.rangeStart = std::min(rangeStart, text.size());
	geometry.rangeEnd = std::min(std::max(rangeEnd, geometry.rangeStart), text.size());
	geometry.anchor = geometry.rangeStart;
	geometry.cursor = geometry.rangeEnd;
	geometry.line1 = lineIndexForOffset(starts, geometry.rangeStart);
	geometry.line2 = lineIndexForOffset(starts, geometry.rangeEnd);
	geometry.anchorColumn = visualColumnForLineOffset(text, starts, geometry.line1, geometry.rangeStart);
	geometry.cursorColumn = visualColumnForLineOffset(text, starts, geometry.line2, geometry.rangeEnd);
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

std::size_t overwriteEndForStreamPayload(const std::string &text, const std::vector<std::size_t> &starts, std::size_t start, std::size_t payloadSize) {
	const std::size_t line = lineIndexForOffset(starts, start);
	const std::size_t lineEnd = lineContentEndForIndex(text, starts, line);
	std::size_t end = std::min(start, text.size());

	for (std::size_t i = 0; i < payloadSize && end < lineEnd; ++i)
		end = nextTextCharOffset(text, end);
	return end;
}

std::size_t overwriteEndForLinePayload(const std::string &text, const std::vector<std::size_t> &starts, std::size_t targetLine, std::size_t rowCount) {
	if (starts.empty() || targetLine >= starts.size() || rowCount == 0) return text.size();
	const std::size_t afterLine = targetLine + rowCount;
	if (afterLine < starts.size()) return starts[afterLine];
	return text.size();
}

void collectColumnRemoval(const std::string &text, const std::vector<std::size_t> &starts, const MRFEBlockGeometry &geometry, bool keepSpaces,
                          std::vector<ColumnLineReplacement> &replacements) {
	replacements.clear();
	if (starts.empty() || geometry.col2 <= geometry.col1) return;
	const std::size_t firstLine = std::min(geometry.line1, starts.size() - 1);
	const std::size_t lastLine = std::min(geometry.line2, starts.size() - 1);
	for (std::size_t line = firstLine; line <= lastLine; ++line) {
		const std::size_t start = starts[line];
		const std::size_t end = lineContentEndForIndex(text, starts, line);
		const std::string_view content(text.data() + start, end - start);
		std::string replacement = keepSpaces ? clearVisualColumnsFromLine(content, geometry.col1, geometry.col2)
		                                     : eraseVisualColumnsFromLine(content, geometry.col1, geometry.col2, ColumnFormat::DisplayCells);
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
                                  const std::string &separator, MRTextBufferModel::StagedTransaction *transaction) {
	MRFEBlockGeometry block;
	block.line1 = targetLine;
	block.line2 = targetLine + rowCount - 1;
	block.col1 = destCol;
	block.col2 = destCol + static_cast<int>(width);

	// The line table addresses the unchanged input. Each staged operation
	// addresses the output of the preceding one. A local move commits once.
	std::size_t output = starts[targetLine];
	std::size_t end = output;
	std::string moved;
	std::size_t payloadStart = 0;
	for (std::size_t row = 0; row < rowCount; ++row) {
		const std::size_t line = targetLine + row;
		const std::size_t start = line < starts.size() ? starts[line] : text.size();
		if (row != 0) {
			if (line < starts.size()) {
				if (!transaction) moved.append(text, end, start - end);
				output += start - end;
			} else {
				if (transaction) transaction->insert(output, separator);
				else moved.append(separator);
				output += separator.size();
			}
		}
		end = line < starts.size() ? lineContentEndForIndex(text, starts, line) : text.size();
		const std::string_view content(text.data() + start, end - start);
		const std::size_t payloadEnd = rowEnds.empty() ? payloadStart + width : rowEnds[row];
		const std::string_view cells(payload.data() + payloadStart, payloadEnd - payloadStart);
		payloadStart = payloadEnd;
		const std::string replacement = insertMode ? insertVisualColumnsIntoLine(content, destCol, cells)
		                                           : replaceVisualColumnsInLine(content, destCol, width, cells);
		if (row == 0) block.rangeStart = output + offsetInVisualLine(replacement, block.col1);
		if (row + 1 == rowCount) block.rangeEnd = output + offsetInVisualLine(replacement, block.col2);
		if (transaction) transaction->replace(MRTextBufferModel::Range(output, output + content.size()), replacement);
		else moved.append(replacement);
		output += replacement.size();
	}
	if (!transaction) text.replace(starts[targetLine], end - starts[targetLine], moved);
	commitColumnCorners(block);
	return block;
}

std::string lineSeparatorForText(const std::string &text) {
	for (std::size_t i = 0; i < text.size(); ++i) {
		if (text[i] == '\r') {
			if (i + 1 < text.size() && text[i + 1] == '\n') return "\r\n";
			return "\r";
		}
		if (text[i] == '\n') return "\n";
	}
	return "\n";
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
	std::string text;

	if (errorText != nullptr) errorText->clear();
	arena.clear();
	if (!hasVisibleBlock()) {
		if (errorText != nullptr) *errorText = "No visible block marked.";
		return false;
	}
	if (mGeometry.mode != MRFEBlockMode::Stream) {
		if (errorText != nullptr) *errorText = "Only stream blocks can be saved to a file.";
		return false;
	}
	normalize(editor);
	text = editor.snapshotText();
	if (mGeometry.rangeStart > text.size() || mGeometry.rangeEnd > text.size() || mGeometry.rangeStart > mGeometry.rangeEnd) {
		if (errorText != nullptr) *errorText = "Stream block range is outside the editor buffer.";
		return false;
	}
	if (!arena.assign(std::string_view(text.data() + mGeometry.rangeStart, mGeometry.rangeEnd - mGeometry.rangeStart))) return false;
	return true;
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
		return executeDelete(editor, errorText);
	case BlockOperation::Indent:
		return shiftCurrentBlockToTab(editor, true, errorText);
	case BlockOperation::Undent:
		return shiftCurrentBlockToTab(editor, false, errorText);
	}
	if (errorText != nullptr) *errorText = "No block operation selected.";
	return false;
}

bool MRFEBlockOps::executeCursorMove(MRFileEditor &editor, std::string *errorText) {
	std::string text;
	std::string finalText;
	std::vector<std::size_t> starts;
	std::vector<ColumnLineReplacement> columnReplacements;
	MRFEArenaAllocator transferArena;
	std::vector<std::size_t> columnRowEnds;
	std::vector<char> payloadStorage;
	MRFEBlockGeometry sourceGeometry;
	MRFEBlockGeometry targetGeometry;
	std::size_t targetCursor = 0;
	std::size_t cursor = 0;
	MRTextBufferModel::StagedTransaction transaction(editor.readSnapshot(), "move-block");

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
	switch (sourceGeometry.mode) {
	case MRFEBlockMode::Column: {
		text = editor.snapshotText();
		starts = lineStartsForText(text);
		const std::size_t targetLine = lineIndexForOffset(starts, targetCursor);
		const int destCol = std::max(0, editor.displayedCursorColumn());

		if (targetLine == sourceGeometry.line1) return shiftCurrentColumnBlockHorizontally(editor, destCol, ColumnHorizontalShiftMode::UseEditorInsertMode, errorText);
		break;
	}
	case MRFEBlockMode::Stream: {
		text = editor.snapshotText();
		starts = lineStartsForText(text);
		const std::size_t targetLine = lineIndexForOffset(starts, targetCursor);
		const int destCol = std::max(0, editor.displayedCursorColumn());

		if (sourceGeometry.line1 == sourceGeometry.line2 && targetLine == sourceGeometry.line1) return shiftCurrentStreamBlockHorizontally(editor, destCol, StreamHorizontalShiftMode::MoveToCursor, errorText);
		break;
	}
	case MRFEBlockMode::Line:
	case MRFEBlockMode::None:
		break;
	}
	if (sourceGeometry.mode == MRFEBlockMode::Column) {
		if (!captureColumnRows(text, starts, sourceGeometry, transferArena, &columnRowEnds)) return false;
	} else if (!captureTransferPayload(editor, transferArena, errorText)) return false;
	payloadStorage = transferArena.release();
	const std::string_view payload = payloadView(payloadStorage);
	if (payload.empty()) {
		if (errorText != nullptr) *errorText = "Block payload is empty.";
		return false;
	}

	if (sourceGeometry.mode == MRFEBlockMode::Line) text = editor.snapshotText();
	switch (sourceGeometry.mode) {
	case MRFEBlockMode::Stream: {
		finalText = text;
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
		if (keepSpaces) {
			sourceReplacement = streamKeepSpaceText(std::string_view(text.data() + eraseStart, eraseLength));
			finalText.replace(eraseStart, eraseLength, sourceReplacement);
		} else
			finalText.erase(eraseStart, eraseLength);
		if (editor.insertModeEnabled())
			finalText.insert(insertOffset, insertion);
		else {
			const std::size_t overwriteEnd = std::min(finalText.size(), insertOffset + insertion.size());
			finalText.replace(insertOffset, overwriteEnd - insertOffset, insertion);
		}
		starts = lineStartsForText(finalText);
		setCommittedStreamGeometry(targetGeometry, finalText, starts, insertOffset + static_cast<std::size_t>(std::max(0, paddingColumns)), insertOffset + insertion.size());
		cursor = targetGeometry.rangeStart;
		break;
	}
	case MRFEBlockMode::Line: {
		finalText = text;
		starts = lineStartsForText(text);
		const std::size_t targetLine = lineIndexForOffset(starts, targetCursor);
		const std::size_t insertStart = starts.empty() ? 0 : starts[std::min(targetLine, starts.size() - 1)];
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
		finalText.erase(eraseStart, eraseLength);
		starts = lineStartsForText(finalText);
		if (editor.insertModeEnabled())
			finalText.insert(insertOffset, payload);
		else {
			const std::size_t overwrittenLine = lineIndexForOffset(starts, insertOffset);
			const std::size_t overwriteEnd = overwriteEndForLinePayload(finalText, starts, overwrittenLine, sourceGeometry.line2 >= sourceGeometry.line1 ? sourceGeometry.line2 - sourceGeometry.line1 + 1 : 0);
			finalText.replace(insertOffset, overwriteEnd - insertOffset, payload);
		}
		starts = lineStartsForText(finalText);
		targetGeometry = MRFEBlockGeometry();
		setCommittedLineGeometry(targetGeometry, finalText, starts, lineIndexForOffset(starts, insertOffset), lineIndexForOffset(starts, insertOffset) + (sourceGeometry.line2 >= sourceGeometry.line1 ? sourceGeometry.line2 - sourceGeometry.line1 : 0));
		cursor = targetGeometry.rangeStart;
		break;
	}
	case MRFEBlockMode::Column: {
		const std::size_t targetLine = lineIndexForOffset(starts, targetCursor);
		const std::size_t rowCount = sourceGeometry.line2 >= sourceGeometry.line1 ? sourceGeometry.line2 - sourceGeometry.line1 + 1 : 0;
		const std::size_t width = sourceGeometry.col2 > sourceGeometry.col1 ? static_cast<std::size_t>(sourceGeometry.col2 - sourceGeometry.col1) : 0;
		const bool rowsOverlap = targetLine <= sourceGeometry.line2 && targetLine + (rowCount == 0 ? 0 : rowCount - 1) >= sourceGeometry.line1;
		const bool leaveColumnSpace = configuredEditSetupSettings().columnBlockMove == "LEAVE_SPACE";
		int destCol = std::max(0, editor.displayedCursorColumn());
		const std::string lineSeparator = lineSeparatorForText(text);

		if (rowCount == 0 || width == 0 || rowCount > payloadStorage.size() / width || (!columnRowEnds.empty() && columnRowEnds.size() != rowCount)) {
			if (errorText != nullptr) *errorText = "Column block payload geometry is invalid.";
			return false;
		}
		if (rowsOverlap && destCol > sourceGeometry.col1 && destCol < sourceGeometry.col2) {
			if (errorText != nullptr) *errorText = "Move target overlaps the column block.";
			return false;
		}
		if (!leaveColumnSpace && rowsOverlap && destCol >= sourceGeometry.col2) destCol -= static_cast<int>(width);
		collectColumnRemoval(text, starts, sourceGeometry, leaveColumnSpace, columnReplacements);
		if (!columnReplacements.empty()) {
			finalText.reserve(text.size());
			std::size_t offset = 0;
			for (const ColumnLineReplacement &replacement : columnReplacements) {
				finalText.append(text, offset, replacement.range.start - offset);
				finalText.append(replacement.text);
				offset = replacement.range.end;
			}
			finalText.append(text, offset);
			// Removing the only content between a CR and an LF can join them.
			starts = lineStartsForText(finalText);
			while (targetLine >= starts.size()) {
				const bool joins = lineSeparator == "\n" && !finalText.empty() && finalText.back() == '\r';
				finalText.append(lineSeparator);
				if (!joins) starts.push_back(finalText.size());
			}
		} else
			finalText = text;
		targetGeometry = placeColumnRows(finalText, starts, targetLine, destCol, payloadStorage, columnRowEnds, rowCount, width,
		                                 editor.insertModeEnabled(), lineSeparator, nullptr);
		cursor = targetGeometry.rangeStart;
		break;
	}
	case MRFEBlockMode::None:
		if (errorText != nullptr) *errorText = "No block mode selected.";
		return false;
	}

	if (finalText != text) {
		transaction.replace(MRTextBufferModel::Range(0, text.size()), finalText);
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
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
	return removeCurrentBlockForMove(sourceEditor, errorText);
}

bool MRFEBlockOps::executeDelete(MRFileEditor &editor, std::string *errorText) {
	std::string text;
	std::vector<std::size_t> starts;
	std::vector<MRTextBufferModel::Range> ranges;
	std::vector<ColumnLineReplacement> columnReplacements;
	std::size_t cursor = 0;
	MRTextBufferModel::StagedTransaction transaction(editor.readSnapshot(), "delete-block");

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
	text = editor.snapshotText();
	starts = lineStartsForText(text);
	if (mGeometry.rangeStart > text.size() || mGeometry.rangeEnd > text.size() || mGeometry.rangeStart > mGeometry.rangeEnd) {
		if (errorText != nullptr) *errorText = "Block range is outside the editor buffer.";
		return false;
	}
	switch (mGeometry.mode) {
	case MRFEBlockMode::Stream:
	case MRFEBlockMode::Line:
		if (mGeometry.rangeStart < mGeometry.rangeEnd) ranges.push_back(MRTextBufferModel::Range(mGeometry.rangeStart, mGeometry.rangeEnd));
		cursor = mGeometry.rangeStart;
		break;
	case MRFEBlockMode::Column:
		collectColumnRemoval(text, starts, mGeometry, configuredEditSetupSettings().columnBlockMove == "LEAVE_SPACE", columnReplacements);
		cursor = mGeometry.rangeStart;
		if (!columnReplacements.empty()) cursor = columnReplacements.front().range.start;
		break;
	case MRFEBlockMode::None:
		if (errorText != nullptr) *errorText = "No block mode selected.";
		return false;
	}
	if (ranges.empty() && columnReplacements.empty()) {
		clear(editor);
		editor.setCursorOffset(cursor);
		return true;
	}
	switch (mGeometry.mode) {
	case MRFEBlockMode::Stream:
		if (configuredEditSetupSettings().columnBlockMove == "LEAVE_SPACE") {
			const std::string replacement = streamKeepSpaceText(std::string_view(text.data() + mGeometry.rangeStart, mGeometry.rangeEnd - mGeometry.rangeStart));

			transaction.replace(MRTextBufferModel::Range(mGeometry.rangeStart, mGeometry.rangeEnd), replacement);
			break;
		}
		for (std::size_t index = ranges.size(); index > 0; --index)
			transaction.erase(ranges[index - 1]);
		break;
	case MRFEBlockMode::Line:
		for (std::size_t index = ranges.size(); index > 0; --index)
			transaction.erase(ranges[index - 1]);
		break;
	case MRFEBlockMode::Column:
		stageColumnLineReplacements(transaction, columnReplacements);
		break;
	case MRFEBlockMode::None:
		break;
	}
	if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
		if (errorText != nullptr) *errorText = "Unable to delete block.";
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
	text = editor.snapshotText();
	starts = lineStartsForText(text);
	if (starts.empty() || sourceGeometry.rangeStart > text.size() || sourceGeometry.rangeEnd > text.size() || sourceGeometry.rangeStart >= sourceGeometry.rangeEnd) {
		if (errorText != nullptr) *errorText = "Stream block range is outside the editor buffer.";
		return false;
	}
	const bool insertMode = editor.insertModeEnabled();
	const bool keepSpaces = configuredEditSetupSettings().columnBlockMove == "LEAVE_SPACE";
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
		const int currentColumn = leadingIndentColumn(lineText);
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
			const int currentColumn = leadingIndentColumn(lineText);
			const int targetColumn = std::max(1, currentColumn + wholeLineIndentDelta);
			const std::string replacement = lineWithIndentColumn(lineText, targetColumn);

			if (replacement.size() != lineContentEnd - lineStart || replacement != lineText) replacements.push_back(ColumnLineReplacement{MRTextBufferModel::Range(lineStart, lineContentEnd), replacement});
		} else if (firstPartial || (firstLine == lastLine && sourceGeometry.rangeStart < sourceGeometry.rangeEnd)) {
			const std::string_view lineText(text.data() + lineStart, lineContentEnd - lineStart);
			const int sourceCol1 = visualColumnForLineOffset(text, starts, line, sourceGeometry.rangeStart);
			const int sourceCol2 = firstLine == lastLine ? visualColumnForLineOffset(text, starts, line, sourceGeometry.rangeEnd) : visualWidthOfLine(lineText);
			int targetCol = indentToTab ? shiftedStreamTabColumn(settings, sourceCol1, shiftRight) : std::max(0, destCol);
			int targetGeometryCol = targetCol;
			const std::string payload = visualColumnsFromLine(lineText, sourceCol1, sourceCol2);

			if (!indentToTab && !(keepSpaces && !insertMode)) {
				const int width = std::max(0, sourceCol2 - sourceCol1);

				if (targetGeometryCol > sourceCol2) targetGeometryCol -= width;
				else if (targetGeometryCol > sourceCol1)
					targetGeometryCol = sourceCol1;
			}
			const std::string replacement = indentToTab ? indentStreamVisualColumnsWithinLine(lineText, sourceCol1, sourceCol2, targetCol, payload, insertMode, keepSpaces)
			                                            : moveStreamVisualColumnsWithinLine(lineText, sourceCol1, sourceCol2, targetCol, payload, insertMode, keepSpaces);

			if (line == firstLine) targetStartColumn = targetGeometryCol;
			if (line == lastLine) targetEndColumn = targetGeometryCol + std::max(0, sourceCol2 - sourceCol1);
			if (replacement.size() != lineContentEnd - lineStart || replacement != lineText) replacements.push_back(ColumnLineReplacement{MRTextBufferModel::Range(lineStart, lineContentEnd), replacement});
			if (firstLine == lastLine) break;
		} else if (lastPartial) {
			const std::string_view lineText(text.data() + lineStart, lineContentEnd - lineStart);
			const int sourceCol1 = 0;
			const int sourceCol2 = visualColumnForLineOffset(text, starts, line, sourceGeometry.rangeEnd);
			int targetCol = indentToTab ? shiftedStreamTabColumn(settings, sourceCol1, shiftRight) : std::max(0, destCol);
			int targetGeometryCol = targetCol;
			int targetWidth = std::max(0, sourceCol2 - sourceCol1);
			const std::string payload = visualColumnsFromLine(lineText, sourceCol1, sourceCol2);
			std::string replacement;

			if (!indentToTab && !(keepSpaces && !insertMode)) {
				if (targetGeometryCol > sourceCol2) targetGeometryCol -= targetWidth;
				else if (targetGeometryCol > sourceCol1)
					targetGeometryCol = sourceCol1;
			}
			if (indentToTab && !shiftRight) {
				const int removedWidth = streamLastPartialPrefixUndentWidth(lineText, sourceCol2, settings);

				replacement = undentStreamLastPartialPrefix(lineText, sourceCol2, removedWidth, insertMode, keepSpaces);
				if (!(keepSpaces && !insertMode)) targetWidth = std::max(0, targetWidth - removedWidth);
			} else
				replacement = indentToTab ? indentStreamVisualColumnsWithinLine(lineText, sourceCol1, sourceCol2, targetCol, payload, insertMode, keepSpaces)
				                          : moveStreamVisualColumnsWithinLine(lineText, sourceCol1, sourceCol2, targetCol, payload, insertMode, keepSpaces);

			targetEndColumn = targetGeometryCol + targetWidth;
			if (replacement.size() != lineContentEnd - lineStart || replacement != lineText) replacements.push_back(ColumnLineReplacement{MRTextBufferModel::Range(lineStart, lineContentEnd), replacement});
		}
	}
	if (!replacements.empty()) {
		stageColumnLineReplacements(transaction, replacements);
		if (!editor.applyStagedTransaction(transaction, sourceGeometry.rangeStart, sourceGeometry.rangeStart, sourceGeometry.rangeStart, true).applied()) {
			if (errorText != nullptr) *errorText = "Unable to shift stream block.";
			return false;
		}
		text = editor.snapshotText();
		starts = lineStartsForText(text);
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
	setCommittedStreamGeometry(targetGeometry, text, starts, targetRangeStart, targetRangeEnd);
	mGeometry = targetGeometry;
	mGeometry.documentVersion = editor.documentVersion();
	applySelection(editor);
	applyOverlay(editor);
	editor.setCursorOffset(mGeometry.rangeStart);
	return true;
}

bool MRFEBlockOps::shiftCurrentColumnBlockHorizontally(MRFileEditor &editor, int destCol, ColumnHorizontalShiftMode mode, std::string *errorText) {
	std::string text;
	std::vector<std::size_t> starts;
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
	text = editor.snapshotText();
	starts = lineStartsForText(text);
	if (mGeometry.line2 >= starts.size()) {
		if (errorText != nullptr) *errorText = "Column block payload geometry is invalid.";
		return false;
	}
	const std::size_t firstLine = mGeometry.line1;
	const std::size_t lastLine = mGeometry.line2;
	const bool keepSpaces = configuredEditSetupSettings().columnBlockMove == "LEAVE_SPACE";
	const bool insertMode = mode == ColumnHorizontalShiftMode::UseEditorInsertMode && editor.insertModeEnabled();
	for (std::size_t line = firstLine; line <= lastLine; ++line) {
		const std::size_t lineStart = starts[line];
		const std::size_t lineEnd = lineContentEndForIndex(text, starts, line);
		const std::string_view content(text.data() + lineStart, lineEnd - lineStart);
		const std::string rowPayload = visualColumnsFromLine(content, mGeometry.col1, mGeometry.col2, ColumnFormat::DisplayCells);
		std::string replacement = moveVisualColumnsWithinLine(content, mGeometry, targetCol, rowPayload, insertMode, keepSpaces);
		if (replacement != content) columnReplacements.push_back({MRTextBufferModel::Range(lineStart, lineEnd), std::move(replacement)});
	}
	if (!columnReplacements.empty()) {
		stageColumnLineReplacements(transaction, columnReplacements);
		cursor = mGeometry.rangeStart;
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
			if (errorText != nullptr) *errorText = "Unable to shift column block.";
			return false;
		}
		text = editor.snapshotText();
		starts = lineStartsForText(text);
	}
	// Overwriting to the right after closing the source gap shifts the
	// insertion point left by the removed width.
	const bool closesGap = !insertMode && !keepSpaces && targetCol >= mGeometry.col2;
	targetGeometry = mGeometry;
	targetGeometry.col1 = closesGap ? targetCol - static_cast<int>(width) : targetCol;
	targetGeometry.col2 = targetGeometry.col1 + static_cast<int>(width);
	targetGeometry.rangeStart = offsetAtLineVisualColumn(text, starts, targetGeometry.line1, targetGeometry.col1);
	targetGeometry.rangeEnd = offsetAtLineVisualColumn(text, starts, targetGeometry.line2, targetGeometry.col2);
	commitColumnCorners(targetGeometry);
	mGeometry = targetGeometry;
	mGeometry.documentVersion = editor.documentVersion();
	applySelection(editor);
	applyOverlay(editor);
	editor.setCursorOffset(mGeometry.rangeStart);
	return true;
}

bool MRFEBlockOps::removeCurrentBlockForMove(MRFileEditor &editor, std::string *errorText) {
	std::string text;
	std::vector<std::size_t> starts;
	std::vector<MRTextBufferModel::Range> ranges;
	std::vector<ColumnLineReplacement> columnReplacements;
	std::size_t cursor = 0;
	MRTextBufferModel::StagedTransaction transaction(editor.readSnapshot(), "move-block");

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
	text = editor.snapshotText();
	starts = lineStartsForText(text);
	if (mGeometry.rangeStart > text.size() || mGeometry.rangeEnd > text.size() || mGeometry.rangeStart > mGeometry.rangeEnd) {
		if (errorText != nullptr) *errorText = "Block range is outside the editor buffer.";
		return false;
	}
	switch (mGeometry.mode) {
	case MRFEBlockMode::Stream:
	case MRFEBlockMode::Line:
		if (mGeometry.rangeStart < mGeometry.rangeEnd) ranges.push_back(MRTextBufferModel::Range(mGeometry.rangeStart, mGeometry.rangeEnd));
		cursor = mGeometry.rangeStart;
		break;
	case MRFEBlockMode::Column:
		collectColumnRemoval(text, starts, mGeometry, configuredEditSetupSettings().columnBlockMove == "LEAVE_SPACE", columnReplacements);
		cursor = mGeometry.rangeStart;
		if (!columnReplacements.empty()) cursor = columnReplacements.front().range.start;
		break;
	case MRFEBlockMode::None:
		if (errorText != nullptr) *errorText = "No block mode selected.";
		return false;
	}
	if (ranges.empty() && columnReplacements.empty()) {
		clear(editor);
		editor.setCursorOffset(cursor);
		return true;
	}
	switch (mGeometry.mode) {
	case MRFEBlockMode::Stream:
		if (configuredEditSetupSettings().columnBlockMove == "LEAVE_SPACE") {
			const std::string replacement = streamKeepSpaceText(std::string_view(text.data() + mGeometry.rangeStart, mGeometry.rangeEnd - mGeometry.rangeStart));

			transaction.replace(MRTextBufferModel::Range(mGeometry.rangeStart, mGeometry.rangeEnd), replacement);
			break;
		}
		for (std::size_t index = ranges.size(); index > 0; --index)
			transaction.erase(ranges[index - 1]);
		break;
	case MRFEBlockMode::Line:
		for (std::size_t index = ranges.size(); index > 0; --index)
			transaction.erase(ranges[index - 1]);
		break;
	case MRFEBlockMode::Column:
		stageColumnLineReplacements(transaction, columnReplacements);
		break;
	case MRFEBlockMode::None:
		break;
	}
	if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
		if (errorText != nullptr) *errorText = "Unable to move block.";
		return false;
	}
	mGeometry = MRFEBlockGeometry();
	deactivateVisual(editor);
	editor.setCursorOffset(cursor);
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
	if (mode == MRFEBlockMode::None) return false;
	mGeometry = MRFEBlockGeometry();
	mGeometry.mode = mode;
	mGeometry.status = MRFEBlockStatus::Committed;
	mGeometry.hidden = false;
	mGeometry.documentVersion = editor.documentVersion();
	mGeometry.anchor = anchor;
	mGeometry.cursor = cursor;
	mGeometry.anchorLine = editor.lineIndexOfOffset(anchor);
	mGeometry.cursorLine = editor.lineIndexOfOffset(cursor);
	mGeometry.anchorColumn = anchorColumn >= 0 ? anchorColumn : std::max(0, static_cast<int>(editor.columnOfOffset(anchor)));
	mGeometry.cursorColumn = cursorColumn >= 0 ? cursorColumn : std::max(0, static_cast<int>(editor.columnOfOffset(cursor)));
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
	std::string text;

	if (errorText != nullptr) errorText->clear();
	arena.clear();
	if (!hasVisibleBlock()) {
		if (errorText != nullptr) *errorText = "No visible block marked.";
		return false;
	}
	normalize(editor);
	text = editor.snapshotText();
	if (mGeometry.rangeStart > text.size() || mGeometry.rangeEnd > text.size() || mGeometry.rangeStart > mGeometry.rangeEnd) {
		if (errorText != nullptr) *errorText = "Block range is outside the editor buffer.";
		return false;
	}
	switch (mGeometry.mode) {
	case MRFEBlockMode::Stream:
		if (!arena.assign(std::string_view(text.data() + mGeometry.rangeStart, mGeometry.rangeEnd - mGeometry.rangeStart))) return false;
		return true;
	case MRFEBlockMode::Line:
		if (!arena.assign(std::string_view(text.data() + mGeometry.rangeStart, mGeometry.rangeEnd - mGeometry.rangeStart))) return false;
		return true;
	case MRFEBlockMode::Column: {
		return captureColumnRows(text, lineStartsForText(text), mGeometry, arena);
	}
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
		const std::string text = editor.snapshotText();
		arena.clear();
		if (!captureColumnRows(text, lineStartsForText(text), mGeometry, arena, &message.columnRowEnds)) return false;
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
	std::string working;
	std::vector<std::size_t> starts;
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
		MRFEArenaAllocator insertArena;

		rangeStart = editor.cursorOffset();
		if (paddingColumns > 0) static_cast<void>(insertArena.appendFill(static_cast<std::size_t>(paddingColumns), ' '));
		static_cast<void>(insertArena.append(payload));
		if (editor.insertModeEnabled())
			transaction.insert(rangeStart, insertArena.view());
		else {
			working = editor.snapshotText();
			starts = lineStartsForText(working);
			rangeEnd = overwriteEndForStreamPayload(working, starts, rangeStart, insertArena.size());
			transaction.replace(MRTextBufferModel::Range(rangeStart, rangeEnd), insertArena.view());
		}
		cursor = rangeStart + insertArena.size();
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
			if (errorText != nullptr) *errorText = operationError;
			return false;
		}
		rangeStart += static_cast<std::size_t>(std::max(0, paddingColumns));
		return setCommittedStream(editor, rangeStart, rangeStart + payload.size());
	}
	case MRFEBlockMode::Line: {
		working = editor.snapshotText();
		starts = lineStartsForText(working);
		const std::size_t targetLine = lineIndexForOffset(starts, editor.cursorOffset());
		rangeStart = starts.empty() ? 0 : starts[std::min(targetLine, starts.size() - 1)];
		if (editor.insertModeEnabled())
			transaction.insert(rangeStart, payload);
		else {
			rangeEnd = overwriteEndForLinePayload(working, starts, targetLine, message.rowCount);
			transaction.replace(MRTextBufferModel::Range(rangeStart, rangeEnd), payload);
		}
		rangeEnd = rangeStart + payload.size();
		cursor = rangeEnd;
		if (!editor.applyStagedTransaction(transaction, cursor, cursor, cursor, true).applied()) {
			if (errorText != nullptr) *errorText = operationError;
			return false;
		}
		mGeometry = MRFEBlockGeometry();
		working = editor.snapshotText();
		starts = lineStartsForText(working);
		setCommittedLineGeometry(mGeometry, working, starts, targetLine, targetLine + (message.rowCount == 0 ? 0 : message.rowCount - 1));
		mGeometry.documentVersion = editor.documentVersion();
		applySelection(editor);
		applyOverlay(editor);
		return true;
	}
	case MRFEBlockMode::Column: {
		working = editor.snapshotText();
		starts = lineStartsForText(working);
		const std::size_t targetLine = lineIndexForOffset(starts, editor.cursorOffset());
		const std::size_t rowCount = message.rowCount;
		const std::size_t width = message.columnWidth;
		const int destCol = std::max(0, editor.displayedCursorColumn());
		const std::string lineSeparator = lineSeparatorForText(working);

		if (rowCount == 0 || width == 0 || rowCount > message.payload.size() / width ||
		    (!message.columnRowEnds.empty() && message.columnRowEnds.size() != rowCount)) {
			if (errorText != nullptr) *errorText = "Column block payload geometry is invalid.";
			return false;
		}
		const MRFEBlockGeometry target = placeColumnRows(working, starts, targetLine, destCol, message.payload, message.columnRowEnds,
		                                                 rowCount, width, editor.insertModeEnabled(), lineSeparator, &transaction);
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
