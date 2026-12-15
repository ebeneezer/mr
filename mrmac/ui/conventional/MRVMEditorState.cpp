#include "MRVMEditor.hpp"

#include "../../vm/MRVMRuntimeInternal.hpp"
#include "../../vm/MRVMSystemVariableCatalog.hpp"
#include "../../vm/MRVMProcessRuntime.hpp"
#include "../../vm/MRVMValue.hpp"
#include "MRVMScreen.hpp"

#include "../../../app/commands/MRWindowCommands.hpp"
#include "../../../config/settings/MRSettingsRuntime.hpp"
#include "../../../ui/MREditWindow.hpp"
#include "../../../ui/MRFileEditor/MRFileEditor.hpp"
#include "../../../ui/MRWindowSupport.hpp"

#define Uses_TApplication
#define Uses_TDeskTop
#define Uses_TProgram
#define Uses_TView
#include <tvision/tv.h>
#include <glib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mrvm_runtime {

MREditWindow *activeMacroEditWindow() {
	const int targetBufferId = mrvmRuntimeStateInt("macroInvocation", "targetBufferId");
	if (targetBufferId > 0) return findEditWindowByBufferId(targetBufferId);
	if (TProgram::deskTop == nullptr || TProgram::deskTop->current == nullptr) return nullptr;
	return dynamic_cast<MREditWindow *>(TProgram::deskTop->current);
}

MREditWindow *macroEditorCommandWindow() {
	const int targetBufferId = mrvmRuntimeStateInt("macroInvocation", "targetBufferId");
	if (targetBufferId > 0) return findEditWindowByBufferId(targetBufferId);
	return currentEditorCommandWindow();
}

MRFileEditor *currentEditor() {
	return mrvmEditorCurrentEditor();
}

BackgroundEditSession *currentBackgroundEditSession() noexcept {
	return g_backgroundEditSession;
}

ExecutionState *currentExecutionState() noexcept {
	return g_executionState;
}

MRMacroExecutionSessionId currentExecutionSessionId() noexcept {
	return g_executionSessionId;
}

std::string runtimeParameterString() {
	ExecutionState *state = currentExecutionState();
	return state != nullptr ? state->parameterString : mrvmRuntimeStateString("execution", "parameterString");
}

void setRuntimeParameterString(const std::string &value) {
	ExecutionState *state = currentExecutionState();
	if (state != nullptr)
		state->parameterString = value;
	else
		mrvmStoreRuntimeStateString("execution", "parameterString", value);
}

int runtimeReturnInt() {
	ExecutionState *state = currentExecutionState();
	return state != nullptr ? state->returnInt : mrvmRuntimeStateInt("execution", "returnInt");
}

void setRuntimeReturnInt(int value) {
	ExecutionState *state = currentExecutionState();
	if (state != nullptr)
		state->returnInt = value;
	else
		mrvmStoreRuntimeStateInt("execution", "returnInt", value);
}

std::string runtimeReturnStr() {
	ExecutionState *state = currentExecutionState();
	return state != nullptr ? state->returnStr : mrvmRuntimeStateString("execution", "returnStr");
}

void setRuntimeReturnStr(const std::string &value) {
	ExecutionState *state = currentExecutionState();
	if (state != nullptr)
		state->returnStr = value;
	else
		mrvmStoreRuntimeStateString("execution", "returnStr", value);
}

int runtimeErrorLevel() {
	ExecutionState *state = currentExecutionState();
	return state != nullptr ? state->errorLevel : mrvmRuntimeStateInt("execution", "errorLevel");
}

void setRuntimeErrorLevel(int value) {
	ExecutionState *state = currentExecutionState();
	if (state != nullptr)
		state->errorLevel = value;
	else
		mrvmStoreRuntimeStateInt("execution", "errorLevel", value);
}

bool backgroundMacroCancelRequested() noexcept {
	return g_backgroundMacroCancelFlag != nullptr && g_backgroundMacroCancelFlag->load(std::memory_order_acquire);
}

bool currentRuntimeIgnoreCase() noexcept {
	BackgroundEditSession *session = currentBackgroundEditSession();
	return session != nullptr ? session->ignoreCase : mrvmRuntimeStateInt("options", "ignoreCase") != 0;
}

int currentRegexStatusValue() {
	const MRSearchDialogOptions searchOptions = configuredSearchDialogOptions();
	const MRSarDialogOptions sarOptions = configuredSarDialogOptions();

	return searchOptions.textType == MRSearchTextType::Pcre || sarOptions.textType == MRSearchTextType::Pcre ? 1 : 0;
}

