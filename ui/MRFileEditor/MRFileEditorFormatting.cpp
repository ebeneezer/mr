#include "MRFileEditor.hpp"
#include "../../config/settings/MRSettingsStorage.hpp"
#include "../MREditWindow.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace {
std::size_t leadingWhitespaceBytes(std::string_view text) noexcept {
	std::size_t bytes = 0;

	while (bytes < text.size() && (text[bytes] == ' ' || text[bytes] == '\t')) ++bytes;
	return bytes;
}

bool containsNonWhitespace(std::string_view text) noexcept {
	for (char ch : text)
		if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') return true;
	return false;
}

std::string readParagraph(const MRTextBufferModel &model, MRTextBufferModel::Range &range) {
	range.start = range.end = model.cursor();
	while (range.start > 0) {
		const std::size_t previous = model.lineStart(model.prevLine(range.start));
		if (isBlankString(model.lineText(previous))) break;
		range.start = previous;
	}

	std::string text;
	for (std::size_t pos = range.start; pos < model.length();) {
		const std::string line = model.lineText(pos);
		if (isBlankString(line)) break;
		if (!text.empty()) text.push_back('\n');
		text += line;
		pos = model.nextLine(pos);
		// On a blank line the original selection can end inside its indent.
		range.end = std::max(range.end, pos);
	}
	return text;
}
} // namespace

bool MRFileEditor::formatParagraph(int rightMargin) {
	return formatParagraph(effectiveEditSetupSettings().leftMargin, rightMargin);
}

std::string MRFileEditor::buildFormattedParagraphText(std::string_view paragraphText, int leftMargin, int rightMargin) const {
	return MRTextFormatting::formatParagraphText(paragraphText, leftMargin, rightMargin);
}

bool MRFileEditor::formatParagraph(int leftMargin, int rightMargin) {
	if (mReadOnly) return false;

	MRTextBufferModel::Range range;
	const std::string paragraphText = readParagraph(mBufferModel, range);
	if (range.empty()) return true;
	std::string formattedText = buildFormattedParagraphText(paragraphText, leftMargin, rightMargin);
	if (formattedText.empty()) return true;

	MRTextBufferModel::StagedTransaction transaction(mBufferModel.readSnapshot(), "format-paragraph");
	transaction.replace(range, formattedText);
	return applyStagedTransaction(transaction, range.start, range.start, range.start, true).applied();
}

bool MRFileEditor::formatDocument(int leftMargin, int rightMargin) {
	if (mReadOnly) return false;

	const std::size_t cursor = mBufferModel.cursor();
	std::string formattedText;
	{
		const MRTextBufferModel::ReadSnapshot snapshot = mBufferModel.readSnapshot();
		mr::editor::SnapshotLineReader lines(snapshot, 0);
		std::string paragraph;
		while (lines.offset() < snapshot.length()) {
			const std::string_view line = lines.next();
			if (!isBlankString(line)) {
				if (!paragraph.empty()) paragraph.push_back('\n');
				paragraph.append(line);
				continue;
			}
			if (!paragraph.empty()) {
				formattedText += buildFormattedParagraphText(paragraph, leftMargin, rightMargin);
				paragraph.clear();
			}
			formattedText.push_back('\n');
		}
		if (!paragraph.empty()) formattedText += buildFormattedParagraphText(paragraph, leftMargin, rightMargin);
	}
	return replaceWholeBuffer(formattedText, std::min(cursor, formattedText.size()));
}

bool MRFileEditor::justifyParagraph(int leftMargin, int rightMargin) {
	if (mReadOnly) return false;

	MRTextBufferModel::Range range;
	const std::string paragraphText = readParagraph(mBufferModel, range);
	if (range.empty()) return true;
	std::string justifiedText = MRTextFormatting::justifyParagraphText(paragraphText, leftMargin, rightMargin);
	if (justifiedText.empty()) return true;
	return replaceRangeAndSelect(static_cast<uint>(range.start), static_cast<uint>(range.end), justifiedText.data(), static_cast<uint>(justifiedText.size()));
}

