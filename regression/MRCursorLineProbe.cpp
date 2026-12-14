#include "../piecetable/MRTextDocument.hpp"

#include <iostream>
#include <string>

// Link with the three piecetable/MRTextDocument*.o objects.
int main() {
	using namespace mr::editor;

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
