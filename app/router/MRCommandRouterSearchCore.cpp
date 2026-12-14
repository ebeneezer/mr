#define Uses_TProgram
#define Uses_TDeskTop
#include <tvision/tv.h>

#include "MRCommandRouterSearchCore.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>

#include "../../mrmac/MRVM.hpp"
#include "../../ui/MREditWindow.hpp"

namespace {

std::string escapeRegexLiteral(std::string_view value) {
	static constexpr const char *kMetaChars = R"(\.^$|()[]{}*+?-)";
	std::string escaped;

	escaped.reserve(value.size() * 2);
	for (char ch : value) {
		if (std::strchr(kMetaChars, ch) != nullptr) escaped.push_back('\\');
		escaped.push_back(ch);
	}
	return escaped;
}

int cancelRegexCallout(pcre2_callout_block *, void *data) {
	const std::atomic_bool *cancelFlag = static_cast<const std::atomic_bool *>(data);
	return cancelFlag != nullptr && cancelFlag->load(std::memory_order_acquire) ? PCRE2_ERROR_CALLOUT : 0;
}

// A successful checked match validates the remaining immutable subject.
// A byte-wise step after an empty match can still land inside a UTF-8 character.
uint32_t subsequentMatchOptions(std::string_view text, std::size_t offset) noexcept {
	if (offset < text.size() && (static_cast<unsigned char>(text[offset]) & 0xc0) == 0x80) return 0;
	return PCRE2_NO_UTF_CHECK;
}

SearchPreviewParts buildSearchPreview(const std::string &text, std::size_t start, std::size_t end, bool includeContext) {
	auto sanitizeLine = [](std::string value) {
		for (char &ch : value) {
			unsigned char uch = static_cast<unsigned char>(ch);
			if (ch == '\t' || ch == '\r' || ch == '\n' || uch < 32 || uch >= 127) ch = ' ';
		}
		return value;
	};
	const std::size_t safeStart = std::min(start, text.size());
	const std::size_t safeEnd = std::min(std::max(end, safeStart), text.size());
	std::size_t highlightStart = safeStart;
	std::size_t highlightEnd = safeEnd;

	if (highlightEnd <= highlightStart && !text.empty()) {
		if (highlightStart < text.size()) highlightEnd = highlightStart + 1;
		else {
			highlightStart = text.size() - 1;
			highlightEnd = text.size();
		}
	}

	// A list entry only needs the preview window. Searching the rest of a
	// long line for every hit makes dense result lists quadratic.
	constexpr std::size_t previewMargin = 24;
	const std::size_t windowLimit = highlightEnd + std::min(previewMargin, text.size() - highlightEnd);
	const std::size_t lineStart = includeContext || highlightStart <= previewMargin
	                                  ? text.rfind('\n', highlightStart == 0 ? 0 : highlightStart - 1)
	                                  : std::string::npos;
	const std::size_t left = (lineStart == std::string::npos) ? 0 : lineStart + 1;
	const std::string_view visible(text.data(), includeContext ? text.size() : windowLimit);
	const std::size_t lineEnd = visible.find('\n', highlightStart);
	const std::size_t right = lineEnd == std::string_view::npos ? visible.size() : lineEnd;
	const std::size_t windowLeft = highlightStart > previewMargin ? highlightStart - previewMargin : left;
	const std::size_t windowRight = std::min(right, windowLimit);
	SearchPreviewParts parts;
	parts.text.assign(text, windowLeft, highlightStart - windowLeft);
	parts.matchOffset = parts.text.size();
	parts.matchLength = highlightEnd - highlightStart;
	parts.text.append(text, highlightStart, parts.matchLength);
	parts.text.append(text, highlightEnd, windowRight - highlightEnd);
	parts.text = sanitizeLine(std::move(parts.text));
	if (!includeContext) return parts;

	parts.matchLineOffset = highlightStart >= left ? highlightStart - left : 0;
	parts.matchLineLength = highlightEnd - highlightStart;
	parts.matchLine = sanitizeLine(text.substr(left, right - left));
	if (left > 0) {
		const std::size_t prevEnd = left - 1;
		const std::size_t prevStartBreak = text.rfind('\n', prevEnd == 0 ? 0 : prevEnd - 1);
		const std::size_t prevStart = prevStartBreak == std::string::npos ? 0 : prevStartBreak + 1;
		parts.previousLine = sanitizeLine(text.substr(prevStart, prevEnd - prevStart));
	}
	if (right < text.size()) {
		const std::size_t nextStart = right + 1;
		const std::size_t nextEndBreak = text.find('\n', nextStart);
		const std::size_t nextEnd = nextEndBreak == std::string::npos ? text.size() : nextEndBreak;
		parts.nextLine = sanitizeLine(text.substr(nextStart, nextEnd - nextStart));
	}
	return parts;
}

// The subject stays immutable for the scan. Count-only and range-only callers
// never need line numbers, preview strings or a copy of a live log chunk.
template <class Emit>
RegexCollectOutcome scanRegexMatches(std::string_view text, pcre2_code *code, const std::atomic_bool *cancelFlag, Emit emit) {
	pcre2_match_data *matchData = nullptr;
	pcre2_match_context *matchContext = nullptr;
	std::size_t seek = 0;

	matchData = pcre2_match_data_create_from_pattern(code, nullptr);
	if (matchData == nullptr) return RegexCollectOutcome::Error;
	if (cancelFlag != nullptr) {
		matchContext = pcre2_match_context_create(nullptr);
		if (matchContext == nullptr) {
			pcre2_match_data_free(matchData);
			return RegexCollectOutcome::Error;
		}
		pcre2_set_callout(matchContext, cancelRegexCallout, const_cast<std::atomic_bool *>(cancelFlag));
	}
	while (seek <= text.size()) {
		if (cancelFlag != nullptr && cancelFlag->load(std::memory_order_acquire)) {
			pcre2_match_context_free(matchContext);
			pcre2_match_data_free(matchData);
			return RegexCollectOutcome::Cancelled;
		}
		const uint32_t options = seek == 0 ? 0 : subsequentMatchOptions(text, seek);
		const int rc = pcre2_match(code, reinterpret_cast<PCRE2_SPTR>(text.data()), text.size(), seek, options, matchData, matchContext);
		PCRE2_SIZE *ovector = nullptr;
		std::size_t start = 0;
		std::size_t end = 0;

		if (rc == PCRE2_ERROR_CALLOUT && cancelFlag != nullptr && cancelFlag->load(std::memory_order_acquire)) {
			pcre2_match_context_free(matchContext);
			pcre2_match_data_free(matchData);
			return RegexCollectOutcome::Cancelled;
		}
		if (rc < 0) break;
		ovector = pcre2_get_ovector_pointer(matchData);
		start = static_cast<std::size_t>(ovector[0]);
		end = static_cast<std::size_t>(ovector[1]);
		if (end < start || end > text.size()) break;
		emit(start, end);
		if (end > seek) seek = end;
		else
			++seek;
	}
	pcre2_match_context_free(matchContext);
	pcre2_match_data_free(matchData);
	return RegexCollectOutcome::Success;
}

class MatchPreviewBuilder {
	std::size_t lineScan = 0;
	std::size_t lineStart = 0;
	std::size_t currentLine = 1;

