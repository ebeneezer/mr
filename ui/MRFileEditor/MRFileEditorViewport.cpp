#include "MRFileEditor.hpp"
#include "../MREditWindow.hpp"

#include <cctype>
#include <charconv>
#include <chrono>
#include <cstring>
#include <ctime>
#include <future>
#include <limits>
#include <optional>
#include <sstream>
#include <thread>

namespace {
unsigned char fileCompareGutterPaletteSlot(unsigned char lineKind) noexcept {
	switch (lineKind) {
		case mrfclkEqual:
			return kMrPaletteFileCompareGutterEqual;
		case mrfclkMissing:
			return kMrPaletteFileCompareGutterMissing;
		case mrfclkInsert:
			return kMrPaletteFileCompareGutterInsert;
		case mrfclkOffset:
			return kMrPaletteFileCompareGutterOffset;
		default:
			return 0;
	}
}

char fileCompareGutterGlyph(unsigned char lineKind) noexcept {
	switch (lineKind) {
		case mrfclkEqual:
			return '=';
		case mrfclkMissing:
			return '-';
		case mrfclkInsert:
			return '+';
		case mrfclkOffset:
			return '.';
		default:
			return ' ';
	}
}

bool fileCompareGuttersContain(const std::string &gutters, char marker) noexcept {
	for (char ch : gutters)
		if (static_cast<char>(std::toupper(static_cast<unsigned char>(ch))) == marker) return true;
	return false;
}

} // namespace

unsigned char MRFileEditor::fileCompareLineKindAt(std::size_t lineIndex) const noexcept {
	if (mFileCompareGuttersConfigured && mFileCompareLineKinds->empty()) return mrfclkEqual;
	if (lineIndex >= mFileCompareLineKinds->size()) return mrfclkNone;
	return (*mFileCompareLineKinds)[lineIndex];
}

MRFileEditor::TextViewportGeometry MRFileEditor::textViewportGeometryFor(const MREditSetupSettings &settings) const noexcept {
	MRTextViewportLayout::Inputs inputs;
	MRFileEditor *self = const_cast<MRFileEditor *>(this);
	const bool approximateLargeFileMetrics = useApproximateLargeFileMetrics();
	const bool foldingEnabled = foldingPipelineEnabled();
	MREditSetupSettings viewportSettings = settings;
	inputs.viewWidth = size.x;
	inputs.visibleRows = visibleTextRows();
	inputs.deltaX = delta.x;
	inputs.deltaY = delta.y;
	inputs.debugGutterEnabled = mDebuggerGutterVisible || mDebuggerInstructionLineValid || !mDebuggerBreakpointLines.empty() || !mDebuggerBreakpointInactiveLines.empty() || !mDebuggerBreakpointUnboundLines.empty();
	inputs.debugGutterPosition = "LEADING";
	if (foldingEnabled && settings.codeFolding) self->ensureVisibleFoldSpans(static_cast<std::size_t>(std::max(delta.y, 0)), inputs.visibleRows, mBufferModel.language());
	inputs.codeFoldingColumns = foldingEnabled && settings.codeFolding ? self->visibleFoldGutterColumns() : 1;
	inputs.exactLineCountKnown = !approximateLargeFileMetrics && mBufferModel.exactLineCountKnown();
	inputs.exactLineCount = inputs.exactLineCountKnown ? mBufferModel.lineCount() : 0;
	inputs.estimatedLineCount = mBufferModel.estimatedLineCount();
	if (!inputs.exactLineCountKnown) inputs.estimatedLineCount = std::max(inputs.estimatedLineCount, mLineNumberGutterLineCount);
	if (mFileCompareGuttersConfigured) {
		const bool lineNumbersLeading = fileCompareGuttersContain(mFileCompareLeftGutters, 'L');
		const bool lineNumbersTrailing = fileCompareGuttersContain(mFileCompareRightGutters, 'L');
		const bool codeFoldingLeading = fileCompareGuttersContain(mFileCompareLeftGutters, 'C');
		const bool codeFoldingTrailing = fileCompareGuttersContain(mFileCompareRightGutters, 'C');
		const bool miniMapLeading = fileCompareGuttersContain(mFileCompareLeftGutters, 'M');
		const bool miniMapTrailing = fileCompareGuttersContain(mFileCompareRightGutters, 'M');

		viewportSettings.showLineNumbers = lineNumbersLeading || lineNumbersTrailing;
		viewportSettings.lineNumbersPosition = lineNumbersLeading ? "LEADING" : (lineNumbersTrailing ? "TRAILING" : "OFF");
		viewportSettings.codeFolding = codeFoldingLeading || codeFoldingTrailing;
		viewportSettings.codeFoldingPosition = codeFoldingLeading ? "LEADING" : (codeFoldingTrailing ? "TRAILING" : "OFF");
		viewportSettings.miniMapPosition = miniMapLeading ? "LEADING" : (miniMapTrailing ? "TRAILING" : "OFF");
		inputs.gutterSidesConfigured = true;
		inputs.leadingGutters = mFileCompareLeftGutters;
		inputs.trailingGutters = mFileCompareRightGutters;
		inputs.fileCompareGutterEnabled = mFileCompareGutterVisible && (fileCompareGuttersContain(mFileCompareLeftGutters, 'D') || fileCompareGuttersContain(mFileCompareRightGutters, 'D')) && !mFileCompareLineKinds->empty();
	}
	if (mCommunicationViewerMode) {
		viewportSettings.showLineNumbers = mCommunicationViewerLineNumbers;
		viewportSettings.lineNumbersPosition = mCommunicationViewerLineNumbers ? "LEADING" : "OFF";
		viewportSettings.codeFolding = false;
		viewportSettings.codeFoldingPosition = "OFF";
		viewportSettings.miniMapPosition = "OFF";
	}
	if (mMiniMapSuppressed) viewportSettings.miniMapPosition = "OFF";
	if (!foldingEnabled) {
		viewportSettings.codeFolding = false;
		viewportSettings.codeFoldingPosition = "OFF";
	}
	TextViewportGeometry viewport = MRTextViewportLayout::geometryFor(viewportSettings, inputs);
	if (inputs.exactLineCountKnown) mLineNumberGutterLineCount = inputs.exactLineCount;
	return viewport;
}

MRFileEditor::TextViewportGeometry MRFileEditor::textViewportGeometry() const noexcept {
	return textViewportGeometryFor(effectiveEditSetupSettings());
}

bool MRFileEditor::shouldShowEditorCursor(long long x, long long y, const TextViewportGeometry &viewport) const noexcept {
	return MRTextViewportLayout::shouldShowCursor(viewport, x, y, visibleTextRows(), (state & sfActive) != 0, (state & sfSelected) != 0);
}

bool MRFileEditor::shouldShowEditorCursor(long long x, long long y) const noexcept {
	TextViewportGeometry viewport = textViewportGeometry();
	return shouldShowEditorCursor(x, y, viewport);
}