bool setCurrentRegexStatus(bool enabled) {
	std::string errorText;
	MRSearchDialogOptions searchOptions = configuredSearchDialogOptions();
	MRSarDialogOptions sarOptions = configuredSarDialogOptions();
	MRMultiSearchDialogOptions multiSearchOptions = configuredMultiSearchDialogOptions();
	MRMultiSarDialogOptions multiSarOptions = configuredMultiSarDialogOptions();

	searchOptions.textType = enabled ? MRSearchTextType::Pcre : MRSearchTextType::Literal;
	sarOptions.textType = enabled ? MRSearchTextType::Pcre : MRSearchTextType::Literal;
	multiSearchOptions.regularExpressions = enabled;
	multiSarOptions.regularExpressions = enabled;

	if (!setConfiguredSearchDialogOptions(searchOptions, &errorText)) return false;
	if (!setConfiguredSarDialogOptions(sarOptions, &errorText)) return false;
	if (!setConfiguredMultiSearchDialogOptions(multiSearchOptions, &errorText)) return false;
	if (!setConfiguredMultiSarDialogOptions(multiSarOptions, &errorText)) return false;
	return true;
}

bool currentRuntimeTabExpand() noexcept {
	BackgroundEditSession *session = currentBackgroundEditSession();
	return session != nullptr ? session->tabExpand : mrvmRuntimeStateInt("options", "tabExpand", 1) != 0;
}

// MRMac search coordinates count LF separators and bytes, including tabs
// and standalone CR. The editor's visual line and column rules differ.
std::size_t findDocumentByte(const mr::editor::TextDocument &document, std::size_t cursor, char byte, int count, bool backward) {
	cursor = document.clampOffset(cursor);
	const std::size_t pieces = document.pieceCount();
	std::size_t edge;
	std::size_t index = document.pieceIndexAt(cursor, edge);
	if (backward && edge < cursor) edge += document.pieceChunk(index++).length;
	while (backward ? index > 0 : index < pieces) {
		const auto piece = document.pieceChunk(backward ? --index : index++);
		const std::size_t start = backward ? edge - piece.length : edge;
		edge = backward ? start : start + piece.length;
		const std::string_view text(piece.data, piece.length);
		std::size_t pos = backward ? std::min(cursor - start, piece.length) : (cursor > start ? cursor - start : 0);
		while (backward ? pos > 0 : pos < text.size()) {
			const std::size_t found = backward ? text.rfind(byte, pos - 1) : text.find(byte, pos);
			if (found == std::string_view::npos) break;
			if (--count == 0) return start + found;
			pos = backward ? found : found + 1;
		}
	}
	return std::string::npos;
}

Value currentSearchMatchValue(MRVMSystemVariable variable) {
	const BackgroundEditSession *session = currentBackgroundEditSession();
	const mr::editor::TextDocument *document = nullptr;
	std::size_t start = 0;
	std::size_t end = 0;
	if (session) {
		if (session->lastSearchValid) document = &session->document;
		start = session->lastSearchStart;
		end = session->lastSearchEnd;
	} else if (mrvmRuntimeStateInt("lastSearch", "valid") != 0) {
		MREditWindow *win = findEditWindowByBufferId(mrvmRuntimeStateInt("lastSearch", "bufferId"));
		MRFileEditor *editor = win ? win->getEditor() : nullptr;
		if (editor) document = &editor->bufferModel().document();
		start = mrvmRuntimeStateSize("lastSearch", "start");
		end = mrvmRuntimeStateSize("lastSearch", "end");
	}
	if (!document || end < start || end > document->length())
		return variable == MRVMSystemVariable::FoundStr || variable == MRVMSystemVariable::SearchFile ? mrvmMakeString("") : mrvmMakeInt(0);
	if (variable == MRVMSystemVariable::SearchFile) return mrvmMakeString(session ? session->fileName : mrvmRuntimeStateString("lastSearch", "fileName"));
	if (variable == MRVMSystemVariable::FoundStr) return mrvmMakeString(document->rangeText({start, end}));
	if (variable == MRVMSystemVariable::FoundX) {
		const std::size_t lf = findDocumentByte(*document, start, '\n', 1, true);
		return mrvmMakeInt(static_cast<int>(lf == std::string::npos ? start + 1 : start - lf));
	}
	std::size_t line = 1;
	for (std::size_t i = 0; start > 0 && i < document->pieceCount(); ++i) {
		const auto piece = document->pieceChunk(i);
		const std::size_t bytes = std::min(piece.length, start);
		line += std::count(piece.data, piece.data + bytes, '\n');
		start -= bytes;
	}
	return mrvmMakeInt(static_cast<int>(line));
}