  public:
	void append(const std::string &text, std::size_t start, std::size_t end, std::vector<SearchMatchEntry> &entries) {
		SearchMatchEntry &entry = entries.emplace_back();
		while (lineScan < start) {
			const void *nextBreak = std::memchr(text.data() + lineScan, '\n', start - lineScan);
			if (nextBreak == nullptr) {
				lineScan = start;
				break;
			}
			lineScan = static_cast<const char *>(nextBreak) - text.data() + 1;
			lineStart = lineScan;
			++currentLine;
		}
		entry.start = start;
		entry.end = end;
		entry.line = currentLine;
		entry.column = start - lineStart + 1;
		{
			SearchPreviewParts preview = buildSearchPreview(text, start, end, false);
			entry.preview = std::move(preview.text);
			entry.previewMatchOffset = preview.matchOffset;
			entry.previewMatchLength = preview.matchLength;
		}
	}
};

RegexCollectOutcome collectRegexMatchesWithCancel(const std::string &text, pcre2_code *code, std::vector<SearchMatchEntry> &outMatches, const std::atomic_bool *cancelFlag) {
	MatchPreviewBuilder previews;
	outMatches.clear();
	return scanRegexMatches(text, code, cancelFlag, [&](std::size_t start, std::size_t end) {
		previews.append(text, start, end, outMatches);
	});
}

} // namespace