TColorAttr MRFileEditor::editorTextFillColor() noexcept {
	TColorAttr configured;

	if (mFileCompareGuttersConfigured && configuredColorSlotOverride(kMrPaletteFileCompareTextEqual, configured)) return configured;
	return static_cast<TColorAttr>(getColor(0x0201));
}

int MRFileEditor::textColumnFromLocalX(int localX) const noexcept {
	return textViewportGeometry().textColumnFromLocalX(localX);
}

int MRFileEditor::textViewportWidth() const {
	return textViewportGeometry().width;
}

void MRFileEditor::invalidateFoldCache(bool preserveVisibleProjection) noexcept {
	mFoldOutlineInputCache.reset();
	mFoldState.clearVisibleState(preserveVisibleProjection);
}

int MRFileEditor::visibleFoldGutterColumns() const noexcept {
	return mFoldState.visibleGutterColumns();
}

std::size_t MRFileEditor::documentLineForVisibleLine(std::size_t visibleLine) const noexcept {
	const std::size_t totalLines = mBufferModel.exactLineCountKnown() ? std::max<std::size_t>(1, mBufferModel.lineCount()) : std::max<std::size_t>(1, mBufferModel.estimatedLineCount());
	return mFoldState.documentLineForVisibleLine(visibleLine, totalLines);
}

std::size_t MRFileEditor::visibleLineForDocumentLine(std::size_t documentLine) const noexcept {
	return mFoldState.visibleLineForDocumentLine(documentLine);
}

std::size_t MRFileEditor::foldedVisibleLineCount() const noexcept {
	std::size_t total = mBufferModel.exactLineCountKnown() ? std::max<std::size_t>(1, mBufferModel.lineCount()) : std::max<std::size_t>(1, mBufferModel.estimatedLineCount());
	return mFoldState.foldedLineCount(total);
}

bool MRFileEditor::toggleFoldAtLine(std::size_t lineIndex) {
	std::vector<MRFoldSpan> &visibleFoldSpans = mFoldState.visibleState().spans;
	std::map<std::size_t, MRFoldSpan> &closedFoldSpans = mFoldState.closedFoldSpans();
	for (const MRFoldSpan &span : visibleFoldSpans) {
		if (span.startLine != lineIndex) continue;
		const bool closing = span.open;
		if (mFoldState.documentFoldLevelContains(lineIndex)) {
			const bool projectionCloses = mFoldState.documentFoldLevelCloses(lineIndex);
			if (!closing) closedFoldSpans.erase(lineIndex);
			if (closing != projectionCloses) static_cast<void>(mFoldState.toggleDocumentFoldLevelSpan(lineIndex));
		} else if (closing)
			closedFoldSpans[lineIndex] = MRFoldSpan(span.startLine, span.endLine, span.level, span.sourceKind, false, span.siblingContinuation);
		else
			closedFoldSpans.erase(lineIndex);
		mFoldState.rebuildEffectiveClosedFolds();
		mFoldState.refreshVisibleFoldOpenStates();
		if (closing) {
			const std::size_t cursorLine = mBufferModel.lineIndex(mBufferModel.cursor());
			if (cursorLine > span.startLine && cursorLine <= span.endLine) moveCursor(mBufferModel.lineStartByIndex(span.startLine), false, false);
		}
		static_cast<void>(cancelViewportFoldWarmup());
		invalidateFoldCache(true);
		return true;
	}
	return false;
}

bool MRFileEditor::foldingGutterHit(TPoint local, std::size_t *lineIndexOut) const noexcept {
	const TextViewportGeometry viewport = textViewportGeometry();
	const int textRows = std::max(1, visibleTextRows());

	if (viewport.codeFoldingWidth <= 0) return false;
	if (local.x < viewport.codeFoldingX || local.x >= viewport.codeFoldingX + viewport.codeFoldingWidth) return false;
	if (local.y < viewport.topInset || local.y >= viewport.topInset + textRows) return false;
	if (lineIndexOut != nullptr) *lineIndexOut = documentLineForVisibleLine(static_cast<std::size_t>(std::max(0, delta.y + local.y - viewport.topInset)));
	return true;
}