Value loadCurrentFileState(const std::string &key) {
	MREditWindow *win = activeMacroEditWindow();
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (key == "FIRST_SAVE") {
		if (win != nullptr) return mrvmMakeInt(win->hasBeenSavedInSession() ? 1 : 0);
		return mrvmMakeInt(session != nullptr && session->firstSave ? 1 : 0);
	}
	if (key == "BUFFER_ID") {
		if (win != nullptr) return mrvmMakeInt(win->bufferId());
		if (session != nullptr) return mrvmMakeInt(session->bufferId);
		return mrvmMakeInt(0);
	}
	if (key == "TMP_FILE") {
		if (win != nullptr) return mrvmMakeInt(win->isTemporaryFile() ? 1 : 0);
		return mrvmMakeInt(session != nullptr && session->temporaryFile ? 1 : 0);
	}
	if (key == "TMP_FILE_NAME") {
		if (win != nullptr) return mrvmMakeString(win->temporaryFileName());
		if (session != nullptr) return mrvmMakeString(session->temporaryFileName);
		return mrvmMakeString("");
	}
	if (key == "FILE_CHANGED") {
		if (win != nullptr) return mrvmMakeInt(win->isFileChanged() ? 1 : 0);
		return mrvmMakeInt(session != nullptr && session->fileChanged ? 1 : 0);
	}
	if (key == "FILE_NAME") {
		if (win != nullptr) return mrvmMakeString(win->currentFileName());
		if (session != nullptr) return mrvmMakeString(session->fileName);
		return mrvmMakeString("");
	}
	if (key == "CUR_FILE_ATTR") {
		int attr = 0;
		std::string path = win != nullptr ? std::string(win->currentFileName()) : (session != nullptr ? session->fileName : std::string());
		if (!mrvmReadFileMetadata(path, &attr, nullptr, nullptr)) return mrvmMakeInt(0);
		return mrvmMakeInt(attr);
	}
	if (key == "CUR_FILE_SIZE") {
		int size = 0;
		std::string path = win != nullptr ? std::string(win->currentFileName()) : (session != nullptr ? session->fileName : std::string());
		if (!mrvmReadFileMetadata(path, nullptr, &size, nullptr)) return mrvmMakeInt(0);
		return mrvmMakeInt(size);
	}
	if (key == "READ_ONLY") {
		if (win != nullptr) return mrvmMakeInt(win->isReadOnly() ? 1 : 0);
		return mrvmMakeInt(0);
	}
	return mrvmMakeInt(0);
}

std::string snapshotEditorText(MRFileEditor *editor) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor != nullptr) return editor->snapshotText();
	return session != nullptr ? session->document.text() : std::string();
}