std::string buildSearchPatternExpression(const std::string &pattern, MRSearchTextType type) {
	if (type == MRSearchTextType::Pcre) return pattern;

	const std::string literal = escapeRegexLiteral(pattern);
	if (type == MRSearchTextType::Word) return std::string("\\b") + literal + "\\b";
	return literal;
}

SearchPreviewParts previewForMatch(const std::string &text, std::size_t start, std::size_t end) {
	return buildSearchPreview(text, start, end, true);
}

std::size_t centeredPreviewLeft(const std::string &line, std::size_t matchOffset, std::size_t matchLength, std::size_t width) {
	if (line.empty() || width == 0 || line.size() <= width) return 0;
	const std::size_t safeOffset = std::min(matchOffset, line.size());
	const std::size_t safeLength = std::min(matchLength, line.size() - safeOffset);
	const std::size_t center = safeOffset + safeLength / 2;
	const std::size_t maxLeft = line.size() - width;
	std::size_t left = center > width / 2 ? center - width / 2 : 0;

	if (safeLength > 0) {
		const std::size_t minLeft = (safeOffset + safeLength > width) ? safeOffset + safeLength - width : 0;
		const std::size_t maxLeftForVisibleStart = safeOffset;
		left = std::max(left, minLeft);
		left = std::min(left, maxLeftForVisibleStart);
	}
	return std::min(left, maxLeft);
}

std::size_t countRegexMatches(std::string_view text, pcre2_code *code) {
	std::size_t count = 0;
	if (code != nullptr && !text.empty()) scanRegexMatches(text, code, nullptr, [&](std::size_t, std::size_t) { ++count; });
	return count;
}

void collectRegexRanges(std::string_view text, pcre2_code *code, SearchRanges &ranges) {
	ranges.clear();
	scanRegexMatches(text, code, nullptr, [&](std::size_t start, std::size_t end) { ranges.emplace_back(start, end); });
}

bool collectRegexMatches(const std::string &text, pcre2_code *code, std::vector<SearchMatchEntry> &outMatches) {
	return collectRegexMatchesWithCancel(text, code, outMatches, nullptr) != RegexCollectOutcome::Error;
}

RegexCollectOutcome collectRegexMatchesCancellable(const std::string &text, pcre2_code *code, std::vector<SearchMatchEntry> &outMatches, const std::atomic_bool &cancelFlag) {
	return collectRegexMatchesWithCancel(text, code, outMatches, &cancelFlag);
}

bool compileSearchRegex(const std::string &patternExpression, bool ignoreCase, pcre2_code **outCode, std::string &errorText) {
	return compileSearchRegex(patternExpression, ignoreCase, outCode, errorText, false);
}

bool compileSearchRegex(const std::string &patternExpression, bool ignoreCase, pcre2_code **outCode, std::string &errorText, bool automaticCallouts) {
	int errorCode = 0;
	int jitCode = 0;
	PCRE2_SIZE errorOffset = 0;
	uint32_t options = PCRE2_UTF | PCRE2_UCP;
	char errorBuffer[256];
	int messageLength = 0;

	*outCode = nullptr;
	if (ignoreCase) options |= PCRE2_CASELESS;
	if (automaticCallouts) options |= PCRE2_AUTO_CALLOUT;
	*outCode = pcre2_compile(reinterpret_cast<PCRE2_SPTR>(patternExpression.c_str()), static_cast<PCRE2_SIZE>(patternExpression.size()), options, &errorCode, &errorOffset, nullptr);
	if (*outCode != nullptr) {
		jitCode = pcre2_jit_compile(*outCode, PCRE2_JIT_COMPLETE);
		if (jitCode < 0 && jitCode != PCRE2_ERROR_JIT_BADOPTION && jitCode != PCRE2_ERROR_NOMEMORY) {
			errorText = "Regex JIT compile error: " + std::to_string(jitCode);
			pcre2_code_free(*outCode);
			*outCode = nullptr;
			return false;
		}
		errorText.clear();
		return true;
	}
	std::memset(errorBuffer, 0, sizeof(errorBuffer));
	messageLength = static_cast<int>(pcre2_get_error_message(errorCode, reinterpret_cast<PCRE2_UCHAR *>(errorBuffer), sizeof(errorBuffer)));
	if (messageLength < 0) errorText = "Regex compile error.";
	else
		errorText = std::string(errorBuffer, static_cast<std::size_t>(messageLength));
	errorText += " (offset ";
	errorText += std::to_string(static_cast<unsigned long long>(errorOffset));
	errorText += ")";
	return false;
}