void MRFileEditor::ensureVisibleFoldSpans(std::size_t topLine, int rowCount, MRSyntaxLanguage language) {
	if (!foldingPipelineEnabled()) {
		static_cast<void>(cancelFoldWarmup());
		invalidateFoldCache();
		return;
	}
	const std::size_t docId = mBufferModel.documentId();
	const std::size_t version = mBufferModel.version();
	const bool approximateLargeFileMetrics = useApproximateLargeFileMetrics();
	MRFoldingDerivedState::VisibleState &visibleState = mFoldState.visibleState();

	if (rowCount <= 0) {
		static_cast<void>(cancelViewportFoldWarmup());
		invalidateFoldCache();
		return;
	}

	const bool exactLineCountKnown = !approximateLargeFileMetrics && mBufferModel.exactLineCountKnown();
	const std::size_t exactLineCount = exactLineCountKnown ? std::max<std::size_t>(1, mBufferModel.lineCount()) : 0;
	const std::size_t visibleTopLine = topLine;
	topLine = documentLineForVisibleLine(visibleTopLine);
	if (exactLineCountKnown && topLine >= exactLineCount) topLine = exactLineCount - 1;
	std::size_t requestBottomLine = documentLineForVisibleLine(visibleTopLine + static_cast<std::size_t>(std::max(0, rowCount))) + 1;
	if (exactLineCountKnown && requestBottomLine > exactLineCount) requestBottomLine = exactLineCount;
	std::size_t foldRequestBottomLine = requestBottomLine;
	if (mFoldState.documentFoldLevelActive()) {
		const std::size_t localLineBudget = static_cast<std::size_t>(std::max(rowCount * 8, 2048));
		const std::size_t localBottomLine = topLine > std::numeric_limits<std::size_t>::max() - localLineBudget ? std::numeric_limits<std::size_t>::max() : topLine + localLineBudget;
		foldRequestBottomLine = std::min(foldRequestBottomLine, localBottomLine);
		if (mFoldLevelOperationState.generation != 0 && mFoldLevelOperationState.documentId == docId && mFoldLevelOperationState.version == version &&
		    mFoldLevelOperationState.language == language && foldRequestBottomLine > mFoldLevelOperationState.projectionTargetBottomLine) {
			mFoldLevelOperationState.projectionTargetBottomLine = foldRequestBottomLine;
			scheduleDocumentFoldLevelProjection();
		}
	}
	auto updateVisibleFoldGutterColumnsForViewport = [&]() noexcept {
		int maxDisplayLevel = -1;
		const std::size_t visibleBottomLine = visibleTopLine + static_cast<std::size_t>(std::max(0, rowCount));

		for (std::size_t visibleLine = visibleTopLine; visibleLine < visibleBottomLine; ++visibleLine) {
			const std::size_t documentLine = documentLineForVisibleLine(visibleLine);
			for (const MRFoldSpan &span : visibleState.spans) {
				if (documentLine < span.startLine || documentLine > span.endLine) continue;
				bool glyphVisible = false;
				if (!span.open) glyphVisible = span.startLine == documentLine;
				else if (documentLine == span.startLine || documentLine == span.endLine || (documentLine > span.startLine && documentLine < span.endLine)) glyphVisible = true;
				if (!glyphVisible) continue;
				maxDisplayLevel = std::max(maxDisplayLevel, static_cast<int>(span.level));
			}
			for (const MRFoldGutterBranch &branch : visibleState.branches)
				if (branch.line == documentLine) maxDisplayLevel = std::max(maxDisplayLevel, static_cast<int>(branch.level));
		}
		visibleState.gutterColumns = std::max(1, maxDisplayLevel + 1);
		visibleState.displayLevels.clear();
		visibleState.displayLevels.reserve(static_cast<std::size_t>(visibleState.gutterColumns));
		for (int level = 0; level < visibleState.gutterColumns; ++level)
			visibleState.displayLevels.push_back(static_cast<unsigned short>(level));
	};
	if (visibleState.documentId == docId && visibleState.version == version && visibleState.language == language && topLine >= visibleState.topLine &&
	    foldRequestBottomLine <= visibleState.bottomLine) {
		mFoldCanonicalContextState.requestValid = false;
		if (mFoldWarmupState.generation != 0 && mFoldWarmupState.documentId == docId && mFoldWarmupState.version == version && mFoldWarmupState.language == language) {
			if (topLine < mFoldWarmupState.visibleTopLine || foldRequestBottomLine > mFoldWarmupState.visibleBottomLine) {
				mFoldWarmupState.visibleTopLine = topLine;
				mFoldWarmupState.visibleBottomLine = foldRequestBottomLine;
			}
		}
		updateVisibleFoldGutterColumnsForViewport();
		return;
	}

	const int safeRowCount = std::max(1, rowCount);
	static constexpr std::size_t kCompleteLatexFoldLineBudget = 20000;
	std::size_t viewportMargin = approximateLargeFileMetrics ? static_cast<std::size_t>(std::max(safeRowCount * 2, 64)) : static_cast<std::size_t>(std::max(safeRowCount * 2, 32));
	if (language == MRSyntaxLanguage::Xml) viewportMargin = std::max<std::size_t>(viewportMargin, 512);
	std::size_t scanTopLine = topLine > viewportMargin ? topLine - viewportMargin : 0;
	std::size_t scanBottomLine = foldRequestBottomLine + viewportMargin;
	if (exactLineCountKnown && scanBottomLine > exactLineCount) scanBottomLine = exactLineCount;
	if (language == MRSyntaxLanguage::Latex && exactLineCountKnown && exactLineCount <= kCompleteLatexFoldLineBudget) {
		scanTopLine = 0;
		scanBottomLine = exactLineCount;
	}
	scheduleFoldWarmupIfNeeded(scanTopLine, scanBottomLine, topLine, foldRequestBottomLine, language);
	if (visibleState.documentId == docId && visibleState.version == version && visibleState.language == language) updateVisibleFoldGutterColumnsForViewport();
}

std::string MRFileEditor::normalizedFormatRulerLine(const MREditSetupSettings &settings, int *leftMarginOut, int *rightMarginOut) const {
	const MRTextFormatting::NormalizedFormatLine normalized = MRTextFormatting::normalizedFormatLine(settings);
	if (leftMarginOut != nullptr) *leftMarginOut = normalized.leftMargin;
	if (rightMarginOut != nullptr) *rightMarginOut = normalized.rightMargin;
	return normalized.line;
}

const char *MRFileEditor::lineIndexWarmupTaskLabel() noexcept {
	return "line-index-warmup";
}

const char *MRFileEditor::syntaxWarmupTaskLabel() noexcept {
	return "syntax-warmup";
}

const char *MRFileEditor::foldWarmupTaskLabel() noexcept {
	return "fold-warmup";
}

bool MRFileEditor::lineIntersectsDirtyRanges(std::size_t lineStart, std::size_t lineEnd) const noexcept {
	if (lineEnd <= lineStart || mDirtyRanges.empty()) return false;
	for (const MRTextBufferModel::Range &range : mDirtyRanges) {
		if (range.end <= lineStart) continue;
		if (range.start >= lineEnd) break;
		return true;
	}
	return false;
}

bool MRFileEditor::debuggerBreakpointLineAt(std::size_t lineIndex, bool *asserted) const noexcept {
	const auto marker = std::lower_bound(mDebuggerBreakpointLines.begin(), mDebuggerBreakpointLines.end(), lineIndex,
	                                     [](const DebuggerBreakpointLineMarker &item, std::size_t value) { return item.lineIndex < value; });
	const bool found = marker != mDebuggerBreakpointLines.end() && marker->lineIndex == lineIndex;
	if (asserted != nullptr) *asserted = found && marker->asserted;
	return found;
}

bool MRFileEditor::debuggerBreakpointInactiveLineAt(std::size_t lineIndex) const noexcept {
	const auto marker = std::lower_bound(mDebuggerBreakpointInactiveLines.begin(), mDebuggerBreakpointInactiveLines.end(), lineIndex,
	                                     [](const DebuggerBreakpointLineMarker &item, std::size_t value) { return item.lineIndex < value; });
	return marker != mDebuggerBreakpointInactiveLines.end() && marker->lineIndex == lineIndex;
}

bool MRFileEditor::debuggerBreakpointUnboundLineAt(std::size_t lineIndex) const noexcept {
	const auto marker = std::lower_bound(mDebuggerBreakpointUnboundLines.begin(), mDebuggerBreakpointUnboundLines.end(), lineIndex,
	                                     [](const DebuggerBreakpointLineMarker &item, std::size_t value) { return item.lineIndex < value; });
	return marker != mDebuggerBreakpointUnboundLines.end() && marker->lineIndex == lineIndex;
}

bool MRFileEditor::ratioCellActive(int numerator, int denominator, int cellIndex, int cellCount) noexcept {
	if (numerator <= 0 || denominator <= 0 || cellCount <= 0) return false;
	if (numerator >= denominator) return true;
	long long lhs = static_cast<long long>(numerator) * static_cast<long long>(cellCount);
	long long rhs = static_cast<long long>(cellIndex + 1) * static_cast<long long>(denominator);
	return lhs >= rhs;
}

bool MRFileEditor::nextDisplayChar(TStringView text, std::size_t &index, std::size_t &width, int visualColumn, const MREditSetupSettings &settings) noexcept {
	if (index >= text.size()) return false;
	if (text[index] == '\t') {
		++index;
		width = static_cast<std::size_t>(tabDisplayWidth(settings, visualColumn));
		return true;
	}
	return TText::next(text, index, width);
}