bool MRFileEditor::prettifyBlockOrFile() {
	if (mReadOnly) return false;
	refreshConfiguredVisualSettings();
	const MREditSetupSettings settings = effectiveEditSetupSettings();
	const std::string indentStyle = upperAscii(settings.indentStyle);
	const std::size_t length = mBufferModel.length();
	MRSyntaxLanguage operationLanguage = mBufferModel.language();
	std::string operationIndentStyle = indentStyle;
	std::size_t rangeStart = 0;
	std::size_t rangeEnd = length;

	if (operationLanguage != MRSyntaxLanguage::PlainText && operationIndentStyle != "SMART") operationIndentStyle = "SMART";
	if (operationIndentStyle != "AUTOMATIC" && operationIndentStyle != "SMART") return true;
	if (hasTextSelection()) {
		rangeStart = selectionStartOffset();
		rangeEnd = selectionEndOffset();
	} else {
		MREditWindow *window = dynamic_cast<MREditWindow *>(owner);
		if (window != nullptr && window->getEditor() == this && window->hasBlock()) {
			const int firstBlockLine = window->blockLine1();
			const int lastBlockLine = window->blockLine2();
			const std::size_t lineCount = mBufferModel.lineCount();
			if (firstBlockLine > 0 && lastBlockLine >= firstBlockLine && lineCount > 0) {
				const std::size_t firstLineIndex = std::min<std::size_t>(static_cast<std::size_t>(firstBlockLine - 1), lineCount - 1);
				const std::size_t lastLineIndex = std::min<std::size_t>(static_cast<std::size_t>(lastBlockLine - 1), lineCount - 1);
				rangeStart = mBufferModel.lineStartByIndex(firstLineIndex);
				rangeEnd = nextLineOffset(mBufferModel.lineStartByIndex(lastLineIndex));
			}
		}
	}
	if (length == 0) return true;

	rangeStart = std::min(rangeStart, length);
	rangeEnd = std::min(std::max(rangeEnd, rangeStart), length);
	const std::size_t firstLineStart = lineStartOffset(rangeStart);
	std::size_t lastProbe = rangeEnd;
	if (lastProbe > firstLineStart && lastProbe > 0) --lastProbe;
	else
		lastProbe = firstLineStart;
	const std::size_t lastLineStart = lineStartOffset(std::min(lastProbe, length));
	std::size_t editEnd = nextLineOffset(lastLineStart);
	if (editEnd <= firstLineStart) editEnd = length;

	const bool wholeFile = firstLineStart == 0 && editEnd >= length;
	const bool cFamily = operationLanguage == MRSyntaxLanguage::C || operationLanguage == MRSyntaxLanguage::Cpp;
	const MRUiIndentStyle uiIndentStyle = configuredUiIndentStyle();
	std::vector<std::pair<int, int>> braceColumns;
	int pendingBraceColumn = 0;
	bool preprocessorContinuation = false;
	bool haveNextSmartColumn = false;
	bool firstNonBlankLine = true;
	int nextSmartColumn = 1;
	std::vector<std::size_t> formattedLineStarts;
	std::vector<int> formattedColumns;
	std::string originalText;
	std::string formattedText;

	originalText.reserve(editEnd - firstLineStart);
	formattedText.reserve(editEnd - firstLineStart);
	for (std::size_t pos = firstLineStart; pos < editEnd; ++pos)
		originalText.push_back(charAtOffset(pos));

	for (std::size_t lineStart = cFamily ? 0 : firstLineStart; lineStart < editEnd;) {
		const std::size_t nextLineStart = nextLineOffset(lineStart);
		const std::string lineText = mBufferModel.lineText(lineStart);
		const bool hasContent = containsNonWhitespace(lineText);
		const bool inRange = lineStart >= firstLineStart;
		const std::size_t leadingBytes = leadingWhitespaceBytes(lineText);
		std::size_t bodyOffset = leadingBytes;
		const std::size_t lineBodyEnd = std::min(lineStart + lineText.size(), nextLineStart);
		std::string replacement;
		std::string formattedLine;

		// Preprocessor continuations are one directive, not C/C++ statement context.
		const bool preprocessorLine = cFamily && (preprocessorContinuation || (leadingBytes < lineText.size() && lineText[leadingBytes] == '#'));
		if (preprocessorLine) {
			preprocessorContinuation = !lineText.empty() && lineText.back() == '\\';
			if (inRange) {
				formattedText += lineText;
				for (std::size_t pos = lineBodyEnd; pos < nextLineStart && pos < editEnd; ++pos)
					formattedText.push_back(charAtOffset(pos));
			}
			lineStart = nextLineStart;
			continue;
		}

		if (hasContent) {
			int targetColumn = leadingIndentColumnForLine(lineStart);
			std::string_view body(lineText.data() + leadingBytes, lineText.size() - leadingBytes);
			while (!body.empty() && (body.back() == ' ' || body.back() == '\t')) body.remove_suffix(1);
			const bool runInBrace = cFamily && uiIndentStyle == MRUiIndentStyle::Horstmann && body.size() > 1 && body.front() == '{' &&
			                        body.find('}', 1) == std::string_view::npos && body.find('{', 1) == std::string_view::npos;
			const bool openingBraceLine = cFamily && (body == "{" || runInBrace);
			const bool indentedBraces = uiIndentStyle == MRUiIndentStyle::Whitesmiths || (uiIndentStyle == MRUiIndentStyle::Gnome && !braceColumns.empty());
			const bool commentLine = cFamily && (body.starts_with("//") || body.starts_with("/*") || body.starts_with("*"));
			int closedParentColumn = 0;
			if (operationIndentStyle == "SMART" && inRange) {
				if (haveNextSmartColumn)
					targetColumn = nextSmartColumn;
				else if (firstNonBlankLine && wholeFile)
					targetColumn = 1;
				if (openingBraceLine && pendingBraceColumn > 0 && !indentedBraces) targetColumn = pendingBraceColumn;
			}
			if (cFamily) {
				for (char ch : body) {
					if (ch == ' ' || ch == '\t') continue;
					if (ch != '}' || braceColumns.empty()) break;
					if (inRange) targetColumn = braceColumns.back().first;
					closedParentColumn = braceColumns.back().second;
					braceColumns.pop_back();
				}
			}
			if (operationIndentStyle == "SMART" && inRange && closedParentColumn == 0) {
				const int dedentColumn = smartDedentTargetColumnForLine(lineStart, targetColumn, operationLanguage, false, formattedLineStarts, formattedColumns);
				if (dedentColumn > 0) targetColumn = dedentColumn;
			}
			if (inRange) {
				replacement = buildEditIndentFill(settings, 1, std::max(1, targetColumn), settings.tabExpand);
				if (runInBrace) {
					const int bodyColumn = smartIndentTargetColumnForContext(lineStart, lineText.size(), targetColumn, operationLanguage);
					replacement += "{";
					replacement += buildEditIndentFill(settings, targetColumn + 1, bodyColumn, settings.tabExpand);
					bodyOffset = leadingBytes + 1;
					while (bodyOffset < lineText.size() && (lineText[bodyOffset] == ' ' || lineText[bodyOffset] == '\t')) ++bodyOffset;
				}
				formattedLineStarts.push_back(lineStart);
				formattedColumns.push_back(std::max(1, targetColumn));
			}
			if (operationIndentStyle == "SMART" && !commentLine) {
				nextSmartColumn = smartIndentTargetColumnForContext(lineStart, lineText.size(), targetColumn, operationLanguage);
				if (cFamily) {
					// Only structural brace leads participate; completed declarations do not open a body.
					const bool opensBrace = openingBraceLine || (!body.empty() && body.back() == '{' && nextSmartColumn > targetColumn);
					if (opensBrace) {
						const int parentColumn = openingBraceLine && pendingBraceColumn > 0 ? pendingBraceColumn : targetColumn;
						braceColumns.emplace_back(targetColumn, parentColumn);
					} else if (closedParentColumn > 0)
						nextSmartColumn = closedParentColumn;
					else if (!body.empty() && (body.back() == ';' || body.back() == '}'))
						nextSmartColumn = targetColumn;
					pendingBraceColumn = !opensBrace && nextSmartColumn > targetColumn ? targetColumn : 0;
				}
				haveNextSmartColumn = true;
				firstNonBlankLine = false;
			}
		}

		if (!inRange) {
			lineStart = nextLineStart;
			continue;
		}
		formattedLine = replacement;
		formattedLine.append(lineText.data() + bodyOffset, lineText.size() - bodyOffset);
		formattedText += formattedLine;
		for (std::size_t pos = lineBodyEnd; pos < nextLineStart && pos < editEnd; ++pos)
			formattedText.push_back(charAtOffset(pos));
		lineStart = nextLineStart;
	}
	if (formattedText == originalText) return true;
	MRTextBufferModel::StagedTransaction transaction(mBufferModel.readSnapshot(), "prettify-block-or-file");
	transaction.replace(MRTextBufferModel::Range(firstLineStart, editEnd), formattedText);
	return applyStagedTransaction(transaction, cursorOffset(), selectionStartOffset(), selectionEndOffset(), true).applied();
}

