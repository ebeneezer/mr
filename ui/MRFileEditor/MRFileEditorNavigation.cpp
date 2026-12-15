#include "MRFileEditor.hpp"

#include <algorithm>

bool MRFileEditor::freeCursorMovementEnabled() const noexcept {
	return mCursorBehaviour == MRCursorBehaviour::FreeMovement;
}

bool MRFileEditor::freeCursorVirtualMovementAllowed() const noexcept {
	return freeCursorMovementEnabled() && (!mBufferModel.hasSelection() || mBlockOverlayActive || configuredPersistentBlocksSetting());
}

int MRFileEditor::actualCursorVisualColumn(std::size_t offset) const noexcept {
	return charColumn(offset, offset);
}

int MRFileEditor::displayedCursorColumn() const noexcept {
	const int actualColumn = actualCursorVisualColumn(mBufferModel.cursor());
	if (!freeCursorMovementEnabled()) return actualColumn;
	if (mBufferModel.cursor() == mBufferModel.length() && mCursorVisualLine > cachedCursorLineIndex()) return mCursorVisualColumn;
	return std::max(actualColumn, mCursorVisualColumn);
}

std::size_t MRFileEditor::displayedCursorLineIndex() const noexcept {
	const std::size_t actualLine = cachedCursorLineIndex();
	if (!freeCursorMovementEnabled()) return actualLine;
	if (mBufferModel.cursor() != mBufferModel.length() || mBufferModel.hasSelection()) return actualLine;
	return std::max(actualLine, mCursorVisualLine);
}

std::size_t MRFileEditor::blockCursorLineIndex() const noexcept {
	const std::size_t actualLine = cachedCursorLineIndex();
	if (!freeCursorMovementEnabled()) return actualLine;
	return std::max(actualLine, mCursorVisualLine);
}

std::size_t MRFileEditor::cachedCursorLineIndex() const noexcept {
	const std::size_t documentId = mBufferModel.documentId();
	const std::size_t version = mBufferModel.version();
	const std::size_t cursor = mBufferModel.cursor();
	const bool exact = mBufferModel.exactLineCountKnown();
	const bool useEstimatedLine = !exact && useApproximateLargeFileMetrics();
	const bool cachedValueExact = !useEstimatedLine;

	if (mCachedCursorLineDocumentId == documentId && mCachedCursorLineVersion == version && mCachedCursorLineOffset == cursor && mCachedCursorLineExact == cachedValueExact) return mCachedCursorLineIndexValue;

	mCachedCursorLineDocumentId = documentId;
	mCachedCursorLineVersion = version;
	mCachedCursorLineOffset = cursor;
	mCachedCursorLineExact = cachedValueExact;
	mCachedCursorLineIndexValue = useEstimatedLine ? mBufferModel.estimatedLineIndex(cursor) : mBufferModel.lineIndex(cursor);
	return mCachedCursorLineIndexValue;
}

void MRFileEditor::syncDisplayedCursorColumnFromCursor(bool preserveFreeColumn) noexcept {
	const int actualColumn = actualCursorVisualColumn(mBufferModel.cursor());

	if (!freeCursorMovementEnabled() || !preserveFreeColumn) {
		mCursorVisualLine = cachedCursorLineIndex();
		mCursorVisualColumn = actualColumn;
		return;
	}
	if (mCursorVisualLine < cachedCursorLineIndex()) mCursorVisualLine = cachedCursorLineIndex();
	if (mCursorVisualColumn < actualColumn) mCursorVisualColumn = actualColumn;
}

std::size_t MRFileEditor::cursorOffset() const noexcept {
	return mBufferModel.cursor();
}

std::size_t MRFileEditor::bufferLength() const noexcept {
	return mBufferModel.length();
}

std::size_t MRFileEditor::selectionStartOffset() const noexcept {
	return mBufferModel.selectionStart();
}

std::size_t MRFileEditor::selectionEndOffset() const noexcept {
	return mBufferModel.selectionEnd();
}

std::size_t MRFileEditor::selectionAnchorOffset() const noexcept {
	return mSelectionAnchor;
}