namespace {
std::size_t asciiRunEnd(TStringView text, std::size_t index, std::size_t end) noexcept {
	// Stop at a high bit or a byte below 14 (includes tab, LF and CR).
	// The scalar tail distinguishes the other control bytes.
	constexpr std::uint64_t lowBits = 0x0101010101010101ULL;
	constexpr std::uint64_t highBits = 0x8080808080808080ULL;
	while (end - index >= sizeof(std::uint64_t)) {
		std::uint64_t bytes;
		std::memcpy(&bytes, text.data() + index, sizeof(bytes));
		if (((bytes | (bytes - 14 * lowBits)) & highBits) != 0) break;
		index += sizeof(bytes);
	}
	while (index < end) {
		const unsigned char ch = text[index];
		if (ch >= 128 || ch == '\t' || ch == '\r' || ch == '\n') break;
		++index;
	}
	return index;
}
} // namespace

std::size_t MRFileEditor::scanLinePrefix(TStringView text, std::size_t byteLimit, int columnLimit, int &visual, std::size_t nextPiece) const noexcept {
	std::size_t index = 0;
	const std::size_t end = std::min(byteLimit, text.size());
	const MREditSetupSettings &settings = effectiveEditSetupSettings();
	while (index < end) {
		const std::size_t available = std::min(end - index, static_cast<std::size_t>(columnLimit - visual));
		const std::size_t next = asciiRunEnd(text, index, index + available);
		visual += static_cast<int>(next - index);
		index = next;
		if (index == end || text[index] == '\r' || text[index] == '\n') break;

		// Zero-width marks still belong to the preceding column at the limit.
		std::size_t after = index;
		std::size_t width = 0;
		if (nextPiece && text.size() - index < 4 && static_cast<unsigned char>(text[index]) >= 0xC2) {
			// Only the final three bytes can start a split UTF-8 character.
			char bytes[4];
			std::size_t count = text.size() - index;
			std::memcpy(bytes, text.data() + index, count);
			const auto &document = mBufferModel.document();
			for (std::size_t i = nextPiece; count < sizeof(bytes) && i < document.pieceCount(); ++i) {
				const auto piece = document.pieceChunk(i);
				const std::size_t take = std::min(sizeof(bytes) - count, piece.length);
				if (take) std::memcpy(bytes + count, piece.data, take);
				count += take;
			}
			std::size_t step = 0;
			if (!TText::next(TStringView(bytes, count), step, width)) break;
			after += step;
		} else if (!nextDisplayChar(text, after, width, visual, settings)) break;
		if (after > byteLimit || width > static_cast<std::size_t>(columnLimit - visual)) break;
		visual += static_cast<int>(width);
		index = after;
	}
	return index;
}

int MRFileEditor::displayWidthForText(TStringView text, const MREditSetupSettings &settings) noexcept {
	std::size_t index = 0;
	int visual = 0;

	while (index < text.size()) {
		const std::size_t start = index;
		index = asciiRunEnd(text, index, text.size());
		visual += static_cast<int>(index - start);
		if (index == text.size()) break;
		std::size_t next = index;
		std::size_t width = 0;
		if (!nextDisplayChar(text, next, width, visual, settings)) break;
		visual += static_cast<int>(width);
		index = next;
	}
	return visual;
}

void MRFileEditor::writeChunk(std::ofstream &out, const char *data, std::size_t length) {
	while (length > 0) {
		std::size_t part = std::min<std::size_t>(length, static_cast<std::size_t>(INT_MAX));
		out.write(data, static_cast<std::streamsize>(part));
		data += part;
		length -= part;
	}
}