namespace {
// Visit each possible match start once. The extra bytes at a window's
// right edge permit matches across piece boundaries in either direction.
std::size_t findLiteral(const mr::editor::TextDocument &document, std::size_t first, std::size_t last,
                        const std::string &needle, bool ignoreCase, bool backward) {
	const std::string query = ignoreCase ? mrvmUpperKey(needle) : needle;
	const std::size_t batch = std::max<std::size_t>(64 * 1024, query.size());
	std::size_t edge;
	std::size_t index = document.pieceIndexAt(backward ? last : first, edge);
	std::string scratch;
	std::array<char, 256> upper;
	const bool useTable = ignoreCase && last - first > 1024;
	if (useTable) {
		for (int i = 0; i < 256; ++i) upper[i] = static_cast<char>(std::toupper(i));
	}
	while (first <= last) {
		const std::size_t span = std::min(batch - 1, last - first);
		const std::size_t start = backward ? last - span : first;
		const std::size_t bytes = span + query.size();
		while (backward && edge > start) edge -= document.pieceChunk(--index).length;
		auto piece = document.pieceChunk(index);
		while (start >= edge + piece.length) {
			edge += piece.length;
			piece = document.pieceChunk(++index);
		}
		std::string_view window;
		if (bytes <= piece.length - (start - edge)) {
			window = std::string_view(piece.data + (start - edge), bytes);
		} else {
			scratch.assign(piece.data + (start - edge), piece.length - (start - edge));
			for (std::size_t i = index + 1; scratch.size() < bytes; ++i) {
				const auto next = document.pieceChunk(i);
				scratch.append(next.data, std::min(bytes - scratch.size(), next.length));
			}
			window = scratch;
		}
		if (ignoreCase) {
			if (window.data() != scratch.data()) scratch.assign(window);
			if (useTable) {
				for (char &ch : scratch) ch = upper[static_cast<unsigned char>(ch)];
			} else {
				for (char &ch : scratch) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
			}
			window = scratch;
		}
		const std::size_t found = backward ? window.rfind(query) : window.find(query);
		if (found != std::string_view::npos) return start + found;
		if (span == last - first) break;
		if (backward) last = start - 1;
		else first += span + 1;
	}
	return std::string::npos;
}

bool searchDocument(MRFileEditor *editor, const std::string &needle, int numLines, bool ignoreCase, bool backward,
                    std::size_t &matchStart, std::size_t &matchEnd) {
	matchStart = matchEnd = 0;
	const BackgroundEditSession *session = currentBackgroundEditSession();
	if (needle.empty() || (!editor && !session)) return false;
	const auto &document = editor ? editor->bufferModel().document() : session->document;
	if (needle.size() > document.length()) return false;
	const std::size_t cursor = document.clampOffset(editor ? editor->cursorOffset() : session->cursorOffset);
	const std::size_t lf = numLines > 0 ? findDocumentByte(document, cursor, '\n', numLines, backward) : std::string::npos;
	const std::size_t first = backward ? (lf == std::string::npos ? 0 : lf + 1) : cursor;
	const std::size_t end = !backward && lf != std::string::npos ? lf : document.length();
	if (end - first < needle.size()) return false;
	const std::size_t last = backward ? std::min(cursor, end - needle.size()) : end - needle.size();
	const std::size_t found = findLiteral(document, first, last, needle, ignoreCase, backward);
	if (found == std::string::npos) return false;
	matchStart = found;
	matchEnd = found + needle.size();
	return true;
}
} // namespace

bool searchEditorForward(MRFileEditor *editor, const std::string &needle, int numLines, bool ignoreCase, std::size_t &matchStart, std::size_t &matchEnd) {
	return searchDocument(editor, needle, numLines, ignoreCase, false, matchStart, matchEnd);
}

bool searchEditorBackward(MRFileEditor *editor, const std::string &needle, int numLines, bool ignoreCase, std::size_t &matchStart, std::size_t &matchEnd) {
	return searchDocument(editor, needle, numLines, ignoreCase, true, matchStart, matchEnd);
}

bool replaceLastSearch(MRFileEditor *editor, const std::string &replacement) {
	MREditWindow *win = mrvm_runtime::macroEditorCommandWindow();
	const char *fileName;
	const int bufferId = mrvmRuntimeStateInt("lastSearch", "bufferId");
	const std::size_t searchStart = mrvmRuntimeStateSize("lastSearch", "start");
	const std::size_t searchEnd = mrvmRuntimeStateSize("lastSearch", "end");
	const std::size_t searchCursor = mrvmRuntimeStateSize("lastSearch", "cursor");
	if (editor == nullptr || mrvmRuntimeStateInt("lastSearch", "valid") == 0) return false;
	if (win == nullptr || bufferId != win->bufferId()) return false;
	fileName = win->currentFileName();
	if (mrvmRuntimeStateString("lastSearch", "fileName") != std::string(fileName != nullptr ? fileName : "")) return false;
	if (editor->cursorOffset() != searchCursor) return false;
	if (searchEnd < searchStart || searchEnd > editor->bufferLength()) return false;

	if (!editor->replaceRangeAndSelect(static_cast<uint>(searchStart), static_cast<uint>(searchEnd), replacement.c_str(), static_cast<uint>(replacement.size()))) return false;

	mrvmUiReplaceWindowLastSearch(win, fileName, false, searchStart, searchStart + replacement.size(), searchStart);
	return true;
}

bool replaceLastSearchBackground(const std::string &replacement) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (session == nullptr || !session->lastSearchValid) return false;
	if (session->cursorOffset != session->lastSearchCursor) return false;
	if (session->lastSearchEnd < session->lastSearchStart || session->lastSearchEnd > session->document.length()) return false;
	if (!backgroundReplaceRange(mr::editor::Range(session->lastSearchStart, session->lastSearchEnd), replacement, session->lastSearchStart)) return false;

	session->lastSearchEnd = session->lastSearchStart + replacement.size();
	session->lastSearchCursor = session->lastSearchStart;
	session->lastSearchValid = false;
	return true;
}