std::size_t MRFileEditor::selectionCursorOffset() const noexcept {
	return mBufferModel.cursor();
}

bool MRFileEditor::hasTextSelection() const noexcept {
	return mBufferModel.hasSelection();
}

std::size_t MRFileEditor::lineStartOffset(std::size_t pos) const noexcept {
	return mBufferModel.lineStart(pos);
}

std::size_t MRFileEditor::lineEndOffset(std::size_t pos) const noexcept {
	return mBufferModel.lineEnd(pos);
}

std::size_t MRFileEditor::nextLineOffset(std::size_t pos) const noexcept {
	return mBufferModel.nextLine(pos);
}

std::size_t MRFileEditor::prevLineOffset(std::size_t pos) const noexcept {
	return mBufferModel.prevLine(pos);
}

std::size_t MRFileEditor::lineIndexOfOffset(std::size_t pos) const noexcept {
	return mBufferModel.lineIndex(pos);
}

std::size_t MRFileEditor::columnOfOffset(std::size_t pos) const noexcept {
	return mBufferModel.column(pos);
}

char MRFileEditor::charAtOffset(std::size_t pos) const noexcept {
	return mBufferModel.charAt(pos);
}

std::string MRFileEditor::lineTextAtOffset(std::size_t pos) const {
	return mBufferModel.lineText(pos);
}

std::size_t MRFileEditor::scanDocumentLine(std::size_t start, std::size_t end, int columnLimit, int &visual) const noexcept {
	const auto &document = mBufferModel.document();
	const std::size_t count = document.pieceCount();
	std::size_t pos = start;
	std::size_t base = 0;
	for (std::size_t i = 0; i < count && pos < end; ++i) {
		const auto piece = document.pieceChunk(i);
		// A UTF-8 character can end in a later piece. Skip its consumed bytes.
		const std::size_t local = pos - base;
		base += piece.length;
		if (local >= piece.length) continue;
		const TStringView text(piece.data + local, piece.length - local);
		pos += scanLinePrefix(text, end - pos, columnLimit, visual, i + 1 < count ? i + 1 : 0);
		if (pos < base) break;
	}
	return pos;
}

int MRFileEditor::charColumn(std::size_t start, std::size_t pos) const noexcept {
	const std::size_t lineStart = mBufferModel.lineStart(start);
	const std::size_t end = pos < lineStart ? mBufferModel.length() : std::min(pos, mBufferModel.length());
	int visual = 0;
	scanDocumentLine(lineStart, end, INT_MAX, visual);
	return visual;
}

void MRFileEditor::setCursorOffset(std::size_t pos, int) {
	moveCursor(std::min(pos, mBufferModel.length()), false, false);
}

void MRFileEditor::setCursorOffsetAtVisualColumn(std::size_t pos, int visualColumn, bool preserveViewport) {
	moveCursor(std::min(pos, mBufferModel.length()), false, false, visualColumn, preserveViewport);
}

bool MRFileEditor::scrollWindowByLines(int deltaRows) {
	int maxY = vScrollBar != nullptr ? vScrollBar->maxVal : std::max(0, limit.y - size.y);
	int targetY = std::min(std::max(delta.y + deltaRows, 0), std::max(0, maxY));

	if (deltaRows == 0) return true;
	if (targetY == delta.y) return false;
	scrollTo(std::max(delta.x, 0), targetY);
	scheduleSyntaxWarmupIfNeeded();
	updateIndicator();
	drawView();
	return true;
}