void MRFileEditor::effectiveFormatMargins(const MREditSetupSettings &settings, int &leftMargin, int &rightMargin) const noexcept {
	MRTextFormatting::effectiveMargins(settings, leftMargin, rightMargin);
}

bool MRFileEditor::persistVisibleEditSetupSettings(const MREditSetupSettings &settings, const std::string &errorPrefix) {
	MREditSetupSettings previousSettings = configuredEditSetupSettings();
	MRSettingsWriteReport writeReport;
	std::string errorText;

	if (!setConfiguredEditSetupSettings(settings, &errorText)) {
		mr::messageline::postAutoTimed(mr::messageline::Owner::DialogInteraction, errorPrefix + errorText, mr::messageline::Kind::Error, mr::messageline::kPriorityHigh);
		return false;
	}
	if (!persistConfiguredSettingsSnapshot(&errorText, &writeReport)) {
		static_cast<void>(setConfiguredEditSetupSettings(previousSettings, nullptr));
		mr::messageline::postAutoTimed(mr::messageline::Owner::DialogInteraction, errorPrefix + errorText, mr::messageline::Kind::Error, mr::messageline::kPriorityHigh);
		return false;
	}
	return true;
}

bool MRFileEditor::previewVisibleEditSetupSettings(const MREditSetupSettings &settings, const std::string &errorPrefix) {
	std::string errorText;

	if (!setConfiguredEditSetupSettings(settings, &errorText)) {
		mr::messageline::postAutoTimed(mr::messageline::Owner::DialogInteraction, errorPrefix + errorText, mr::messageline::Kind::Error, mr::messageline::kPriorityHigh);
		return false;
	}
	refreshConfiguredVisualSettings();
	return true;
}

