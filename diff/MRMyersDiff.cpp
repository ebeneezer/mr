#include "MRDiff.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace {

std::size_t vectorIndex(int k, int offset) noexcept {
	return static_cast<std::size_t>(k + offset);
}

void setError(std::string *errorText, const char *text) {
	if (errorText != nullptr) *errorText = text;
}

void appendHunk(std::vector<mr::diff::MRDiffHunk> &hunks, mr::diff::MRDiffOp op, int left, int right, int count) {
	if (count <= 0) return;
	const std::size_t leftStart = static_cast<std::size_t>(left);
	const std::size_t rightStart = static_cast<std::size_t>(right);
	const std::size_t length = static_cast<std::size_t>(count);
	if (!hunks.empty() && hunks.back().op == op) {
		mr::diff::MRDiffHunk &last = hunks.back();
		const std::size_t leftEnd = last.leftStart + (op == mr::diff::MRDiffOp::Insert ? 0 : last.count);
		const std::size_t rightEnd = last.rightStart + (op == mr::diff::MRDiffOp::Delete ? 0 : last.count);
		if (leftStart == leftEnd && rightStart == rightEnd) {
			last.count += length;
			return;
		}
	}
	hunks.emplace_back(op, leftStart, rightStart, length);
}

bool findMiddleSplit(const std::vector<std::string> &leftLines, const std::vector<std::string> &rightLines,
	                 int leftStart, int leftEnd, int rightStart, int rightEnd,
	                 std::vector<int> &forward, std::vector<int> &reverse,
	                 int &splitLeft, int &splitRight, std::string *errorText,
	                 const std::atomic_bool *cancelFlag) {
	const int leftCount = leftEnd - leftStart;
	const int rightCount = rightEnd - rightStart;
	const int maxDistance = (leftCount + rightCount + 1) / 2;
	const int offset = maxDistance + 1;
	const std::size_t vectorSize = static_cast<std::size_t>(2) * static_cast<std::size_t>(maxDistance) + 3;
	if (forward.size() < vectorSize) {
		forward.resize(vectorSize);
		reverse.resize(vectorSize);
	}
	std::fill(forward.begin(), forward.begin() + static_cast<std::ptrdiff_t>(vectorSize), -1);
	std::fill(reverse.begin(), reverse.begin() + static_cast<std::ptrdiff_t>(vectorSize), -1);
	forward[vectorIndex(1, offset)] = 0;
	reverse[vectorIndex(1, offset)] = 0;

	const int delta = leftCount - rightCount;
	const bool oddDelta = (delta % 2) != 0;
	for (int distance = 0; distance <= maxDistance; ++distance) {
		if (cancelFlag != nullptr && cancelFlag->load(std::memory_order_acquire)) {
			setError(errorText, "Diff computation was cancelled.");
			return false;
		}

		for (int diagonal = -distance; diagonal <= distance; diagonal += 2) {
			const int down = forward[vectorIndex(diagonal + 1, offset)];
			const int right = forward[vectorIndex(diagonal - 1, offset)];
			int x = -1;
			if (diagonal == -distance || (diagonal != distance && (right < 0 || (down >= 0 && right < down))))
				x = down;
			else if (right >= 0)
				x = right + 1;
			if (x < 0) {
				forward[vectorIndex(diagonal, offset)] = -1;
				continue;
			}
			int y = x - diagonal;
			if (x > leftCount || y < 0 || y > rightCount) {
				forward[vectorIndex(diagonal, offset)] = -1;
				continue;
			}
			while (x < leftCount && y < rightCount &&
			       leftLines[static_cast<std::size_t>(leftStart + x)] == rightLines[static_cast<std::size_t>(rightStart + y)]) {
				++x;
				++y;
			}
			forward[vectorIndex(diagonal, offset)] = x;

			if (oddDelta && distance > 0) {
				const std::int64_t reverseDiagonal = static_cast<std::int64_t>(delta) - diagonal;
				if (reverseDiagonal >= 1 - distance && reverseDiagonal <= distance - 1 &&
				    reverse[vectorIndex(static_cast<int>(reverseDiagonal), offset)] >= 0 &&
				    x >= leftCount - reverse[vectorIndex(static_cast<int>(reverseDiagonal), offset)]) {
					splitLeft = leftStart + x;
					splitRight = rightStart + y;
					return true;
				}
			}
		}

		for (int diagonal = -distance; diagonal <= distance; diagonal += 2) {
			const int down = reverse[vectorIndex(diagonal + 1, offset)];
			const int right = reverse[vectorIndex(diagonal - 1, offset)];
			int x = -1;
			if (diagonal == -distance || (diagonal != distance && (right < 0 || (down >= 0 && right < down))))
				x = down;
			else if (right >= 0)
				x = right + 1;
			if (x < 0) {
				reverse[vectorIndex(diagonal, offset)] = -1;
				continue;
			}
			int y = x - diagonal;
			if (x > leftCount || y < 0 || y > rightCount) {
				reverse[vectorIndex(diagonal, offset)] = -1;
				continue;
			}
			while (x < leftCount && y < rightCount &&
			       leftLines[static_cast<std::size_t>(leftEnd - x - 1)] == rightLines[static_cast<std::size_t>(rightEnd - y - 1)]) {
				++x;
				++y;
			}
			reverse[vectorIndex(diagonal, offset)] = x;

			if (!oddDelta) {
				const std::int64_t forwardDiagonal = static_cast<std::int64_t>(delta) - diagonal;
				if (forwardDiagonal >= -distance && forwardDiagonal <= distance &&
				    forward[vectorIndex(static_cast<int>(forwardDiagonal), offset)] >= 0 &&
				    forward[vectorIndex(static_cast<int>(forwardDiagonal), offset)] >= leftCount - x) {
					splitLeft = leftStart + forward[vectorIndex(static_cast<int>(forwardDiagonal), offset)];
					splitRight = rightStart + splitLeft - leftStart - static_cast<int>(forwardDiagonal);
					return true;
				}
			}
		}
	}

	setError(errorText, "Diff computation did not reach an edit script.");
	return false;
}