bool MRFileEditor::scrollWindowByWheel(int wheel) {
	const int oldDeltaY = delta.y;
	const int cursorColumn = displayedCursorColumn();
	int targetX = delta.x;
	int targetY = delta.y;

	switch (wheel) {
		case mwUp:
			targetY -= 3;
			break;
		case mwDown:
			targetY += 3;
			break;
		case mwLeft:
			targetX -= 3;
			break;
		case mwRight:
			targetX += 3;
			break;
		default:
			return false;
	}

	if (hScrollBar != nullptr) targetX = std::min(std::max(targetX, hScrollBar->minVal), hScrollBar->maxVal);
	else
		targetX = std::max(targetX, 0);
	if (vScrollBar != nullptr) targetY = std::min(std::max(targetY, vScrollBar->minVal), vScrollBar->maxVal);
	else
		targetY = std::max(targetY, 0);
	if (targetX == delta.x && targetY == delta.y) return false;
	scrollTo(targetX, targetY);
	if (targetY != oldDeltaY) {
		const std::size_t targetOffset = lineMoveOffset(mBufferModel.cursor(), targetY - oldDeltaY, cursorColumn);
		moveCursor(targetOffset, false, false, cursorColumn);
	} else {
		scheduleSyntaxWarmupIfNeeded();
		updateIndicator();
		drawView();
	}
	return true;
}

std::size_t MRFileEditor::offsetForGlobalPoint(TPoint where) noexcept {
	return mouseOffset(makeLocal(where));
}

bool MRFileEditor::textPointInView(TPoint where) noexcept {
	const TPoint local = makeLocal(where);
	const TextViewportGeometry viewport = textViewportGeometry();

	return viewport.containsTextPoint(local.x, local.y, visibleTextRows());
}

bool MRFileEditor::lineNumberOffsetForGlobalPoint(TPoint where, std::size_t &offset) noexcept {
	const TPoint local = makeLocal(where);
	const TextViewportGeometry viewport = textViewportGeometry();
	const int textRows = std::max(1, visibleTextRows());

	if (viewport.lineNumberWidth <= 0) return false;
	if (local.x < viewport.lineNumberX || local.x >= viewport.lineNumberX + viewport.lineNumberWidth) return false;
	if (local.y < viewport.topInset || local.y >= viewport.topInset + textRows) return false;
	const std::size_t visibleLine = static_cast<std::size_t>(std::max(0, delta.y + local.y - viewport.topInset));
	const std::size_t documentLine = documentLineForVisibleLine(visibleLine);
	if (documentLine >= std::max<std::size_t>(1, mBufferModel.lineCount())) return false;
	offset = lineStartForIndex(documentLine);
	return true;
}

bool MRFileEditor::debugGutterOffsetForGlobalPoint(TPoint where, std::size_t &offset) noexcept {
	const TPoint local = makeLocal(where);
	const TextViewportGeometry viewport = textViewportGeometry();
	const int textRows = std::max(1, visibleTextRows());

	if (viewport.debugGutterWidth <= 0) return false;
	if (local.x < viewport.debugGutterX || local.x >= viewport.debugGutterX + viewport.debugGutterWidth) return false;
	if (local.y < viewport.topInset || local.y >= viewport.topInset + textRows) return false;
	const std::size_t visibleLine = static_cast<std::size_t>(std::max(0, delta.y + local.y - viewport.topInset));
	const std::size_t documentLine = documentLineForVisibleLine(visibleLine);
	if (documentLine >= std::max<std::size_t>(1, mBufferModel.lineCount())) return false;
	offset = lineStartForIndex(documentLine);
	return true;
}

int MRFileEditor::currentLineNumber() const noexcept {
	return static_cast<int>(displayedCursorLineIndex()) + 1;
}

int MRFileEditor::currentColumnNumber() const noexcept {
	return displayedCursorColumn() + 1;
}

int MRFileEditor::currentViewRow() const noexcept {
	return std::max(1, static_cast<int>(visibleLineForDocumentLine(displayedCursorLineIndex())) - delta.y + 1);
}

int MRFileEditor::currentViewColumn() const noexcept {
	return std::max(1, displayedCursorColumn() - delta.x + 1);
}

int MRFileEditor::visibleViewportRows() const noexcept {
	return std::max(1, visibleTextRows());
}

TRect MRFileEditor::visibleTextViewportBounds() const noexcept {
	const TextViewportGeometry viewport = textViewportGeometry();
	return TRect(viewport.textLeft, viewport.topInset, viewport.textRight, viewport.topInset + std::max(1, visibleTextRows()));
}