bool backgroundReplaceRange(const mr::editor::Range &range, const std::string &text, std::size_t cursorPos) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (session == nullptr) return false;
	session->transaction.replace(range, text);
	session->document.replace(range, text);
	session->cursorOffset = std::min(cursorPos, session->document.length());
	session->fileChanged = true;
	session->clearSelection();
	session->clearLastSearch();
	return true;
}

bool backgroundSetCursor(std::size_t target) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (session == nullptr) return false;
	session->cursorOffset = session->document.clampOffset(target);
	session->clearSelection();
	session->clearLastSearch();
	return true;
}

std::size_t backgroundCharPtrOffset(std::size_t lineStart, int column) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	std::size_t pos;
	std::size_t lineEnd;
	int target;

	if (session == nullptr) return 0;
	pos = session->document.lineStart(lineStart);
	lineEnd = session->document.lineEnd(pos);
	target = std::max(column, 0);
	while (pos < lineEnd && target > 0) {
		++pos;
		--target;
	}
	return pos;
}

std::size_t backgroundLineMoveOffset(std::size_t offset, int delta) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	std::size_t targetLine;
	std::size_t currentLine;
	std::size_t targetLineStart;
	int visualColumn;

	if (session == nullptr) return 0;
	currentLine = session->document.lineIndex(offset);
	visualColumn = static_cast<int>(session->document.column(offset));
	if (delta < 0) {
		std::size_t distance = static_cast<std::size_t>(-delta);
		targetLine = currentLine > distance ? currentLine - distance : 0;
	} else {
		targetLine = currentLine + static_cast<std::size_t>(delta);
	}
	targetLineStart = session->document.lineStartByIndex(targetLine);
	return backgroundCharPtrOffset(targetLineStart, visualColumn);
}

std::size_t backgroundPrevWordOffset(std::size_t offset) {
	const BackgroundEditSession *session = currentBackgroundEditSession();
	return session ? MRFileEditor::prevWordOffset(session->document, offset) : 0;
}

std::size_t backgroundNextWordOffset(std::size_t offset) {
	const BackgroundEditSession *session = currentBackgroundEditSession();
	return session ? MRFileEditor::nextWordOffset(session->document, offset) : 0;
}

Value currentEditorCharValue() {
	MRFileEditor *editor = currentEditor();
	uint lineEnd;
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor == nullptr) {
		if (session == nullptr) return mrvmMakeChar(static_cast<char>(255));
		lineEnd = static_cast<uint>(session->document.lineEnd(session->cursorOffset));
		if (session->cursorOffset >= session->document.length() || session->cursorOffset >= lineEnd) return mrvmMakeChar(static_cast<char>(255));
		return mrvmMakeChar(session->document.charAt(session->cursorOffset));
	}
	lineEnd = editor->lineEndOffset(editor->cursorOffset());
	if (editor->cursorOffset() >= editor->bufferLength() || editor->cursorOffset() >= lineEnd) return mrvmMakeChar(static_cast<char>(255));
	return mrvmMakeChar(editor->charAtOffset(editor->cursorOffset()));
}

bool isVirtualChar(char c) {
	return static_cast<unsigned char>(c) == 255;
}

int nextResolvedTabDisplayColumn(const MREditSetupSettings &settings, int col) {
	return resolvedEditFormatTabDisplayColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, col);
}

std::string expandTabsString(const std::string &value, bool toVirtuals) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
	std::string out;
	int col = 1;
	out.reserve(value.size());
	for (char i : value) {
		unsigned char ch = static_cast<unsigned char>(i);
		if (ch == '	') {
			int next = nextResolvedTabDisplayColumn(settings, col);
			int width = next - col;
			if (toVirtuals) {
				out.push_back('	');
				for (int n = 1; n < width; ++n)
					out.push_back(static_cast<char>(255));
			} else {
				for (int n = 0; n < width; ++n)
					out.push_back(' ');
			}
			col = next;
		} else {
			out.push_back(i);
			if (ch == '\n' || ch == '\r') col = 1;
			else
				++col;
		}
	}
	mrvmEnforceStringLength(out);
	return out;
}