bool MRFileEditor::pathIsRegularFile(const char *path) noexcept {
	struct stat st;
	if (path == nullptr || *path == '\0') return false;
	return ::stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool MRFileEditor::samePath(const char *lhs, const char *rhs) noexcept {
	struct stat lhsStat;
	struct stat rhsStat;
	char lhsExpanded[MAXPATH];
	char rhsExpanded[MAXPATH];
	std::size_t i = 0;

	if (lhs == nullptr || rhs == nullptr) return false;
	if (::stat(lhs, &lhsStat) == 0 && ::stat(rhs, &rhsStat) == 0) return lhsStat.st_dev == rhsStat.st_dev && lhsStat.st_ino == rhsStat.st_ino;

	strnzcpy(lhsExpanded, lhs, sizeof(lhsExpanded));
	strnzcpy(rhsExpanded, rhs, sizeof(rhsExpanded));
	fexpand(lhsExpanded);
	fexpand(rhsExpanded);
	for (i = 0; lhsExpanded[i] != EOS; ++i)
		if (lhsExpanded[i] == '\\') lhsExpanded[i] = '/';
	for (i = 0; rhsExpanded[i] != EOS; ++i)
		if (rhsExpanded[i] == '\\') rhsExpanded[i] = '/';
	return std::strcmp(lhsExpanded, rhsExpanded) == 0;
}

bool MRFileEditor::confirmOverwriteForSaveAs(const char *targetPath) const {
	if (!pathIsRegularFile(targetPath)) return true;
	return mr::dialogs::showUnsavedChangesDialog("Overwrite", "Target file exists. Overwrite?", targetPath) == mr::dialogs::UnsavedChangesChoice::Save;
}

std::size_t MRFileEditor::lineStartForIndex(std::size_t index) const noexcept {
	const std::size_t cursorLine = cachedCursorLineIndex();
	std::size_t lineStart = mBufferModel.lineStart(mBufferModel.cursor());
	const std::size_t distance = index > cursorLine ? index - cursorLine : cursorLine - index;
	static constexpr std::size_t kLocalLineWalkLimit = 1024;

	if (distance <= kLocalLineWalkLimit) {
		if (index < cursorLine) {
			for (std::size_t line = cursorLine; line > index; --line)
				lineStart = mBufferModel.prevLine(lineStart);
			if (lineStart < mBufferModel.length()) return lineStart;
		} else {
			std::size_t line = cursorLine;
			for (; line < index && lineStart < mBufferModel.length(); ++line)
				lineStart = mBufferModel.nextLine(lineStart);
			if (line == index) return lineStart;
			if (!mBufferModel.exactLineCountKnown()) return lineStart;
		}
	}
	if (mBufferModel.exactLineCountKnown()) return mBufferModel.lineStartByIndex(index);

	const std::size_t estimatedLines = std::max<std::size_t>(1, mBufferModel.estimatedLineCount());
	const long double ratio = static_cast<long double>(std::min(index, estimatedLines - 1)) / static_cast<long double>(estimatedLines);
	const std::size_t estimatedOffset = static_cast<std::size_t>(ratio * static_cast<long double>(mBufferModel.length()));
	return mBufferModel.lineStart(estimatedOffset);
}

bool MRFileEditor::useApproximateLargeFileMetrics() const noexcept {
	const MRTextBufferModel::Document &document = mBufferModel.document();
	return document.length() >= static_cast<std::size_t>(8) * 1024 * 1024;
}

int MRFileEditor::dynamicLargeFileLineLimit() const noexcept {
	const std::size_t estimated = mBufferModel.estimatedLineCount();
	const std::size_t currentLine = visibleLineForDocumentLine(displayedCursorLineIndex());
	const int textRows = std::max(1, visibleTextRows());
	const std::size_t minimum = static_cast<std::size_t>(textRows);
	const std::size_t margin = static_cast<std::size_t>(std::max(textRows * 4, 256));
	std::size_t limitValue = std::max<std::size_t>(estimated, currentLine + margin);
	limitValue = std::max<std::size_t>(limitValue, minimum);
	return static_cast<int>(std::min<std::size_t>(limitValue, static_cast<std::size_t>(INT_MAX)));
}

int MRFileEditor::dynamicLargeFileWidthLimit() const {
	const int viewportWidth = textViewportWidth();
	return std::max(std::max(viewportWidth, 256), std::max(delta.x + viewportWidth + 64, displayedCursorColumn() + 64));
}
void MRFileEditor::drawFormatRulerOverlay(const DrawColors &colors, const TextViewportGeometry &viewport, const MREditSetupSettings &settings) {
	TDrawBuffer buffer;
	TColorAttr configured;
	TColorAttr normal = static_cast<TColorAttr>(getColor(0x0606));
	TColorAttr accent = static_cast<TColorAttr>(getColor(0x0404));
	const std::string normalized = normalizedFormatRulerLine(settings);
	const std::size_t cursorLineIndex = cachedCursorLineIndex();

	if (mFileCompareGuttersConfigured && colors.lookup(kMrPaletteFileCompareFormatRuler, configured)) {
		normal = configured;
		accent = normal;
	} else if (colors.lookup(kMrPaletteFormatRuler, configured))
		normal = configured;
	buffer.moveChar(0, ' ', normal, size.x);
	for (int x = 0; x < viewport.width; ++x) {
		const int column = viewport.deltaX + x + 1;
		const char ch = column >= 1 && column <= static_cast<int>(normalized.size()) ? normalized[static_cast<std::size_t>(column - 1)] : ' ';
		const bool atCursor = static_cast<int>(cursorLineIndex) == delta.y && displayedCursorColumn() == viewport.deltaX + x;
		buffer.moveChar(static_cast<ushort>(viewport.textLeft + x), ch, atCursor ? accent : normal, 1);
	}
	writeBuf(0, 0, size.x, 1, buffer);
}

bool MRFileEditor::editFormatRulerAtLocalPoint(TPoint local, ushort modifiers) {
	MREditSetupSettings settings = effectiveEditSetupSettings();
	const TextViewportGeometry viewport = textViewportGeometryFor(settings);
	if (!settings.formatRuler || local.y != 0 || !viewport.containsTextX(local.x)) return false;
	const int column = viewport.textColumnFromLocalX(local.x) + 1;
	const std::string normalized = normalizedFormatRulerLine(settings);
	const char current = column >= 1 && column <= static_cast<int>(normalized.size()) ? normalized[static_cast<std::size_t>(column - 1)] : '.';
	char symbol = current == '|' ? '.' : '|';
	std::string updated;
	int leftMargin = settings.leftMargin;
	int rightMargin = settings.rightMargin;
	if ((modifiers & kbShift) != 0) symbol = 'L';
	else if ((modifiers & kbCtrlShift) != 0)
		symbol = 'R';
	else if ((modifiers & kbAltShift) != 0)
		symbol = '.';
	else if (column <= leftMargin)
		symbol = 'L';
	else if (column >= rightMargin)
		symbol = 'R';
	if (!editFormatLineAtColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, column, symbol, updated, &leftMargin, &rightMargin, nullptr)) return true;
	settings.formatLine = updated;
	settings.leftMargin = leftMargin;
	settings.rightMargin = rightMargin;
	if (!persistVisibleEditSetupSettings(settings, "Format ruler update failed: ")) return true;
	refreshConfiguredVisualSettings();
	return true;
}

bool MRFileEditor::dragFormatRulerAtLocalPoint(TEvent &event, TPoint local) {
	const MREditSetupSettings initialSettings = effectiveEditSetupSettings();
	const TextViewportGeometry viewport = textViewportGeometryFor(initialSettings);
	const ushort modifiers = event.mouse.controlKeyState;
	const int startColumn = viewport.textColumnFromLocalX(local.x) + 1;
	bool dragged = false;

	if (!initialSettings.formatRuler || local.y != 0 || !viewport.containsTextX(local.x)) return false;
	while (mouseEvent(event, evMouseMove | evMouseAuto | evMouseUp)) {
		TPoint currentLocal = makeLocal(event.mouse.where);
		MREditSetupSettings preview = initialSettings;
		std::string translated;
		int leftMargin = initialSettings.leftMargin;
		int rightMargin = initialSettings.rightMargin;
		const int currentColumn = viewport.textColumnFromLocalX(currentLocal.x) + 1;
		const int delta = currentColumn - startColumn;

		if (event.what == evMouseUp) break;
		if (delta == 0) continue;
		dragged = true;
		if (!translateEditFormatLine(initialSettings.formatLine, initialSettings.tabSize, initialSettings.leftMargin, initialSettings.rightMargin, delta, translated, &leftMargin, &rightMargin, nullptr)) continue;
		preview.formatLine = translated;
		preview.leftMargin = leftMargin;
		preview.rightMargin = rightMargin;
		if (!previewVisibleEditSetupSettings(preview, "Format ruler drag failed: ")) return true;
	}
	if (!dragged) return editFormatRulerAtLocalPoint(local, modifiers);
	static_cast<void>(finalizeVisibleEditSetupPreview(initialSettings, "Format ruler drag failed: "));
	return true;
}