bool MRFileEditor::isWordByte(char ch) noexcept {
	unsigned char uch = static_cast<unsigned char>(ch);
	return std::isalnum(uch) != 0 || ch == '_';
}

namespace {
// TVision needs at most four bytes to decode either side of the cursor.
TStringView cursorBytes(const mr::editor::TextDocument &document, std::size_t start, std::size_t end, std::string &joined) {
	const auto first = document.pieceChunk(0);
	if (end <= first.length) return TStringView(first.data + start, end - start);
	joined = document.rangeText({start, end});
	return TStringView(joined.data(), joined.size());
}
} // namespace

std::size_t MRFileEditor::nextCharOffset(std::size_t pos) noexcept {
	const auto &document = mBufferModel.document();
	if (pos >= document.length()) return document.length();
	const std::size_t count = std::min<std::size_t>(4, document.length() - pos);
	std::string joined;
	const TStringView bytes = cursorBytes(document, pos, pos + count, joined);
	if (count > 1 && bytes[0] == '\r' && bytes[1] == '\n') return pos + 2;
	return pos + std::max<std::size_t>(TText::next(bytes), 1);
}

std::size_t MRFileEditor::prevCharOffset(std::size_t pos) noexcept {
	if (pos == 0) return 0;
	const auto &document = mBufferModel.document();
	if (pos > document.length()) return pos - 1;
	const std::size_t count = std::min<std::size_t>(4, pos);
	std::string joined;
	const TStringView bytes = cursorBytes(document, pos - count, pos, joined);
	if (count > 1 && bytes[count - 2] == '\r' && bytes[count - 1] == '\n') return pos - 2;
	return pos - std::max<std::size_t>(TText::prev(bytes, count), 1);
}

std::size_t MRFileEditor::lineMoveOffset(std::size_t pos, int deltaLines, int targetVisualColumn) noexcept {
	const std::size_t clampedPos = std::min(pos, mBufferModel.length());
	const bool virtualFreeCursor = freeCursorMovementEnabled() && clampedPos == mBufferModel.cursor() && (!mBufferModel.hasSelection() || mCursorVisualLine > cachedCursorLineIndex());
	if (targetVisualColumn < 0) targetVisualColumn = charColumn(clampedPos, clampedPos);
	if (!virtualFreeCursor && !mFoldState.hasEffectiveClosedFolds()) {
		std::size_t targetLineStart = mBufferModel.lineStart(clampedPos);

		if (deltaLines < 0) {
			for (int line = 0; line > deltaLines && targetLineStart > 0; --line) {
				const std::size_t previousLineStart = mBufferModel.prevLine(targetLineStart);
				if (previousLineStart >= targetLineStart) break;
				targetLineStart = previousLineStart;
			}
		} else {
			for (int line = 0; line < deltaLines && targetLineStart < mBufferModel.length(); ++line) {
				const std::size_t nextLineStart = mBufferModel.nextLine(targetLineStart);
				if (nextLineStart <= targetLineStart) break;
				targetLineStart = nextLineStart;
			}
		}
		return charPtrOffset(targetLineStart, targetVisualColumn);
	}
	if (!virtualFreeCursor) {
		std::size_t targetLine = clampedPos == mBufferModel.cursor() ? cachedCursorLineIndex() : mBufferModel.lineIndex(clampedPos);
		std::size_t targetLineStart = mBufferModel.lineStart(clampedPos);

		if (deltaLines < 0) {
			for (int line = 0; line > deltaLines && targetLine > 0; --line) {
				const MRFoldSpan *folded = mFoldState.effectiveClosedFoldEndingAt(targetLine - 1);
				if (folded != nullptr) {
					targetLine = folded->startLine;
					targetLineStart = lineStartForIndex(targetLine);
					continue;
				}
				const std::size_t previousLineStart = mBufferModel.prevLine(targetLineStart);
				if (previousLineStart >= targetLineStart) break;
				targetLineStart = previousLineStart;
				--targetLine;
			}
		} else {
			for (int line = 0; line < deltaLines && targetLineStart < mBufferModel.length(); ++line) {
				const MRFoldSpan *folded = mFoldState.effectiveClosedFoldStartingAt(targetLine);
				if (folded != nullptr) {
					targetLine = folded->endLine + 1;
					if (mBufferModel.exactLineCountKnown() && targetLine >= mBufferModel.lineCount()) return mBufferModel.length();
					targetLineStart = lineStartForIndex(targetLine);
					continue;
				}
				const std::size_t nextLineStart = mBufferModel.nextLine(targetLineStart);
				if (nextLineStart <= targetLineStart) break;
				targetLineStart = nextLineStart;
				++targetLine;
			}
		}
		return charPtrOffset(targetLineStart, targetVisualColumn);
	}

	const std::size_t currentDocumentLine = virtualFreeCursor ? std::max(cachedCursorLineIndex(), mCursorVisualLine) : mBufferModel.lineIndex(clampedPos);
	const std::size_t currentVisibleLine = visibleLineForDocumentLine(currentDocumentLine);
	std::size_t targetVisibleLine = currentVisibleLine;
	std::size_t targetDocumentLine = currentDocumentLine;

	if (deltaLines < 0) targetVisibleLine = currentVisibleLine > static_cast<std::size_t>(-deltaLines) ? currentVisibleLine - static_cast<std::size_t>(-deltaLines) : 0;
	else
		targetVisibleLine = currentVisibleLine + static_cast<std::size_t>(deltaLines);
	targetDocumentLine = documentLineForVisibleLine(targetVisibleLine);
	if (virtualFreeCursor) mCursorVisualLine = std::max(cachedCursorLineIndex(), targetDocumentLine);
	if (mBufferModel.exactLineCountKnown() && targetDocumentLine >= mBufferModel.lineCount()) return mBufferModel.length();
	return charPtrOffset(mBufferModel.lineStartByIndex(targetDocumentLine), targetVisualColumn);
}

