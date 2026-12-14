#include "MRTextFormatting.hpp"

#include <algorithm>
#include <cctype>
#include <vector>

namespace {

bool isWordSeparator(unsigned char ch) noexcept {
	if (ch >= ' ' && ch <= '~') return ch == ' ';
	return std::isspace(ch) != 0;
}

std::string_view nextWord(std::string_view &text) noexcept {
	std::size_t first = 0;
	while (first < text.size() && isWordSeparator(text[first])) ++first;
	text.remove_prefix(first);
	if (text.empty()) return {};

	std::size_t length = 1;
	while (length < text.size() && !isWordSeparator(text[length])) ++length;
	const std::string_view word = text.substr(0, length);
	text.remove_prefix(length + (length < text.size() ? 1 : 0));
	return word;
}

} // namespace

MRTextFormatting::NormalizedFormatLine MRTextFormatting::normalizedFormatLine(const MREditSetupSettings &settings) {
	NormalizedFormatLine normalized;

	normalized.leftMargin = settings.leftMargin;
	normalized.rightMargin = settings.rightMargin;
	if (!normalizeEditFormatLine(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, normalized.line, &normalized.leftMargin, &normalized.rightMargin, nullptr)) normalized.line = defaultEditFormatLineForTabSize(settings.tabSize, settings.leftMargin, settings.rightMargin);
	return normalized;
}

void MRTextFormatting::effectiveMargins(const MREditSetupSettings &settings, int &leftMargin, int &rightMargin) noexcept {
	std::string normalized;

	leftMargin = settings.leftMargin;
	rightMargin = settings.rightMargin;
	if (normalizeEditFormatLine(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, normalized, &leftMargin, &rightMargin, nullptr)) return;
	leftMargin = std::max(1, settings.leftMargin);
	rightMargin = std::max(leftMargin, settings.rightMargin > 0 ? settings.rightMargin : 78);
}

std::string MRTextFormatting::formatParagraphText(std::string_view paragraphText, int leftMargin, int rightMargin) {
	const int safeLeftMargin = std::max(1, leftMargin);
	const int safeRightMargin = std::max(safeLeftMargin, rightMargin);
	const std::size_t indentWidth = static_cast<std::size_t>(safeLeftMargin - 1);
	const std::size_t contentWidth = static_cast<std::size_t>(std::max(1, safeRightMargin - safeLeftMargin + 1));
	std::string result;
	result.reserve(paragraphText.size());
	std::size_t used = 0;

	for (;;) {
		const std::string_view word = nextWord(paragraphText);
		if (word.empty()) break;
		if (used == 0 || used + 1 + word.size() > contentWidth) {
			if (used != 0) result.push_back('\n');
			result.append(indentWidth, ' ');
			used = 0;
		} else {
			result.push_back(' ');
			++used;
		}
		result.append(word);
		used += word.size();
	}
	return result;
}

std::string MRTextFormatting::justifyParagraphText(std::string_view paragraphText, int leftMargin, int rightMargin) {
	const int safeLeftMargin = std::max(1, leftMargin);
	const int safeRightMargin = std::max(safeLeftMargin, rightMargin);
	const std::size_t indentWidth = static_cast<std::size_t>(safeLeftMargin - 1);
	const std::size_t contentWidth = static_cast<std::size_t>(safeRightMargin - safeLeftMargin + 1);
	std::vector<std::string_view> line;
	std::string result;
	result.reserve(paragraphText.size());
	std::string_view word = nextWord(paragraphText);

	while (!word.empty()) {
		std::size_t wordBytes = 0;
		line.clear();
		do {
			line.push_back(word);
			wordBytes += word.size();
			word = nextWord(paragraphText);
		} while (!word.empty() && wordBytes + line.size() + word.size() <= contentWidth);

		if (!result.empty()) result.push_back('\n');
		result.append(indentWidth, ' ');
		result.append(line.front());
		const std::size_t gaps = line.size() - 1;
		if (gaps == 0) continue;
		// The final line keeps single spaces. Earlier lines distribute the
		// remainder from left to right, using the original byte margins.
		const std::size_t spaces = word.empty() ? gaps : contentWidth - wordBytes;
		const std::size_t gap = spaces / gaps;
		const std::size_t extra = spaces % gaps;
		for (std::size_t i = 1; i < line.size(); ++i) {
			result.append(gap + (i <= extra ? 1 : 0), ' ');
			result.append(line[i]);
		}
	}
	return result;
}