void MRFileEditor::draw() {
	MREditWindow *window = dynamic_cast<MREditWindow *>(owner);
	if (window != nullptr && window->isMinimized()) {
		syncScrollBarsToState();
		return;
	}
	if (!mFileCompareLineKinds->empty()) hideCursor();
	syncScrollBarsToState();
	MREditSetupSettings editSettings = effectiveEditSetupSettings();
	const bool foldingEnabled = foldingPipelineEnabled();
	const bool miniMapEnabled = miniMapPipelineEnabled();
	std::size_t totalLines = 1;
	TextViewportGeometry viewport = textViewportGeometryFor(editSettings);
	bool showLineNumbers = viewport.lineNumberWidth > 0;
	bool drawCodeFolding = foldingEnabled && viewport.codeFoldingWidth > 0;
	bool drawLeadingDiffGutter = viewport.fileCompareLeadingGutterWidth > 0;
	bool drawTrailingDiffGutter = viewport.fileCompareTrailingGutterWidth > 0;
	bool zeroFillLineNumbers = showLineNumbers && editSettings.lineNumZeroFill;
	int textWidth = viewport.width;
	MRTextBufferModel::Range selection = mBufferModel.selection().range().normalized();
	const bool syntaxEnabled = syntaxPipelineEnabled();
	const MRSyntaxLineResult emptySyntax;
	const DrawColors colors;
	const bool drawLeadingMiniMap = miniMapEnabled && viewport.miniMapBodyWidth > 0 && viewport.miniMapLeadingInfoX >= 0;
	const bool drawTrailingMiniMap = miniMapEnabled && viewport.miniMapBodyWidth > 0 && viewport.miniMapTrailingInfoX >= 0;
	const bool drawMiniMap = drawLeadingMiniMap || drawTrailingMiniMap;
	const MRMiniMapRenderer::Palette miniMapPalette = drawMiniMap ? resolveMiniMapPalette(colors) : MRMiniMapRenderer::Palette();
	const bool miniMapUseBraille = drawMiniMap && MRMiniMapRenderer::useBrailleRenderer();
	const std::string viewportMarkerGlyph = drawMiniMap ? MRMiniMapRenderer::normalizedViewportMarkerGlyph(editSettings.miniMapMarkerGlyph) : std::string();
	const bool foldedView = foldingEnabled && mFoldState.hasEffectiveClosedFolds();
	const int textRows = std::max(0, visibleTextRows());
	const int miniMapRows = textRows;
	const TColorAttr editorTextFill = editorTextFillColor();
	const bool exactLineCountKnown = mBufferModel.exactLineCountKnown();
	const std::size_t exactLineCount = exactLineCountKnown ? std::max<std::size_t>(1, mBufferModel.lineCount()) : 0;
	if (exactLineCountKnown) totalLines = foldedView ? foldedVisibleLineCount() : exactLineCount;
	else
		totalLines = std::max<std::size_t>(1, std::max<std::size_t>(mBufferModel.estimatedLineCount(), static_cast<std::size_t>(std::max(delta.y, 0)) + static_cast<std::size_t>(std::max(miniMapRows, 1))));
	if (!foldedView) {
		totalLines = std::max(totalLines, displayedCursorLineIndex() + 1);
		if (mBlockOverlayActive && mBlockOverlayMode == 2 && mBlockOverlayLineRangeValid) totalLines = std::max(totalLines, std::max(mBlockOverlayLine1, mBlockOverlayLine2) + 1);
	}
	std::size_t topLine = static_cast<std::size_t>(std::max(delta.y, 0));
	if (topLine >= totalLines) topLine = totalLines - 1;
	std::size_t lineIndex = documentLineForVisibleLine(topLine);
	std::size_t linePtr = lineStartForIndex(lineIndex);
	const auto miniMapViewportFor = [&](bool leadingSide) noexcept {
		if (leadingSide) return MRMiniMapRenderer::Viewport{viewport.width, viewport.miniMapLeadingBodyX, viewport.miniMapBodyWidth, viewport.miniMapLeadingInfoX, viewport.miniMapLeadingSeparatorX};
		return MRMiniMapRenderer::Viewport{viewport.width, viewport.miniMapTrailingBodyX, viewport.miniMapBodyWidth, viewport.miniMapTrailingInfoX, viewport.miniMapTrailingSeparatorX};
	};
	const MRMiniMapRenderer::Viewport miniMapViewport = miniMapViewportFor(drawLeadingMiniMap);
	std::size_t miniMapLines = totalLines;
	if (drawMiniMap) {
		std::optional<std::size_t> provisionalTopOffset;
		if (!exactLineCountKnown && !foldedView && lineIndex == topLine && !mBufferModel.lineStartByIndexKnown(topLine)) {
			provisionalTopOffset = linePtr;
			// At EOF the cursor gives us the last row relative to this view.
			// A separate estimate of the document length can introduce phantom rows.
			if (mBufferModel.cursor() == mBufferModel.length() && !mBlockOverlayActive && displayedCursorLineIndex() >= topLine)
				miniMapLines = displayedCursorLineIndex() + 1;
		}
		MRMiniMapRenderer::Signals miniMapSignals = mMiniMapState.renderer().scheduleWarmupIfNeeded(
		    miniMapViewport, miniMapRows, miniMapUseBraille, miniMapLines, topLine, provisionalTopOffset, mBufferModel.documentId(), mBufferModel.version(),
		    mExecutionOwnerKind, mExecutionOwnerLocalId, mBufferModel.readSnapshot(), editSettings, mMiniMapState.overlaySources(), selection);
		applyMiniMapSignals(miniMapSignals);
	}
	const MRMiniMapRenderer::OverlayState &miniMapOverlay = mMiniMapState.renderer().overlayProjection();
	if (size.x > 0 && size.y > 0) {
		const std::size_t nonDocumentLineIndex = std::numeric_limits<std::size_t>::max();
		const std::size_t documentRows = topLine < totalLines ? std::min<std::size_t>(static_cast<std::size_t>(textRows), totalLines - topLine) : 0;
		bool eofDocumentLineVisible = false;

		if (editSettings.showEofMarker && exactLineCountKnown && documentRows > 0) {
			const std::size_t lastVisibleDocumentLine = documentLineForVisibleLine(topLine + documentRows - 1);
			eofDocumentLineVisible = lastVisibleDocumentLine < exactLineCount && lineStartForIndex(lastVisibleDocumentLine) == mBufferModel.length();
		}

		for (int y = static_cast<int>(documentRows); y < textRows; ++y) {
			TDrawBuffer gutterBackground;
			const bool drawEofMarker = editSettings.showEofMarker && !eofDocumentLineVisible && y == static_cast<int>(documentRows);
			const std::size_t virtualLineIndex = topLine + static_cast<std::size_t>(y);

			gutterBackground.moveChar(0, ' ', editorTextFill, static_cast<ushort>(std::max(0, size.x)));
			if (showLineNumbers) drawLineNumberGutter(colors, gutterBackground, 0, false, viewport.lineNumberX, viewport.lineNumberWidth, zeroFillLineNumbers, nonDocumentLineIndex);
			if (drawLeadingDiffGutter) drawFileCompareGutter(colors, gutterBackground, viewport.fileCompareLeadingGutterX, viewport.fileCompareLeadingGutterWidth, nonDocumentLineIndex);
			if (drawTrailingDiffGutter) drawFileCompareGutter(colors, gutterBackground, viewport.fileCompareTrailingGutterX, viewport.fileCompareTrailingGutterWidth, nonDocumentLineIndex);
			if (drawCodeFolding) drawCodeFoldingGutter(colors, gutterBackground, viewport.codeFoldingX, viewport.codeFoldingWidth, 0, nonDocumentLineIndex);
			if (drawLeadingMiniMap) mMiniMapState.renderer().drawGutter(gutterBackground, y, miniMapRows, size.x, miniMapViewportFor(true), miniMapLines, topLine, miniMapUseBraille, viewportMarkerGlyph, miniMapPalette, miniMapOverlay);
			if (drawTrailingMiniMap) mMiniMapState.renderer().drawGutter(gutterBackground, y, miniMapRows, size.x, miniMapViewportFor(false), miniMapLines, topLine, miniMapUseBraille, viewportMarkerGlyph, miniMapPalette, miniMapOverlay);
			if (drawEofMarker) formatSyntaxLine(colors, gutterBackground, virtualLineIndex, virtualLineIndex, MRSyntaxLineResult(), delta.x, textWidth, viewport.textLeft, false, true, editSettings.showEofMarkerEmoji);
			if (mBlockDragPreview != nullptr) drawBlockDragPreview(gutterBackground, virtualLineIndex, viewport.textLeft, textWidth);
			writeBuf(0, y + viewport.topInset, size.x, 1, gutterBackground);
		}
	}
	if (editSettings.formatRuler && viewport.topInset > 0) drawFormatRulerOverlay(colors, viewport, editSettings);
	for (int y = 0; y < textRows; ++y) {
		TDrawBuffer buffer;
		const std::size_t visibleLineIndex = topLine + static_cast<std::size_t>(y);
		if (visibleLineIndex >= totalLines) break;
		const std::size_t currentLineIndex = lineIndex;
		const bool isDocumentLine = exactLineCountKnown ? currentLineIndex < exactLineCount : (linePtr < mBufferModel.length() || (mBufferModel.length() == 0 && currentLineIndex == 0));
		const std::size_t currentLinePtr = isDocumentLine ? linePtr : currentLineIndex;
		const MRSyntaxLineResult *syntaxLine = &emptySyntax;
		buffer.moveChar(0, ' ', editorTextFill, static_cast<ushort>(std::max(0, size.x)));
		if (showLineNumbers) {
			std::size_t displayLineNumber = currentLineIndex + 1;
			if (mCommunicationViewerMode && mCommunicationViewerScrollDirection == MRLiveLogScrollDirection::Up) {
				const std::size_t totalLineCount =
				    mBufferModel.exactLineCountKnown() ? std::max<std::size_t>(1, mBufferModel.lineCount()) : std::max<std::size_t>(1, mBufferModel.estimatedLineCount());
				if (currentLineIndex < totalLineCount) displayLineNumber = totalLineCount - currentLineIndex;
			}
			drawLineNumberGutter(colors, buffer, displayLineNumber, isDocumentLine, viewport.lineNumberX, viewport.lineNumberWidth, zeroFillLineNumbers, currentLineIndex);
		}
		if (drawLeadingDiffGutter) drawFileCompareGutter(colors, buffer, viewport.fileCompareLeadingGutterX, viewport.fileCompareLeadingGutterWidth, currentLineIndex);
		if (drawTrailingDiffGutter) drawFileCompareGutter(colors, buffer, viewport.fileCompareTrailingGutterX, viewport.fileCompareTrailingGutterWidth, currentLineIndex);
		drawDebugGutter(colors, buffer, viewport.debugGutterX, viewport.debugGutterWidth, currentLineIndex);
		if (drawCodeFolding) drawCodeFoldingGutter(colors, buffer, viewport.codeFoldingX, viewport.codeFoldingWidth, isDocumentLine ? currentLinePtr : 0, currentLineIndex);
		if (drawLeadingMiniMap) mMiniMapState.renderer().drawGutter(buffer, y, miniMapRows, size.x, miniMapViewportFor(true), miniMapLines, topLine, miniMapUseBraille, viewportMarkerGlyph, miniMapPalette, miniMapOverlay);
		if (drawTrailingMiniMap) mMiniMapState.renderer().drawGutter(buffer, y, miniMapRows, size.x, miniMapViewportFor(false), miniMapLines, topLine, miniMapUseBraille, viewportMarkerGlyph, miniMapPalette, miniMapOverlay);
		if (syntaxEnabled && isDocumentLine) {
			std::map<std::size_t, MRSyntaxCacheEntry>::const_iterator found = mSyntaxState.tokenCache().find(currentLinePtr);
			// While a stateful edit is being recomputed, the last projection remains visible.
			if (found != mSyntaxState.tokenCache().end()) syntaxLine = &found->second.syntaxLine;
		}
		const bool drawEofMarker = editSettings.showEofMarker && isDocumentLine && currentLinePtr == mBufferModel.length() &&
		                           (!exactLineCountKnown || mBufferModel.lineStartByIndex(currentLineIndex) == currentLinePtr);
		const std::size_t nextLinePtr = formatSyntaxLine(colors, buffer, currentLinePtr, currentLineIndex, *syntaxLine, delta.x, textWidth, viewport.textLeft,
		                                                isDocumentLine, drawEofMarker, drawEofMarker && editSettings.showEofMarkerEmoji);
		if (mBlockDragPreview != nullptr) drawBlockDragPreview(buffer, currentLineIndex, viewport.textLeft, textWidth);
		writeBuf(0, y + viewport.topInset, size.x, 1, buffer);
		const MRFoldSpan *closedFold = foldedView ? mFoldState.effectiveClosedFoldStartingAt(lineIndex) : nullptr;
		if (closedFold != nullptr) {
			lineIndex = closedFold->endLine + 1;
			linePtr = lineStartForIndex(lineIndex);
		} else {
			if (isDocumentLine) linePtr = nextLinePtr;
			++lineIndex;
		}
	}
	if (syntaxEnabled) scheduleSyntaxWarmupIfNeeded();
	updateIndicator();
}