std::size_t MRFileEditor::tabStopMoveOffset(std::size_t pos, bool forward) noexcept {
	const std::size_t cursor = std::min(pos, mBufferModel.length());
	const std::size_t lineStart = lineStartOffset(cursor);
	const MREditSetupSettings &settings = effectiveEditSetupSettings();
	const int currentColumn = (freeCursorMovementEnabled() && cursor == mBufferModel.cursor() && !mBufferModel.hasSelection() ? displayedCursorColumn() : charColumn(lineStart, cursor)) + 1;
	const int targetColumn = forward ? nextResolvedEditFormatTabStopColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, currentColumn) : prevResolvedEditFormatTabStopColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, currentColumn);

	return charPtrOffset(lineStart, targetColumn - 1);
}

std::size_t MRFileEditor::prevWordOffset(std::size_t pos) noexcept {
	const auto &document = mBufferModel.document();
	std::size_t end = document.length();
	pos = std::min(pos, end);
	std::size_t i = document.pieceCount();
	if (pos < end / 2 && i > 1) {
		end = 0;
		i = 0;
		while (end < pos) end += document.pieceChunk(i++).length;
	}
	bool inWord = false;
	for (; i > 0 && pos > 0; --i) {
		const auto piece = document.pieceChunk(i - 1);
		end -= piece.length;
		if (pos <= end) continue;
		std::size_t local = pos - end;
		while (local > 0) {
			if (isWordByte(piece.data[local - 1])) inWord = true;
			else if (inWord) return end + local;
			--local;
		}
		pos = end;
	}
	return 0;
}

std::size_t MRFileEditor::nextWordOffset(std::size_t pos) noexcept {
	const auto &document = mBufferModel.document();
	if (pos >= document.length()) return document.length();
	std::size_t start = 0;
	bool inGap = false;
	for (std::size_t i = 0; i < document.pieceCount(); ++i) {
		const auto piece = document.pieceChunk(i);
		std::size_t local = pos > start ? pos - start : 0;
		while (local < piece.length) {
			if (!isWordByte(piece.data[local])) inGap = true;
			else if (inGap) return start + local;
			++local;
		}
		start += piece.length;
	}
	return document.length();
}