bool appendDiffRange(const std::vector<std::string> &leftLines, const std::vector<std::string> &rightLines,
	                 int leftStart, int leftEnd, int rightStart, int rightEnd,
	                 std::vector<int> &forward, std::vector<int> &reverse,
	                 std::vector<mr::diff::MRDiffHunk> &hunks, std::string *errorText,
	                 const std::atomic_bool *cancelFlag) {
	if (cancelFlag != nullptr && cancelFlag->load(std::memory_order_acquire)) {
		setError(errorText, "Diff computation was cancelled.");
		return false;
	}

	int prefixCount = 0;
	while (leftStart + prefixCount < leftEnd && rightStart + prefixCount < rightEnd &&
	       leftLines[static_cast<std::size_t>(leftStart + prefixCount)] == rightLines[static_cast<std::size_t>(rightStart + prefixCount)])
		++prefixCount;
	appendHunk(hunks, mr::diff::MRDiffOp::Equal, leftStart, rightStart, prefixCount);
	leftStart += prefixCount;
	rightStart += prefixCount;

	int suffixCount = 0;
	while (leftStart < leftEnd - suffixCount && rightStart < rightEnd - suffixCount &&
	       leftLines[static_cast<std::size_t>(leftEnd - suffixCount - 1)] ==
	           rightLines[static_cast<std::size_t>(rightEnd - suffixCount - 1)])
		++suffixCount;
	leftEnd -= suffixCount;
	rightEnd -= suffixCount;

	if (leftStart == leftEnd) {
		appendHunk(hunks, mr::diff::MRDiffOp::Insert, leftStart, rightStart, rightEnd - rightStart);
	} else if (rightStart == rightEnd) {
		appendHunk(hunks, mr::diff::MRDiffOp::Delete, leftStart, rightStart, leftEnd - leftStart);
	} else if (leftEnd - leftStart == 1) {
		int match = rightStart;
		while (match < rightEnd && leftLines[static_cast<std::size_t>(leftStart)] != rightLines[static_cast<std::size_t>(match)])
			++match;
		if (match == rightEnd) {
			appendHunk(hunks, mr::diff::MRDiffOp::Delete, leftStart, rightStart, 1);
			appendHunk(hunks, mr::diff::MRDiffOp::Insert, leftEnd, rightStart, rightEnd - rightStart);
		} else {
			appendHunk(hunks, mr::diff::MRDiffOp::Insert, leftStart, rightStart, match - rightStart);
			appendHunk(hunks, mr::diff::MRDiffOp::Equal, leftStart, match, 1);
			appendHunk(hunks, mr::diff::MRDiffOp::Insert, leftEnd, match + 1, rightEnd - match - 1);
		}
	} else if (rightEnd - rightStart == 1) {
		int match = leftStart;
		while (match < leftEnd && leftLines[static_cast<std::size_t>(match)] != rightLines[static_cast<std::size_t>(rightStart)])
			++match;
		if (match == leftEnd) {
			appendHunk(hunks, mr::diff::MRDiffOp::Delete, leftStart, rightStart, leftEnd - leftStart);
			appendHunk(hunks, mr::diff::MRDiffOp::Insert, leftEnd, rightStart, 1);
		} else {
			appendHunk(hunks, mr::diff::MRDiffOp::Delete, leftStart, rightStart, match - leftStart);
			appendHunk(hunks, mr::diff::MRDiffOp::Equal, match, rightStart, 1);
			appendHunk(hunks, mr::diff::MRDiffOp::Delete, match + 1, rightEnd, leftEnd - match - 1);
		}
	} else {
		int splitLeft = 0;
		int splitRight = 0;
		if (!findMiddleSplit(leftLines, rightLines, leftStart, leftEnd, rightStart, rightEnd,
		                     forward, reverse, splitLeft, splitRight, errorText, cancelFlag)) return false;
		if ((splitLeft == leftStart && splitRight == rightStart) ||
		    (splitLeft == leftEnd && splitRight == rightEnd)) {
			setError(errorText, "Diff computation did not make progress.");
			return false;
		}
		if (!appendDiffRange(leftLines, rightLines, leftStart, splitLeft, rightStart, splitRight,
		                     forward, reverse, hunks, errorText, cancelFlag)) return false;
		if (!appendDiffRange(leftLines, rightLines, splitLeft, leftEnd, splitRight, rightEnd,
		                     forward, reverse, hunks, errorText, cancelFlag)) return false;
	}

	appendHunk(hunks, mr::diff::MRDiffOp::Equal, leftEnd, rightEnd, suffixCount);
	return true;
}

} // namespace