void MRFileEditor::drawLineNumberGutter(const DrawColors &colors, TDrawBuffer &b, std::size_t lineNumber, bool showNumber, int drawX, int width, bool zeroFill, std::size_t) {
	TColorAttr color = static_cast<TColorAttr>(getColor(0x0606));
	TColorAttr configured;
	if (width <= 0) return;
	if (mFileCompareGuttersConfigured && colors.lookup(kMrPaletteFileCompareLineNumbers, configured)) color = configured;
	b.moveChar(static_cast<ushort>(drawX), ' ', color, static_cast<ushort>(width));
	if (!showNumber) return;
	char digits[32];
	const auto number = std::to_chars(digits, digits + sizeof(digits), lineNumber);
	const int length = static_cast<int>(number.ptr - digits);
	const int padding = std::max(0, width - length);
	const int available = std::min(width, static_cast<int>(sizeof(digits) - 1));
	if (zeroFill && padding > 0) b.moveChar(static_cast<ushort>(drawX), '0', color, static_cast<ushort>(std::min(padding, available)));
	if (padding < available)
		b.moveStr(static_cast<ushort>(drawX + padding), TStringView(digits, length), color, static_cast<ushort>(available - padding));
}

void MRFileEditor::drawFileCompareGutter(const DrawColors &colors, TDrawBuffer &b, int drawX, int width, std::size_t lineIndex) {
	TColorAttr color = static_cast<TColorAttr>(getColor(0x0606));
	TColorAttr configured;
	const unsigned char lineKind = fileCompareLineKindAt(lineIndex);

	if (width <= 0) return;
	if (colors.lookup(kMrPaletteFileCompareLineNumbers, configured)) color = configured;
	b.moveChar(static_cast<ushort>(drawX), ' ', color, static_cast<ushort>(width));
	if (lineKind == mrfclkNone) return;
	const unsigned char slot = fileCompareGutterPaletteSlot(lineKind);
	if (slot != 0 && colors.lookup(slot, configured)) color = configured;
	b.moveChar(static_cast<ushort>(drawX), fileCompareGutterGlyph(lineKind), color, 1);
}

