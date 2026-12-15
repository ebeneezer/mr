#include "ui/MREditWindow.hpp"
#include "app/MRCommands.hpp"
#include "config/settings/MRSettingsRuntime.hpp"

#include <clocale>
#include <cwchar>
#include <iostream>
#include <string>

namespace {

bool checkRectangle(MREditWindow &window, int first, int last, int left, int width) {
	window.refreshBlockVisual();
	return window.blockStatus() == MREditWindow::bmColumn && window.blockLine1() == first && window.blockLine2() == last &&
	       window.blockCol1() == left && window.blockCol2() == left + width;
}

bool checkColumnEdits(const std::string &eol) {
	MREditWindow window(TRect(0, 0, 80, 25), "Columns", 1);
	MRFileEditor &editor = *window.getEditor();
	const std::string prefix = "first" + eol;
	const std::string tail = eol + "xy" + eol + "last";
	const std::string text = prefix + "123abcde!" + tail;
	editor.bufferModel().setText(text);
	editor.setInsertModeEnabled(true);
	const unsigned start = static_cast<unsigned>(prefix.size()) + 3;

	// A reversed single row has positive width. Move one cell into itself.
	window.applyCommittedBlockState(MREditWindow::bmColumn, false, start + 5, start, 8, 3);
	editor.setCursorOffset(start + 1);
	if (!window.moveBlock() || editor.snapshotText() != prefix + "123!abcde" + tail || !checkRectangle(window, 2, 2, 5, 5)) return false;
	editor.setCursorOffset(text.size());
	if (!window.copyBlock() || editor.snapshotText() != prefix + "123!abcde" + tail + "abcde" || !checkRectangle(window, 4, 4, 5, 5)) return false;
	// Removing a preceding break must move the real last row up.
	if (!editor.replaceRangeAndSelect(5, prefix.size(), "", 0) || !checkRectangle(window, 3, 3, 5, 5)) return false;
	if (!editor.revertUndoSuffix(0) || editor.snapshotText() != text) return false;

	// The second row ends before the first selected column.
	window.applyCommittedBlockState(MREditWindow::bmColumn, false, start, static_cast<unsigned>(text.find("xy") + 2), 3, 8);
	editor.setCursorOffset(start + 1);
	return window.moveBlock() && editor.snapshotText() == prefix + "123!abcde" + tail && checkRectangle(window, 2, 3, 5, 5);
}

bool checkColumnNavigation() {
	MREditWindow window(TRect(0, 0, 80, 25), "Navigation", 1);
	MRFileEditor &editor = *window.getEditor();
	auto &document = editor.bufferModel().document();
	const std::string text = "abc_def\r\n1234567äe\u0301\txyz";
	document.setText(text);
	for (int pass = 0; pass < 2; ++pass) {
		if (pass == 1) {
			// Split a word, CRLF and both UTF-8 sequences across pieces.
			for (std::size_t pos : {3, 8, 17, 20}) {
				document.replace({pos, pos + 1}, "?");
				document.replace({pos, pos + 1}, text.substr(pos, 1));
			}
		}
		if (editor.nextWordOffset(0) != 9 || editor.prevWordOffset(9) != 0 ||
		    editor.nextCharOffset(7) != 9 || editor.prevCharOffset(9) != 7 ||
		    editor.nextCharOffset(16) != 18 || editor.prevCharOffset(18) != 16) return false;
		// A byte inside ä stays at its left edge. The accent follows e.
		if (editor.charColumn(9, 17) != 7 || editor.charPtrOffset(9, 9) != 21) return false;
		const int tabEnd = editor.charColumn(9, 22);
		if (tabEnd <= 9 || editor.charPtrOffset(9, tabEnd - 1) != 21 || editor.charPtrOffset(9, tabEnd) != 22) return false;
	}
	const std::string first = "Größe", second = "Cafe\u0301ine", last = "漢字";
	const std::string words = "  " + first + "\r\n" + second + "🙂" + last;
	const std::size_t middle = words.find(second);
	const std::size_t finalStart = words.find(last);
	for (int pass = 0; pass < 2; ++pass) {
		if (pass == 0) document.setText(words);
		else {
			// Every byte comes from a separate, non-contiguous add-buffer piece.
			document.setText("");
			for (std::size_t i = words.size(); i > 0; --i) document.insert(0, std::string_view(words).substr(i - 1, 1));
		}
		if (editor.nextWordOffset(2) != middle || editor.prevWordOffset(middle) != 2 ||
		    editor.nextWordOffset(middle) != finalStart || editor.prevWordOffset(finalStart) != middle) return false;
		if (editor.prevWordOffset(2) != 2 || editor.nextWordOffset(finalStart) != finalStart ||
		    editor.prevWordOffset(2, true) != 0 || editor.nextWordOffset(finalStart, true) != words.size()) return false;
		editor.setCursorOffset(words.find("ß"));
		std::size_t start, end;
		if (!editor.currentWordRange(start, end) || start != 2 || end != 2 + first.size()) return false;
	}
	return true;
}

bool checkUnicodeTransfer() {
	MREditWindow source(TRect(0, 0, 80, 25), "Source", 1);
	MREditWindow target(TRect(0, 0, 80, 25), "Target", 2);
	const std::string text = "xabc!\r\nxäbc!\nxabe\u0301!";
	source.getEditor()->bufferModel().setText(text);
	// Keep the first CR and LF in different pieces during source removal.
	source.getEditor()->bufferModel().document().replace({6, 7}, "\n");
	target.getEditor()->bufferModel().setText("a\nb\nc");
	target.getEditor()->setInsertModeEnabled(true);
	source.applyCommittedBlockState(MREditWindow::bmColumn, false, 1, static_cast<unsigned>(text.size() - 1), 1, 4);
	target.getEditor()->setCursorOffset(1);
	const std::string inserted = "aabc\nbäbc\ncabe\u0301";
	if (!source.copyBlockTo(target) || !checkRectangle(target, 1, 3, 2, 3) ||
	    target.getEditor()->snapshotText() != inserted || source.getEditor()->snapshotText() != text) return false;
	if (!target.getEditor()->revertUndoSuffix(0)) return false;
	target.getEditor()->setCursorOffset(1);
	if (!source.moveBlockTo(target) || !checkRectangle(target, 1, 3, 2, 3) ||
	    target.getEditor()->snapshotText() != inserted || source.getEditor()->snapshotText() != "x!\r\nx!\nx!") return false;
	return source.getEditor()->revertUndoSuffix(0) && source.getEditor()->snapshotText() == text &&
	       target.getEditor()->revertUndoSuffix(0) && target.getEditor()->snapshotText() == "a\nb\nc";
}

void sendCommand(MRFileEditor &editor, ushort command) {
	TEvent event{};
	event.what = evCommand;
	event.message.command = command;
	editor.handleEvent(event);
}

bool checkMarkedTarget(int from, int to, bool move) {
	MREditWindow source(TRect(0, 0, 80, 25), "Source", 1);
	MREditWindow target(TRect(0, 0, 80, 25), "Target", 2);
	MRFileEditor &src = *source.getEditor();
	MRFileEditor &dst = *target.getEditor();
	const std::string original = "head\r\n12345\nend";
	src.bufferModel().setText("abc\nsource");
	dst.bufferModel().setText(original);
	dst.setInsertModeEnabled(true);
	source.applyCommittedBlockState(from, false, 2, 1, 2, 1);
	target.applyCommittedBlockState(to, false, 10, 7, 4, 1);
	dst.setCursorOffset(8);
	if (!target.blockContainsPosition(8, 1, 2)) return false;
	if (!(move ? source.moveBlockTo(target) : source.copyBlockTo(target))) return false;

	const bool lines = from == MREditWindow::bmLine;
	const std::string inserted = lines ? "head\r\nabc\n12345\nend" : "head\r\n12b345\nend";
	const std::size_t first = lines ? 6 : 8;
	if (dst.snapshotText() != inserted || target.blockStatus() != from || dst.cursorOffset() != first) return false;
	const std::string afterSource = src.snapshotText();
	sendCommand(dst, cmMrEditUndo);
	if (dst.snapshotText() != original || dst.cursorOffset() != 8 || target.blockStatus() != to ||
	    target.blockAnchorPtr() != 10 || target.blockEffectiveEndPtr() != 7 ||
	    target.blockAnchorColumn() != 5 || target.blockEndColumn() != 2) return false;
	if (src.snapshotText() != afterSource || source.hasBlock() == move) return false;
	if (move) sendCommand(src, cmMrEditUndo);
	sendCommand(dst, cmMrEditRedo);
	return src.snapshotText() == "abc\nsource" && source.blockStatus() == from &&
	       source.blockAnchorColumn() == 3 && source.blockEndColumn() == 2 &&
	       dst.snapshotText() == inserted && target.blockStatus() == from && dst.cursorOffset() == first;
}

bool checkVirtualTarget() {
	if (!setConfiguredCursorBehaviour(MRCursorBehaviour::FreeMovement)) return false;
	MREditWindow source(TRect(0, 0, 80, 25), "Source", 1);
	MREditWindow target(TRect(0, 0, 80, 25), "Target", 2);
	MRFileEditor &dst = *target.getEditor();
	dst.refreshEditorSettingsSnapshot();
	dst.bufferModel().setText("ABC\r\nXYZ");
	dst.setInsertModeEnabled(true);
	source.getEditor()->bufferModel().setText("abc");
	source.applyCommittedBlockState(MREditWindow::bmStream, false, 1, 2);
	// Both the right edge and the free cursor are beyond the final text cell.
	target.applyCommittedBlockState(MREditWindow::bmColumn, false, 8, 1, 7, 1);
	dst.setCursorOffsetAtVisualColumn(8, 5);
	if (!target.blockContainsPosition(8, 1, 5) || !source.copyBlockTo(target)) return false;
	if (dst.snapshotText() != "ABC\r\nXYZ  b" || dst.cursorOffset() != 10) return false;
	sendCommand(dst, cmMrEditUndo);
	return dst.snapshotText() == "ABC\r\nXYZ" && checkRectangle(target, 1, 2, 2, 6) &&
	       dst.cursorOffset() == 8 && dst.displayedCursorColumn() == 5;
}

bool checkJoinedLineBreak() {
	MREditWindow source(TRect(0, 0, 80, 25), "Source", 1);
	MREditWindow target(TRect(0, 0, 80, 25), "Target", 2);
	MRFileEditor &dst = *target.getEditor();
	source.getEditor()->bufferModel().setText("\nx");
	source.applyCommittedBlockState(MREditWindow::bmStream, false, 0, 2);
	dst.bufferModel().setText("a\rb");
	dst.setInsertModeEnabled(true);
	dst.setCursorOffset(2);
	if (!source.copyBlockTo(target)) return false;
	// The LF belongs to the payload, but the cursor cannot split a CRLF.
	return dst.snapshotText() == "a\r\nxb" && target.blockAnchorPtr() == 2 && dst.cursorOffset() == 3;
}

}

int main() {
	if (!std::setlocale(LC_CTYPE, "") || wcwidth(L'\u0301') != 0) {
		std::cerr << "Run this probe in a UTF-8 locale with zero-width combining marks.\n";
		return 2;
	}
	if (!checkColumnNavigation()) {
		std::cerr << "Navigation across a column or piece boundary changed.\n";
		return 1;
	}
	if (!checkColumnEdits("\n") || !checkColumnEdits("\r\n") || !checkUnicodeTransfer() || !checkJoinedLineBreak()) {
		std::cerr << "Column transfer or its refreshed rectangle changed.\n";
		return 1;
	}
	for (int from : {MREditWindow::bmStream, MREditWindow::bmColumn, MREditWindow::bmLine}) {
		for (int to : {MREditWindow::bmStream, MREditWindow::bmColumn, MREditWindow::bmLine}) {
			if (!checkMarkedTarget(from, to, false) || !checkMarkedTarget(from, to, true)) {
				std::cerr << "Marked target transfer failed for " << from << " -> " << to << '\n';
				return 1;
			}
		}
	}
	if (!checkVirtualTarget()) {
		std::cerr << "The virtual cursor or column corner was lost at EOF.\n";
		return 1;
	}
	return 0;
}