std::string tabsToSpacesString(const std::string &value) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
	std::string out;
	int col = 1;
	out.reserve(value.size());
	for (std::string::size_type i = 0; i < value.size(); ++i) {
		unsigned char ch = static_cast<unsigned char>(value[i]);
		if (ch == '	') {
			int next = nextResolvedTabDisplayColumn(settings, col);
			int width = next - col;
			for (int n = 0; n < width; ++n)
				out.push_back(' ');
			col = next;
			while (i + 1 < value.size() && isVirtualChar(value[i + 1]))
				++i;
		} else if (isVirtualChar(value[i])) {
			out.push_back(' ');
			++col;
		} else {
			out.push_back(value[i]);
			if (ch == '\n' || ch == '\r') col = 1;
			else
				++col;
		}
	}
	mrvmEnforceStringLength(out);
	return out;
}

int expandedTabsAdjustedIndex(const std::string &value, int index) {
	const MREditSetupSettings settings = configuredEditSetupSettings();
	int sourcePos = 1;
	int mappedPos = 1;
	int col = 1;
	int clampedIndex = std::max(1, std::min(index, 255));

	for (char i : value) {
		unsigned char ch = static_cast<unsigned char>(i);
		if (sourcePos >= clampedIndex) break;
		if (ch == '\t') {
			int next = nextResolvedTabDisplayColumn(settings, col);
			mappedPos += next - col;
			col = next;
		} else {
			++mappedPos;
			if (ch == '\n' || ch == '\r') col = 1;
			else
				++col;
		}
		++sourcePos;
	}
	if (clampedIndex > sourcePos) mappedPos += clampedIndex - sourcePos;
	return std::max(1, std::min(mappedPos, 255));
}

int currentEditorIndentLevel() {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (session != nullptr) return session->indentLevel;
	MREditWindow *win = mrvm_runtime::macroEditorCommandWindow();
	return win != nullptr ? win->indentLevel() : 1;
}

bool setCurrentEditorIndentLevel(int level) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (session != nullptr) {
		if (level < 1) level = 1;
		if (level > 254) level = 254;
		session->indentLevel = level;
		return true;
	}
	MREditWindow *win = mrvm_runtime::macroEditorCommandWindow();
	if (win == nullptr) return false;
	win->setIndentLevel(level);
	return true;
}

bool currentEditorInsertMode() {
	MRFileEditor *editor = currentEditor();
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor != nullptr) return editor->insertModeEnabled();
	if (session != nullptr) return session->insertMode;
	return true;
}

bool setCurrentEditorInsertMode(bool on) {
	MRFileEditor *editor = currentEditor();
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor != nullptr) {
		editor->setInsertModeEnabled(on);
		return true;
	}
	if (session == nullptr) return false;
	session->insertMode = on;
	return true;
}

std::string currentEditorLineText(MRFileEditor *editor) {
	if (editor != nullptr) return editor->lineTextAtOffset(editor->cursorOffset());
	BackgroundEditSession *session = currentBackgroundEditSession();
	return session != nullptr ? session->document.lineText(session->cursorOffset) : std::string();
}

static bool matchesWordDelimiter(const mr::editor::TextDocument &document, std::size_t index, const char *data, std::size_t available,
                                 std::size_t length, const std::string &delimiters) {
	if (available >= length) return delimiters.find(data, 0, length) != std::string::npos;
	// A delimiter may span original and add-buffer pieces.
	char bytes[4];
	std::memcpy(bytes, data, available);
	while (available < length && ++index < document.pieceCount()) {
		const auto next = document.pieceChunk(index);
		const auto n = std::min(next.length, length - available);
		std::memcpy(bytes + available, next.data, n);
		available += n;
	}
	return available == length && delimiters.find(bytes, 0, length) != std::string::npos;
}