bool findRegexForward(const std::string &text, pcre2_code *code, std::size_t startOffset, std::size_t &matchStart, std::size_t &matchEnd) {
	pcre2_match_data *matchData = nullptr;
	PCRE2_SIZE *ovector = nullptr;
	int rc = 0;
	const std::size_t safeStart = std::min(startOffset, text.size());

	matchData = pcre2_match_data_create_from_pattern(code, nullptr);
	if (matchData == nullptr) return false;
	rc = pcre2_match(code, reinterpret_cast<PCRE2_SPTR>(text.data()), static_cast<PCRE2_SIZE>(text.size()), static_cast<PCRE2_SIZE>(safeStart), 0, matchData, nullptr);
	if (rc < 0) {
		pcre2_match_data_free(matchData);
		return false;
	}
	ovector = pcre2_get_ovector_pointer(matchData);
	matchStart = static_cast<std::size_t>(ovector[0]);
	matchEnd = static_cast<std::size_t>(ovector[1]);
	pcre2_match_data_free(matchData);
	return matchEnd >= matchStart;
}

bool findRegexForwardInRange(const std::string &text, pcre2_code *code, std::size_t startOffset, std::size_t rangeStart, std::size_t rangeEnd, std::size_t &matchStart, std::size_t &matchEnd) {
	const std::size_t safeStart = std::min(std::max(startOffset, rangeStart), text.size());
	const std::size_t safeEnd = std::min(rangeEnd, text.size());
	std::size_t seek = safeStart;

	if (safeStart >= safeEnd) return false;
	while (seek < safeEnd) {
		std::size_t nextStart = 0;
		std::size_t nextEnd = 0;
		if (!findRegexForward(text, code, seek, nextStart, nextEnd)) return false;
		if (nextStart >= safeEnd) return false;
		if (nextStart >= rangeStart && nextEnd <= safeEnd) {
			matchStart = nextStart;
			matchEnd = nextEnd;
			return true;
		}
		if (nextEnd > seek) seek = nextEnd;
		else
			++seek;
	}
	return false;
}

bool findLastRegexBeforeLimit(const std::string &text, pcre2_code *code, std::size_t limitOffset, std::size_t rangeStart, std::size_t rangeEnd, std::size_t &matchStart, std::size_t &matchEnd) {
	const std::size_t boundedStart = std::min(rangeStart, text.size());
	const std::size_t boundedEnd = std::min(rangeEnd, text.size());
	const std::size_t limit = std::min(std::max(limitOffset, boundedStart), boundedEnd);
	std::size_t candidateStart = 0;
	std::size_t candidateEnd = 0;
	std::size_t seek = boundedStart;
	bool found = false;

	if (boundedStart >= boundedEnd) return false;
	pcre2_match_data *matchData = pcre2_match_data_create_from_pattern(code, nullptr);
	if (matchData == nullptr) return false;
	while (seek < boundedEnd) {
		const uint32_t options = seek == boundedStart ? 0 : subsequentMatchOptions(text, seek);
		if (pcre2_match(code, reinterpret_cast<PCRE2_SPTR>(text.data()), text.size(), seek, options, matchData, nullptr) < 0) break;
		const PCRE2_SIZE *offsets = pcre2_get_ovector_pointer(matchData);
		const std::size_t nextStart = offsets[0];
		const std::size_t nextEnd = offsets[1];
		if (nextEnd < nextStart || nextStart >= limit || nextEnd > boundedEnd) break;
		if (nextStart >= boundedStart) {
			candidateStart = nextStart;
			candidateEnd = nextEnd;
			found = true;
		}
		if (nextEnd > seek) seek = nextEnd;
		else
			++seek;
	}
	pcre2_match_data_free(matchData);
	if (!found) return false;
	matchStart = candidateStart;
	matchEnd = candidateEnd;
	return true;
}

