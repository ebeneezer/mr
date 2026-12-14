#include "MRFEBlockOps.hpp"
#include "MRFileEditor.hpp"

#include <algorithm>
#include <string_view>
#include <vector>

bool MRFEBlockOps::shiftCurrentBlockToTab(MRFileEditor &editor, bool indent, std::string *errorText) {
	if (errorText != nullptr) errorText->clear();
	// Line and stream shifts use these bounds. Converting a stream to a
	// line block normalizes the new bounds in setCommittedBlock.
	normalize(editor);
	switch (mGeometry.mode) {
	case MRFEBlockMode::Line:
		return shiftCurrentLineBlockToTab(editor, indent, errorText);
	case MRFEBlockMode::Column:
		return shiftCurrentColumnBlockToTab(editor, indent, errorText);
	case MRFEBlockMode::Stream:
		return shiftCurrentStreamBlockToTab(editor, indent, errorText);
	case MRFEBlockMode::None:
		if (errorText != nullptr) *errorText = "Line, column or stream block required.";
		return false;
	}
	if (errorText != nullptr) *errorText = "Line, column or stream block required.";
	return false;
}

bool MRFEBlockOps::shiftCurrentLineBlockToTab(MRFileEditor &editor, bool indent, std::string *errorText) {
	if (errorText != nullptr) errorText->clear();
	if (editor.isReadOnly()) {
		if (errorText != nullptr) *errorText = "Editor is read-only.";
		return false;
	}
	if (mGeometry.mode != MRFEBlockMode::Line) {
		if (errorText != nullptr) *errorText = "Line block required.";
		return false;
	}
	const std::size_t firstLineStart = mGeometry.rangeStart;
	const std::size_t lastLineStart = editor.bufferModel().lineStartByIndex(mGeometry.line2);
	std::size_t blockEnd = mGeometry.rangeEnd;
	if (firstLineStart >= blockEnd) {
		if (errorText != nullptr) *errorText = "Line block range is outside the editor buffer.";
		return false;
	}
	MREditSetupSettings settings;
	static_cast<void>(effectiveEditSetupSettingsForPath(editor.hasPersistentFileName() ? editor.persistentFileName() : "", settings));
	const MRTextBufferModel::ReadSnapshot snapshot = editor.readSnapshot();
	MRTextBufferModel::StagedTransaction transaction(snapshot, indent ? "indent-line-block" : "undent-line-block");
	struct LineIndent {
		std::size_t start;
		std::size_t bytes;
		int column;
	};
	std::vector<LineIndent> prefixes;
	mr::editor::SnapshotLineReader reader(snapshot, mGeometry.line1);
	int blockIndentColumn = 0;
	while (reader.offset() <= lastLineStart && reader.offset() < blockEnd) {
		const std::size_t lineStart = reader.offset();
		const std::string_view line = reader.next();
		std::size_t bytes = line.find_first_not_of(' ');
		if (bytes == std::string_view::npos) continue;
		const bool hasTab = line[bytes] == '\t';
		if (hasTab) bytes = line.find_first_not_of(" \t", bytes);
		if (bytes == std::string_view::npos) continue;
		// Only tabs require the editor's display-column calculation.
		const int column = hasTab ? editor.leadingIndentColumnForText(line) : static_cast<int>(bytes) + 1;
		if (blockIndentColumn == 0 || column < blockIndentColumn) blockIndentColumn = column;
		if (!indent && blockIndentColumn == 1) break;
		prefixes.push_back({lineStart, bytes, column});
	}
	int blockTargetColumn = blockIndentColumn;
	if (blockIndentColumn > 0) {
		if (indent)
			blockTargetColumn = resolvedEditFormatTabDisplayColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, blockIndentColumn);
		else {
			std::string normalizedFormatLine;
			int leftMargin = settings.leftMargin;
			int rightMargin = settings.rightMargin;
			static_cast<void>(normalizeEditFormatLine(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, normalizedFormatLine, &leftMargin, &rightMargin, nullptr));
			if (blockIndentColumn > rightMargin)
				blockTargetColumn = ((blockIndentColumn - 2) / clampEditFormatTabSize(settings.tabSize)) * clampEditFormatTabSize(settings.tabSize) + 1;
			else
				blockTargetColumn = prevResolvedEditFormatTabStopColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, blockIndentColumn);
		}
	}
	const int blockIndentDelta = blockTargetColumn - blockIndentColumn;
	// Stage prefixes from the bottom so every range still addresses the snapshot.
	int previousTarget = 0;
	std::string replacement;
	for (auto it = prefixes.rbegin(); blockIndentDelta != 0 && it != prefixes.rend(); ++it) {
		const int targetColumn = std::max(1, it->column + blockIndentDelta);
		if (targetColumn != previousTarget) {
			replacement = buildEditIndentFill(settings, 1, targetColumn, settings.tabExpand);
			previousTarget = targetColumn;
		}
		// Equal byte counts can still move the text when a tab replaces a space.
		if (it->bytes == replacement.size() && editor.leadingIndentColumnForText(replacement) == it->column &&
		    snapshot.lineText(it->start).compare(0, it->bytes, replacement) == 0) continue;
		transaction.replace(MRTextBufferModel::Range(it->start, it->start + it->bytes), replacement);
		blockEnd = blockEnd - it->bytes + replacement.size();
	}
	if (!transaction.empty() && !editor.applyStagedTransaction(transaction, firstLineStart, firstLineStart, firstLineStart, true).applied()) {
		if (errorText != nullptr) *errorText = indent ? "Unable to indent line block." : "Unable to undent line block.";
		return false;
	}
	if (!setCommittedBlock(editor, MRFEBlockMode::Line, firstLineStart, blockEnd - 1)) return false;
	editor.setCursorOffset(firstLineStart);
	return true;
}

bool MRFEBlockOps::shiftCurrentStreamBlockToTab(MRFileEditor &editor, bool indent, std::string *errorText) {
	if (errorText != nullptr) errorText->clear();
	if (editor.isReadOnly()) {
		if (errorText != nullptr) *errorText = "Editor is read-only.";
		return false;
	}
	if (!hasVisibleBlock()) {
		if (errorText != nullptr) *errorText = "No visible block marked.";
		return false;
	}
	if (mGeometry.mode != MRFEBlockMode::Stream) {
		if (errorText != nullptr) *errorText = "Stream block required.";
		return false;
	}
	if (mGeometry.rangeStart >= mGeometry.rangeEnd || !setCommittedBlock(editor, MRFEBlockMode::Line, mGeometry.rangeStart, mGeometry.rangeEnd - 1)) {
		if (errorText != nullptr) *errorText = "Unable to normalize stream block to lines.";
		return false;
	}
	return shiftCurrentLineBlockToTab(editor, indent, errorText);
}