std::string currentEditorWord(MRFileEditor *editor, const std::string &delimiters) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor == nullptr && session == nullptr) return {};
	const auto &document = editor != nullptr ? editor->bufferModel().document() : session->document;
	std::array<unsigned char, 256> widths{};
	widths['\r'] = widths['\n'] = 1;
	for (std::size_t i = 0; i < delimiters.size();) {
		const char *p = delimiters.data() + i;
		const auto lead = static_cast<unsigned char>(*p);
		unsigned char width = 1;
		if (lead >= 0x80 && g_utf8_get_char_validated(p, delimiters.size() - i) <= 0x10ffff)
			width = static_cast<unsigned char>(g_utf8_next_char(p) - p);
		widths[lead] = width;
		i += width;
	}

	// Keep one byte beyond the VM limit to report overflow after advancing to the delimiter.
	constexpr std::size_t overflowLength = 255;
	std::string out;
	std::size_t pos = currentEditorCursorOffset(editor);
	std::size_t base = 0;
	const std::size_t count = document.pieceCount();
	for (std::size_t i = document.pieceIndexAt(pos, base); i < count; ++i) {
		const auto piece = document.pieceChunk(i);
		const std::size_t local = pos - base;
		base += piece.length;
		if (local >= piece.length) continue;
		const char *start = piece.data + local;
		const char *end = piece.data + piece.length;
		const char *p = start;
		while (p < end) {
			const auto width = widths[static_cast<unsigned char>(*p)];
			if (width == 1 || (width > 1 && matchesWordDelimiter(document, i, p, end - p, width, delimiters))) break;
			++p;
		}
		const std::size_t n = p - start;
		out.append(start, std::min(n, overflowLength - out.size()));
		pos += n;
		if (p < end) break;
	}
	if (editor != nullptr) {
		editor->setCursorOffset(pos, 0);
		editor->revealCursor(True);
	} else {
		session->cursorOffset = pos;
		session->clearSelection();
	}
	mrvmEnforceStringLength(out);
	return out;
}

bool insertEditorText(MRFileEditor *editor, const std::string &text) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor != nullptr) return editor->insertBufferText(text);
	if (session == nullptr) return false;

	std::size_t start = session->cursorOffset;
	std::size_t end = start;
	if (session->hasSelection()) {
		start = session->selectionStart;
		end = session->selectionEnd;
	} else if (!session->insertMode) {
		std::size_t lineEnd = session->document.lineEnd(start);
		end = std::min(lineEnd, start + text.size());
	}
	return backgroundReplaceRange(mr::editor::Range(start, end), text, start + text.size());
}

bool replaceEditorLine(MRFileEditor *editor, const std::string &text) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor != nullptr) return editor->replaceCurrentLineText(text);
	if (session == nullptr) return false;
	std::size_t start = session->document.lineStart(session->cursorOffset);
	std::size_t end = session->document.lineEnd(session->cursorOffset);
	return backgroundReplaceRange(mr::editor::Range(start, end), text, start);
}

bool wordWrapEditorLine(MRFileEditor *editor) {
	MREditSetupSettings settings = configuredEditSetupSettings();
	std::string normalized;
	int leftMargin = settings.leftMargin;
	int rightMargin = settings.rightMargin;

	if (!normalizeEditFormatLine(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, normalized, &leftMargin, &rightMargin, nullptr)) {
		leftMargin = settings.leftMargin > 0 ? settings.leftMargin : 1;
		rightMargin = settings.rightMargin > 0 ? settings.rightMargin : 78;
	}

	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor != nullptr) {
		return editor->formatParagraph(leftMargin, rightMargin);
	}

	if (session == nullptr) return false;

	// In background sessions, WORD_WRAP_LINE is technically supported
	// but it is extremely complex to reimplement paragraph reformatting correctly via BackgroundEditSession methods.
	// For background safety we just break the current line if it's too long as a fallback.
	std::size_t cursor = session->cursorOffset;
	std::size_t start = session->document.lineStart(cursor);
	std::string line = session->document.lineText(cursor);

	if (line.length() <= static_cast<std::size_t>(rightMargin)) return true;

	std::size_t breakPos = static_cast<std::size_t>(rightMargin);
	while (breakPos > 0 && line[breakPos] != ' ' && line[breakPos] != '\t')
		breakPos--;

	if (breakPos == 0) breakPos = static_cast<std::size_t>(rightMargin);

	if (breakPos < line.length() && (line[breakPos] == ' ' || line[breakPos] == '\t')) {
		backgroundReplaceRange(mr::editor::Range(start + breakPos, start + breakPos + 1), "\n", start + breakPos + 1);
	} else {
		backgroundReplaceRange(mr::editor::Range(start + breakPos, start + breakPos), "\n", start + breakPos + 1);
	}

	return true;
}

std::size_t prevCharOffsetFallback(const mr::editor::TextDocument &document, std::size_t pos) {
	if (pos == 0) return 0;
	if (pos > 1 && document.charAt(pos - 2) == '\r' && document.charAt(pos - 1) == '\n') return pos - 2;

	std::size_t step = 1;
	char lastChar = document.charAt(pos - 1);

	if ((lastChar & 0x80) == 0) {
		step = 1;
	} else if ((lastChar & 0xC0) == 0x80) {
		std::size_t maxCheck = std::min<std::size_t>(pos, 4);
		step = 1;
		for (std::size_t i = 1; i < maxCheck; ++i) {
			char ch = document.charAt(pos - 1 - i);
			if ((ch & 0xC0) != 0x80) {
				step = i + 1;
				break;
			}
		}
	}

	return pos - std::max<std::size_t>(step, 1);
}

