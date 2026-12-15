#include "../piecetable/MRTextDocument.hpp"

#include <iostream>
#include <string>

// Link with the three piecetable/MRTextDocument*.o objects.
int main() {
	using namespace mr::editor;

	// Prepend, extend and split the new prefix while keeping an old view alive.
	TextDocument prefixed("ab\r\ncd");
	prefixed.insert(0, "AB");
	prefixed.insert(2, "C");
	prefixed.insert(1, "x");
	prefixed.insert(prefixed.length(), "!");
	const ReadSnapshot withPrefix = prefixed.readSnapshot();
	prefixed.erase({1, 2});
	prefixed.erase({2, 4});
	if (prefixed.rangeText({1, 7}) != "Bb\r\ncd" || prefixed.charAt(5) != 'c' ||
	    prefixed.lineStartByIndex(1) != 5 || withPrefix.charAt(2) != 'B' ||
	    withPrefix.lineStart(7) != 0 || withPrefix.lineStart(8) != 8 || withPrefix.lineText(8) != "cd!") {
		std::cerr << "Prefix edits moved a byte or line in the live document or retained snapshot\n";
		return 1;
	}

	// Split a UTF-8 character and a CRLF across pieces, then change the live
	// document while a worker still holds the original snapshot.
	TextDocument edited("a\xc3\r\nb\nc\r");
	edited.insert(2, "\xa9");
	edited.insert(4, "\n");
	const ReadSnapshot saved = edited.readSnapshot();
	SnapshotLineReader reader(saved, 0);
	const std::string copied = edited.rangeText({5, 1});
	edited.erase(Range(0, edited.length()));
	if (copied != "\xc3\xa9\r\n" || !edited.rangeText({0, 5}).empty()) {
		std::cerr << "Copied selection lost bytes across pieces or changed after deletion\n";
		return 1;
	}
	if (saved.lineStartByIndex(1) != 5 || saved.lineStartByIndex(2) != 6 ||
	    saved.lineStartByIndex(3) != 8 || saved.lineStartByIndex(4) != 10) {
		std::cerr << "Line lookup counted a split CRLF twice or skipped an empty row\n";
		return 1;
	}
	if (reader.next() != "a\xc3\xa9" || reader.offset() != 5 ||
	    !reader.next().empty() || reader.offset() != 6 ||
	    reader.next() != "b" || reader.offset() != 8 ||
	    reader.next() != "c" || reader.offset() != 10 || !reader.next().empty()) {
		std::cerr << "Snapshot lines or byte offsets changed across piece boundaries\n";
		return 1;
	}

	// Shift three prefixes in one commit, including one across add-buffer
	// boundaries. A worker can still read the previous version.
	TextDocument block("  a\r\n  b\n    c");
	block.insert(6, " ");
	if (block.lineCount() != 3) return 1;
	const ReadSnapshot before = block.readSnapshot();
	StagedEditTransaction shift(before);
	shift.replace({10, 14}, "\t");
	shift.replace({5, 8}, "");
	shift.replace({0, 2}, "    ");
	if (!block.tryApply(shift).applied() || !block.tryApply(shift).conflicted() ||
	    block.text() != "    a\r\nb\n\tc" || block.rangeText({7, 99}) != "b\n\tc" ||
	    block.lineStartByIndex(1) != 7 || block.lineStartByIndex(2) != 9 ||
	    before.text() != "  a\r\n   b\n    c" || before.lineStartByIndex(2) != 10) {
		std::cerr << "Staged block edits changed the wrong version or line positions\n";
		return 1;
	}

	// A deletion can join CR and LF without removing either byte.
	TextDocument join("A\r  \nX\n  Y");
	if (join.lineCount() != 4) return 1;
	StagedEditTransaction trim(join.version());
	trim.replace({7, 9}, " ");
	trim.replace({2, 4}, "");
	if (!join.tryApply(trim).applied() || join.text() != "A\r\nX\n Y" ||
	    join.lineCount() != 3 || join.lineStartByIndex(2) != 5) {
		std::cerr << "Joining CR and LF left stale line numbers after a block edit\n";
		return 1;
	}

	for (const char *eol : {"\n", "\r\n"}) {
		const Offset firstLineBytes = 248;
		std::string text(firstLineBytes, 'x');
		text += eol;
		const Offset secondLine = text.size();
		const Offset split = 1024 * 1024;
		text.resize(split - 1, 'y');
		text += "\r\nb\n\nc\rd";
		text.resize(9 * 1024 * 1024, 'z');
		TextDocument document(text);

		// Check the initial cursor before any worker has reported a result.
		if (document.estimatedLineIndex(firstLineBytes) != 0 || document.estimatedLineIndex(secondLine) != 1) {
			std::cerr << "Down from the first line missed the second line\n";
			return 1;
		}

		// End the confirmed prefix between CR and LF, with no intervening checkpoint.
		LineIndexScanPacket packet;
		if (!document.readSnapshot().scanLineIndexSpan(packet, 1, 0, split) ||
		    !document.adoptLineIndexScanPacket(packet, document.version())) return 1;
		const ReadSnapshot snapshot = document.readSnapshot();
		const std::size_t expected[] = {1, 1, 2, 2, 3, 4, 4, 5};
		Offset pos = split - 1;
		for (const std::size_t line : expected) {
			if (document.estimatedLineIndex(pos) != line || snapshot.estimatedLineIndex(pos) != line) {
				std::cerr << "Wrong cursor line at byte " << pos << ", expected " << line << '\n';
				return 1;
			}
			++pos;
		}
		static_cast<void>(document.estimatedLineIndex(text.size()));
		static_cast<void>(snapshot.estimatedLineIndex(text.size()));
		if (document.exactLineCountKnown() || snapshot.exactLineCountKnown()) {
			std::cerr << "Cursor lookup completed the full line index synchronously\n";
			return 1;
		}
	}
	return 0;
}