void MRFileEditor::drawDebugGutter(const DrawColors &colors, TDrawBuffer &b, int drawX, int width, std::size_t lineIndex) {
	TColorAttr configured;
	TColorAttr color = static_cast<TColorAttr>(getColor(0x0606));
	const bool instructionLine = mDebuggerInstructionLineValid && mDebuggerInstructionLine == lineIndex;
	bool breakpointAsserted = false;
	const bool breakpointLine = debuggerBreakpointLineAt(lineIndex, &breakpointAsserted);
	const bool breakpointInactiveLine = debuggerBreakpointInactiveLineAt(lineIndex);
	const bool breakpointUnboundLine = debuggerBreakpointUnboundLineAt(lineIndex);

	if (width <= 0) return;
	b.moveChar(static_cast<ushort>(drawX), ' ', color, static_cast<ushort>(width));
	if (!instructionLine && !breakpointLine && !breakpointInactiveLine && !breakpointUnboundLine) return;
	if (instructionLine) {
		if (colors.lookup(kMrPaletteDebuggerInstructionPointer, configured)) color = configured;
		else
			color = static_cast<TColorAttr>(0xE0);
		b.moveChar(static_cast<ushort>(drawX), '\x10', color, 1);
		return;
	}
	if (breakpointLine) {
		if (colors.lookup(breakpointAsserted ? kMrPaletteDebuggerBreakpointAsserted : kMrPaletteDebuggerBreakpointActive, configured)) color = configured;
		else
			color = static_cast<TColorAttr>(breakpointAsserted ? 0x5E : 0x4E);
		b.moveChar(static_cast<ushort>(drawX), '\x07', color, 1);
		return;
	}
	if (breakpointInactiveLine) {
		if (colors.lookup(kMrPaletteDebuggerBreakpointInactive, configured)) color = configured;
		else
			color = static_cast<TColorAttr>(0x18);
	} else if (colors.lookup(kMrPaletteDebuggerBreakpointUnbound, configured))
		color = configured;
	else
		color = static_cast<TColorAttr>(0x4C);
	b.moveChar(static_cast<ushort>(drawX), '\x07', color, 1);
}

void MRFileEditor::drawCodeFoldingGutter(const DrawColors &colors, TDrawBuffer &b, int drawX, int width, std::size_t lineStart, std::size_t lineIndex) {
	TColorAttr configured;
	TColorAttr color = static_cast<TColorAttr>(getColor(0x0606));
	TColorAttr markerColor = color;
	auto branchContinuesAtSameLevel = [this](const MRFoldSpan &span) noexcept {
		for (const MRFoldSpan &candidate : mFoldState.visibleState().spans)
			if (candidate.siblingContinuation && candidate.level == span.level && candidate.startLine == span.endLine + 1) return true;
		return false;
	};
	auto displayColumnForLevel = [this](unsigned short level) noexcept -> int {
		const std::vector<unsigned short> &displayLevels = mFoldState.visibleState().displayLevels;
		const auto it = std::lower_bound(displayLevels.begin(), displayLevels.end(), level);
		if (it == displayLevels.end() || *it != level) return -1;
		return static_cast<int>(it - displayLevels.begin());
	};

	static_cast<void>(lineStart);
	if (width <= 0) return;
	if (colors.lookup(kMrPaletteCodeFolding, configured)) color = configured;
	markerColor = color;
	if (colors.lookup(kMrPaletteCodeFoldingMarker, configured)) markerColor = configured;
	b.moveChar(static_cast<ushort>(drawX), ' ', color, static_cast<ushort>(width));
	if (mBufferModel.exactLineCountKnown() && lineIndex >= std::max<std::size_t>(1, mBufferModel.lineCount())) return;
	for (const MRFoldSpan &span : mFoldState.visibleState().spans) {
		const int displayColumn = displayColumnForLevel(span.level);
		if (displayColumn < 0 || displayColumn >= width) continue;
		const char *glyph = nullptr;
		if (!span.open) {
			if (span.startLine != lineIndex) continue;
			glyph = "⟦";
		} else if (lineIndex == span.startLine)
			glyph = span.siblingContinuation ? "\xE2\x94\x9C" : "\xE2\x95\xAD";
		else if (lineIndex == span.endLine)
			glyph = branchContinuesAtSameLevel(span) ? "\xE2\x94\x82" : "\xE2\x95\xB0";
		else if (lineIndex > span.startLine && lineIndex < span.endLine)
			glyph = "\xE2\x94\x82";
		if (glyph == nullptr) continue;
		b.moveStr(static_cast<ushort>(drawX + displayColumn), glyph, markerColor, 1);
	}
	for (const MRFoldGutterBranch &branch : mFoldState.visibleState().branches) {
		const int displayColumn = displayColumnForLevel(branch.level);

		if (branch.line != lineIndex || displayColumn < 0 || displayColumn >= width) continue;
		b.moveStr(static_cast<ushort>(drawX + displayColumn), "\xE2\x94\x9C", markerColor, 1);
	}
}

void MRFileEditor::updateIndicator() {
	if (mIndicatorUpdateInProgress) return;
	mIndicatorUpdateInProgress = true;
	TextViewportGeometry viewport = textViewportGeometry();
	unsigned long visualColumn = static_cast<unsigned long>(displayedCursorColumn());
	unsigned long line = static_cast<unsigned long>(visibleLineForDocumentLine(displayedCursorLineIndex()));
	long long localX = viewport.localXFromVisualColumn(static_cast<long long>(visualColumn));
	long long localY = static_cast<long long>(line) - delta.y + viewport.topInset;

	if (mIndicator != nullptr) {
		if (auto *mrIndicator = dynamic_cast<MRIndicator *>(mIndicator)) mrIndicator->setDisplayValue(visualColumn, line, mBufferModel.isModified() ? True : False);
		else {
			TPoint location = {short(visualColumn > static_cast<unsigned long>(SHRT_MAX) ? SHRT_MAX : visualColumn), short(line > static_cast<unsigned long>(SHRT_MAX) ? SHRT_MAX : line)};
			mIndicator->setValue(location, mBufferModel.isModified() ? True : False);
		}
	}

	const bool cursorInViewport = viewport.containsTextPoint(localX, localY, visibleTextRows());
	if (cursorInViewport) setCursor(static_cast<int>(localX), static_cast<int>(localY));
	if (shouldShowEditorCursor(localX, localY, viewport)) {
		showCursor();
	} else
		hideCursor();
	mIndicatorUpdateInProgress = false;
}