bool backspaceEditor(MRFileEditor *editor) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	bool insertMode = currentEditorInsertMode();

	if (editor != nullptr) {
		if (editor->freeCursorMovementEnabled() && !editor->hasTextSelection() && editor->displayedCursorColumn() > editor->actualCursorVisualColumn(editor->cursorOffset())) {
			editor->setCursorOffsetAtVisualColumn(editor->cursorOffset(), editor->displayedCursorColumn() - 1, true);
			return true;
		}
		std::size_t offset = editor->cursorOffset();
		std::size_t lineStart = editor->lineStartOffset(offset);
		if (offset == 0) return true;
		if (insertMode) {
			editor->setCursorOffset(editor->prevCharOffset(offset), 0);
			editor->deleteCharsAtCursor(1);
		} else {
			if (offset > lineStart) {
				editor->setCursorOffset(editor->prevCharOffset(offset), 0);
				editor->deleteCharsAtCursor(1);
				editor->insertBufferText(" ");
				editor->setCursorOffset(editor->prevCharOffset(editor->cursorOffset()), 0);
			} else {
				editor->setCursorOffset(editor->prevCharOffset(offset), 0);
			}
		}
		return true;
	}

	if (session == nullptr) return false;

	std::size_t offset = session->cursorOffset;
	std::size_t lineStart = session->document.lineStart(offset);
	if (offset == 0) return true;

	std::size_t target = prevCharOffsetFallback(session->document, offset);

	if (insertMode) {
		backgroundReplaceRange(mr::editor::Range(target, offset), std::string(), target);
	} else {
		if (offset > lineStart) {
			backgroundReplaceRange(mr::editor::Range(target, offset), " ", target);
		} else {
			backgroundSetCursor(target);
		}
	}
	return true;
}

bool deleteEditorChars(MRFileEditor *editor, int count) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor != nullptr) return editor->deleteCharsAtCursor(count);
	if (session == nullptr) return false;
	if (count <= 0) return true;
	std::size_t start = session->cursorOffset;
	std::size_t end = std::min(session->document.length(), start + static_cast<std::size_t>(count));
	return backgroundReplaceRange(mr::editor::Range(start, end), std::string(), start);
}

bool deleteEditorLine(MRFileEditor *editor) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor != nullptr) return editor->deleteCurrentLineText();
	if (session == nullptr) return false;
	std::size_t start = session->document.lineStart(session->cursorOffset);
	std::size_t end = session->document.nextLine(session->cursorOffset);
	return backgroundReplaceRange(mr::editor::Range(start, end), std::string(), start);
}

int currentEditorColumn(MRFileEditor *editor) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor == nullptr) return session != nullptr ? static_cast<int>(session->document.column(session->cursorOffset) + 1) : 1;
	if (editor->freeCursorMovementEnabled()) return editor->currentColumnNumber();
	return editor->charColumn(editor->cursorOffset(), editor->cursorOffset()) + 1;
}

bool currentUiCursorPosition(int &x, int &y) {
	MRFileEditor *editor = currentEditor();
	if (editor != nullptr) {
		TRect viewport = editor->visibleTextViewportBounds();
		TPoint local = {static_cast<short>(viewport.a.x + editor->currentViewColumn() - 1), static_cast<short>(viewport.a.y + editor->currentViewRow() - 1)};
		TPoint point = editor->makeGlobal(local);
		x = point.x + 1;
		y = point.y + 1;
		return true;
	}
	if (TApplication *app = dynamic_cast<TApplication *>(TProgram::application); app != nullptr) {
		x = app->cursor.x + 1;
		y = app->cursor.y + 1;
		return true;
	}
	x = 0;
	y = 0;
	return false;
}

int currentEditorLineNumber(MRFileEditor *editor) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor == nullptr) return session != nullptr ? static_cast<int>(session->document.lineIndex(session->cursorOffset) + 1) : 1;
	return editor->currentLineNumber();
}

std::size_t currentEditorCursorOffset(MRFileEditor *editor) {
	BackgroundEditSession *session = currentBackgroundEditSession();
	if (editor != nullptr) return editor->cursorOffset();
	return session != nullptr ? session->cursorOffset : 0;
}

} // namespace mrvm_runtime
