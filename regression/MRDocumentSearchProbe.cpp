#include "mrmac/vm/MRVMRuntimeInternal.hpp"
#include "mrmac/vm/MRVMSystemVariables.hpp"
#include "ui/MREditWindow.hpp"

#include <iostream>
#include <string>

namespace {

bool checkWord(MRFileEditor *editor, mr::editor::TextDocument &document) {
	// The delimiter shares its first UTF-8 byte with both ö and ß.
	const std::string word = "Größe";
	const std::string delimiter = "ä";
	document.setText("\r\n\t" + word + delimiter + "rest");
	const std::size_t stop = 3 + word.size();
	document.replace({1, 2}, "\n");
	document.replace({stop + 1, stop + 2}, delimiter.substr(1));
	using namespace mrvm_runtime;
	if (!gotoEditorLine(editor, 2) || !moveEditorFirstWord(editor)) return false;
	if (currentEditorWord(editor, " " + delimiter) != word || currentEditorCursorOffset(editor) != stop) return false;
	return currentEditorWord(editor, delimiter).empty() && currentEditorCursorOffset(editor) == stop;
}

bool checkSearch(BackgroundEditSession &session) {
	// Split both the CRLF and the match. The match straddles a 64 KiB
	// search boundary from either end of the document.
	const std::string needle = "Needle";
	const std::size_t at = 65534;
	const std::string prefix = "\r\nä\t\r";
	std::string text(at - prefix.size(), 'x');
	text += prefix + needle;
	text.append(65536, 'x');
	session.document.setText(text);
	const std::size_t lf = at - prefix.size() + 1;
	session.document.replace({lf, lf + 1}, "\n");
	session.document.replace({at + 1, at + 4}, "eed");

	std::size_t start = 0, end = 0;
	if (mrvm_runtime::searchEditorForward(nullptr, needle, 1, false, start, end)) return false;
	if (!mrvm_runtime::searchEditorForward(nullptr, needle, 2, false, start, end) || start != at || end != at + needle.size()) return false;
	session.cursorOffset = text.size();
	if (!mrvm_runtime::searchEditorBackward(nullptr, "nEEDLE", 1, true, start, end) || start != at || end != at + needle.size()) return false;

	// MRMac counts bytes after LF. The tab and isolated CR each count once.
	session.lastSearchValid = true;
	session.lastSearchStart = start;
	session.lastSearchEnd = end;
	bool handled = false;
	if (MRVMSystemVariables::load("FOUND_X", handled).i != 5 || !handled) return false;
	if (MRVMSystemVariables::load("FOUND_Y", handled).i != 2 || !handled) return false;
	if (MRVMSystemVariables::load("FOUND_STR", handled).s != needle || !handled) return false;
	session.lastSearchEnd = text.size() + 1;
	return MRVMSystemVariables::load("FOUND_X", handled).i == 0 && handled;
}

} // namespace

int main() {
	BackgroundEditSession session;
	g_backgroundEditSession = &session;
	const bool search = checkSearch(session);
	const bool background = checkWord(nullptr, session.document);
	g_backgroundEditSession = nullptr;
	MREditWindow window(TRect(0, 0, 80, 25), "Word", 1);
	MRFileEditor *editor = window.getEditor();
	const bool foreground = checkWord(editor, editor->bufferModel().document());
	if (!search) std::cerr << "MRMac search across document pieces failed.\n";
	if (!background || !foreground) std::cerr << "MRMac UTF-8 word or delimiter across document pieces failed.\n";
	return search && background && foreground ? 0 : 1;
}