std::size_t MRFileEditor::charPtrOffset(std::size_t start, int pos) noexcept {
	const std::size_t lineStart = mBufferModel.lineStart(start);
	int visual = 0;
	return scanDocumentLine(lineStart, mBufferModel.length(), std::max(pos, 0), visual);
}

void MRFileEditor::ensureCursorVisible(bool centerCursor) {
	int visualColumn = displayedCursorColumn();
	int line = static_cast<int>(visibleLineForDocumentLine(displayedCursorLineIndex()));
	int targetX = delta.x;
	int targetY = delta.y;
	int viewportWidth = textViewportWidth();
	int textRows = std::max(1, visibleTextRows());

	if (visualColumn < targetX) targetX = visualColumn;
	else if (visualColumn >= targetX + viewportWidth)
		targetX = visualColumn - viewportWidth + 1;
	if (centerCursor) targetY = std::max(0, line - textRows / 2);
	else if (line < targetY)
		targetY = line;
	else if (line >= targetY + textRows)
		targetY = line - textRows + 1;
	if (targetX != delta.x || targetY != delta.y) scrollTo(targetX, targetY);
}

void MRFileEditor::moveCursor(std::size_t target, bool extendSelection, bool centerCursor, int requestedVisualColumn, bool preserveViewport) {
	target = canonicalCursorOffset(std::min(target, mBufferModel.length()));
	if (extendSelection) {
		std::size_t anchor = mBufferModel.hasSelection() ? mBufferModel.selection().anchor : mBufferModel.cursor();
		mSelectionAnchor = anchor;
		mBufferModel.setCursorAndSelection(target, anchor, target);
	} else {
		if (configuredPersistentBlocksSetting() && mBufferModel.hasSelection()) mBufferModel.setCursor(target);
		else
		mBufferModel.setCursorAndSelection(target, target, target);
		mSelectionAnchor = target;
	}
	scheduleLineIndexWarmupIfNeeded();
	if (!freeCursorMovementEnabled() || target != mBufferModel.length()) mCursorVisualLine = cachedCursorLineIndex();
	else
		mCursorVisualLine = std::max(mCursorVisualLine, cachedCursorLineIndex());
	if (freeCursorMovementEnabled() && requestedVisualColumn >= 0 && target == mBufferModel.length())
		mCursorVisualColumn = requestedVisualColumn;
	else if (freeCursorMovementEnabled() && requestedVisualColumn >= 0)
		mCursorVisualColumn = std::max(actualCursorVisualColumn(target), requestedVisualColumn);
	else
		mCursorVisualColumn = actualCursorVisualColumn(target);
	if (!preserveViewport) {
		if (useApproximateLargeFileMetrics()) updateMetrics();
		ensureCursorVisible(centerCursor);
	}
	scheduleSyntaxWarmupIfNeeded();
	updateIndicator();
	drawView();
}

std::size_t MRFileEditor::mouseOffset(TPoint local, int *visualColumnOut) noexcept {
	TextViewportGeometry viewport = textViewportGeometry();
	const int textRows = std::max(1, visibleTextRows());
	int clampedY = std::max(0, std::min(local.y - viewport.topInset, textRows - 1));
	int row = clampedY + delta.y;
	int column = viewport.textColumnFromLocalX(local.x);
	std::size_t start = mBufferModel.lineStartByIndex(documentLineForVisibleLine(static_cast<std::size_t>(std::max(row, 0))));
	if (visualColumnOut != nullptr) *visualColumnOut = column;
	return canonicalCursorOffset(charPtrOffset(start, column));
}

std::size_t MRFileEditor::canonicalCursorOffset(std::size_t pos) const noexcept {
	pos = std::min(pos, mBufferModel.length());
	if (pos > 0 && pos < mBufferModel.length() && mBufferModel.charAt(pos) == '\n' && mBufferModel.charAt(pos - 1) == '\r') return pos - 1;
	return pos;
}