bool findRegexWithWrap(const std::string &text, pcre2_code *code, std::size_t startOffset, MRSearchDirection direction, std::size_t rangeStart, std::size_t rangeEnd, bool allowWrap, std::size_t &matchStart, std::size_t &matchEnd, bool &wrapped) {
	const std::size_t safeRangeStart = std::min(rangeStart, text.size());
	const std::size_t safeRangeEnd = std::min(rangeEnd, text.size());
	const std::size_t safeStart = std::min(std::max(startOffset, safeRangeStart), safeRangeEnd);

	wrapped = false;
	if (direction == MRSearchDirection::Forward) {
		if (findRegexForwardInRange(text, code, safeStart, safeRangeStart, safeRangeEnd, matchStart, matchEnd)) return true;
		if (!allowWrap) return false;
		if (safeStart <= safeRangeStart) return false;
		if (findRegexForwardInRange(text, code, safeRangeStart, safeRangeStart, safeRangeEnd, matchStart, matchEnd)) {
			wrapped = true;
			return true;
		}
		return false;
	}
	if (findLastRegexBeforeLimit(text, code, safeStart, safeRangeStart, safeRangeEnd, matchStart, matchEnd)) return true;
	if (!allowWrap) return false;
	if (safeStart >= safeRangeEnd) return false;
	if (findLastRegexBeforeLimit(text, code, safeRangeEnd, safeRangeStart, safeRangeEnd, matchStart, matchEnd)) {
		wrapped = true;
		return true;
	}
	return false;
}

void syncVmLastSearch(MREditWindow *win, bool valid, std::size_t start, std::size_t end, std::size_t cursor) {
	MRFileEditor *editor = win != nullptr ? win->getEditor() : nullptr;
	std::string fileName;
	if (win == nullptr) return;
	if (editor != nullptr && editor->hasPersistentFileName()) fileName = editor->persistentFileName();
	mrvmUiReplaceWindowLastSearch(win, fileName, valid, start, end, cursor);
}

void clearSearchSelection(MREditWindow *win) {
	MRFileEditor *editor = win != nullptr ? win->getEditor() : nullptr;
	const std::size_t cursor = editor != nullptr ? editor->cursorOffset() : 0;

	if (editor == nullptr) return;
	editor->setSelectionOffsets(cursor, cursor);
	syncVmLastSearch(win, false, 0, 0, cursor);
	editor->clearFindMarkerRanges();
	editor->refreshViewState();
}

bool collectEditorSearchMatches(MREditWindow *win, const std::string &pattern, const MRSearchDialogOptions &options, EditorSearchMatches &matches) {
	MRFileEditor *editor = win != nullptr ? win->getEditor() : nullptr;
	pcre2_code *code = nullptr;
	MatchPreviewBuilder previews;
	const bool list = options.mode == MRSearchMode::ListAll;

	matches.ranges.clear();
	matches.entries.clear();
	matches.regexError.clear();
	if (editor == nullptr) return false;
	if (pattern.empty() || !compileSearchRegex(buildSearchPatternExpression(pattern, options.textType), !options.caseSensitive, &code, matches.regexError)) {
		editor->clearFindMarkerRanges();
		return false;
	}
	const std::string &text = editor->bufferModel().text();
	std::size_t rangeStart = 0;
	std::size_t rangeEnd = text.size();
	if (options.restrictToMarkedBlock) {
		rangeStart = std::min(editor->selectionStartOffset(), editor->selectionEndOffset());
		rangeEnd = std::max(editor->selectionStartOffset(), editor->selectionEndOffset());
		if (rangeStart >= rangeEnd) {
			pcre2_code_free(code);
			editor->clearFindMarkerRanges();
			return false;
		}
	}
	// Match the entire subject to preserve lookarounds and overlap decisions
	// at block boundaries. Only marker display expands zero-width ranges.
	scanRegexMatches(text, code, nullptr, [&](std::size_t start, std::size_t end) {
		if (start < rangeStart || end > rangeEnd) return;
		matches.ranges.emplace_back(start, end);
		if (list) previews.append(text, start, end, matches.entries);
	});
	pcre2_code_free(code);
	editor->setFindMarkerRanges(matches.ranges);
	return true;
}

void updateMiniMapFindMarkers(MREditWindow *win, const std::string &pattern, const MRSearchDialogOptions &options) {
	MRSearchDialogOptions markerOptions = options;
	EditorSearchMatches matches;
	markerOptions.mode = MRSearchMode::StopFirst;
	collectEditorSearchMatches(win, pattern, markerOptions, matches);
}