bool MRFileEditor::finalizeVisibleEditSetupPreview(const MREditSetupSettings &previousSettings, const std::string &errorPrefix) {
	MRSettingsWriteReport writeReport;
	std::string errorText;

	if (persistConfiguredSettingsSnapshot(&errorText, &writeReport)) return true;
	static_cast<void>(setConfiguredEditSetupSettings(previousSettings, nullptr));
	refreshConfiguredVisualSettings();
	mr::messageline::postAutoTimed(mr::messageline::Owner::DialogInteraction, errorPrefix + errorText, mr::messageline::Kind::Error, mr::messageline::kPriorityHigh);
	return false;
}


bool MRFileEditor::wrapCurrentLineOnce(int leftMargin, int rightMargin) {
	const std::size_t cursor = cursorOffset();
	const std::size_t lineStart = lineStartOffset(cursor);
	const std::size_t lineEnd = lineEndOffset(cursor);
	const int safeLeftMargin = std::max(1, leftMargin);
	const int safeRightMargin = std::max(safeLeftMargin, rightMargin);
	const int lineWidth = charColumn(lineStart, lineEnd);
	const std::string indent(static_cast<std::size_t>(safeLeftMargin - 1), ' ');
	const std::string replacement = "\n" + indent;
	std::size_t limitOffset = std::min(charPtrOffset(lineStart, safeRightMargin), lineEnd);
	std::size_t replaceStart = limitOffset;
	std::size_t replaceEnd = limitOffset;
	bool breakFound = false;
	MRTextBufferModel::StagedTransaction transaction(mBufferModel.readSnapshot(), "live-word-wrap-line");
	std::size_t newCursor = cursor;

	if (lineWidth <= safeRightMargin) return false;
	for (std::size_t probe = limitOffset; probe > lineStart; probe = prevCharOffset(probe)) {
		const std::size_t candidate = prevCharOffset(probe);
		const char ch = charAtOffset(candidate);

		if (ch != ' ' && ch != '\t') continue;
		breakFound = true;
		replaceStart = candidate;
		replaceEnd = probe;
		while (replaceStart > lineStart) {
			const std::size_t previous = prevCharOffset(replaceStart);
			const char previousChar = charAtOffset(previous);
			if (previousChar != ' ' && previousChar != '\t') break;
			replaceStart = previous;
		}
		while (replaceEnd < lineEnd) {
			const char nextChar = charAtOffset(replaceEnd);
			if (nextChar != ' ' && nextChar != '\t') break;
			replaceEnd = nextCharOffset(replaceEnd);
		}
		break;
	}
	if (!breakFound) {
		replaceStart = lineStart;
		replaceEnd = lineStart;
	}
	transaction.replace(MRTextBufferModel::Range(replaceStart, replaceEnd), replacement);
	if (cursor <= replaceStart) newCursor = cursor;
	else if (cursor >= replaceEnd)
		newCursor = cursor - (replaceEnd - replaceStart) + replacement.size();
	else
		newCursor = replaceStart + replacement.size();
	const bool applied = applyStagedTransaction(transaction, newCursor, newCursor, newCursor, true).applied();
	return applied && replaceStart > lineStart;
}

void MRFileEditor::applyLiveWordWrapAfterTextInput() {
	MREditSetupSettings settings = effectiveEditSetupSettings();
	int leftMargin = 1;
	int rightMargin = 78;

	if (mWordWrapSuppressed) settings.wordWrap = false;
	if (mReadOnly || !settings.wordWrap) return;
	effectiveFormatMargins(settings, leftMargin, rightMargin);
	for (int wraps = 0; wraps < 64; ++wraps)
		if (!wrapCurrentLineOnce(leftMargin, rightMargin)) break;
}