namespace mr {
namespace diff {

void mrAppendTextLinesForDiff(std::string_view text, std::vector<std::string> &lines, bool finalPiece) {
	// The last row is open across pieces. CR is data until LF or EOF.
	std::size_t start = 0;
	if (!lines.empty()) {
		const std::size_t end = text.find('\n');
		lines.back().append(text.substr(0, end));
		if (end != std::string_view::npos || finalPiece) {
			if (!lines.back().empty() && lines.back().back() == '\r') lines.back().pop_back();
		}
		if (end == std::string_view::npos) return;
		start = end + 1;
	}
	while (start < text.size()) {
		const std::size_t lf = text.find('\n', start);
		std::size_t end = lf == std::string_view::npos ? text.size() : lf;
		if ((lf != std::string_view::npos || finalPiece) && end > start && text[end - 1] == '\r') --end;
		lines.emplace_back(text.data() + start, end - start);
		if (lf == std::string_view::npos) return;
		start = lf + 1;
	}
	if (!text.empty()) lines.emplace_back();
}

bool mrComputeMyersDiff(const std::vector<std::string> &leftLines, const std::vector<std::string> &rightLines, std::vector<MRDiffHunk> &hunks, std::string *errorText, const std::atomic_bool *cancelFlag) {
	hunks.clear();
	if (errorText != nullptr) errorText->clear();

	const std::size_t maxInputLines = static_cast<std::size_t>(std::numeric_limits<int>::max() - 3);
	if (leftLines.size() > maxInputLines || rightLines.size() > maxInputLines - leftLines.size()) {
		setError(errorText, "Diff input is too large for the Myers index range.");
		return false;
	}

	std::vector<int> forward;
	std::vector<int> reverse;
	const bool success = appendDiffRange(leftLines, rightLines, 0, static_cast<int>(leftLines.size()),
	                                    0, static_cast<int>(rightLines.size()), forward, reverse,
	                                    hunks, errorText, cancelFlag);
	if (!success) hunks.clear();
	return success;
}

} // namespace diff
} // namespace mr
