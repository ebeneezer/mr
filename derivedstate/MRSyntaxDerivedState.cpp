#include "MRSyntaxDerivedState.hpp"

#include <algorithm>

MRSyntaxDerivedState::MRSyntaxDerivedState() noexcept
    : mTokenCache(), mCheckpoints(), mValidRanges(), mWarmedLineRangesDocumentId(0), mWarmedLineRangesLanguage(MRSyntaxLanguage::PlainText) {
}

void MRSyntaxDerivedState::resetState(bool clearCache) noexcept {
	if (clearCache) {
		mTokenCache.clear();
		mCheckpoints.clear();
		clearWarmedLineRanges();
	}
}

std::map<std::size_t, MRSyntaxCacheEntry> &MRSyntaxDerivedState::tokenCache() noexcept {
	return mTokenCache;
}

const std::map<std::size_t, MRSyntaxCacheEntry> &MRSyntaxDerivedState::tokenCache() const noexcept {
	return mTokenCache;
}

std::map<std::size_t, MRSyntaxCheckpointEntry> &MRSyntaxDerivedState::checkpoints() noexcept {
	return mCheckpoints;
}

const std::map<std::size_t, MRSyntaxCheckpointEntry> &MRSyntaxDerivedState::checkpoints() const noexcept {
	return mCheckpoints;
}

void MRSyntaxDerivedState::clearWarmedLineRanges() noexcept {
	mWarmedLineRangesDocumentId = 0;
	mWarmedLineRangesLanguage = MRSyntaxLanguage::PlainText;
	mValidRanges.clear();
}

void MRSyntaxDerivedState::rememberWarmedLineRange(std::size_t documentId, MRSyntaxLanguage language, std::size_t startLine, std::size_t endLine) noexcept {
	if (endLine <= startLine) return;
	ensureWarmedLineRangeOwner(documentId, language);
	rememberValidRange(startLine, endLine);
}

void MRSyntaxDerivedState::invalidateWarmedLineRangesFrom(std::size_t documentId, MRSyntaxLanguage language, std::size_t lineIndex) noexcept {
	if (!warmedLineRangesMatch(documentId, language)) {
		clearWarmedLineRanges();
		return;
	}
	invalidateValidRangesFrom(lineIndex);
}

bool MRSyntaxDerivedState::warmedLineRangeCovered(std::size_t documentId, MRSyntaxLanguage language, std::size_t startLine, std::size_t endLine) const noexcept {
	if (!warmedLineRangesMatch(documentId, language)) return false;
	return validRangeCovered(startLine, endLine);
}

bool MRSyntaxDerivedState::warmedLineRangesMatch(std::size_t documentId, MRSyntaxLanguage language) const noexcept {
	return mWarmedLineRangesDocumentId == documentId && mWarmedLineRangesLanguage == language;
}

void MRSyntaxDerivedState::ensureWarmedLineRangeOwner(std::size_t documentId, MRSyntaxLanguage language) noexcept {
	if (warmedLineRangesMatch(documentId, language)) return;
	mWarmedLineRangesDocumentId = documentId;
	mWarmedLineRangesLanguage = language;
	mValidRanges.clear();
}

const std::vector<MRSyntaxDerivedState::LineRange> &MRSyntaxDerivedState::validRanges() const noexcept {
	return mValidRanges;
}

void MRSyntaxDerivedState::rememberValidRange(std::size_t startLine, std::size_t endLine) noexcept {
	if (endLine <= startLine) return;
	// Half-open ranges stay ordered, disjoint and non-adjacent.
	if (mValidRanges.empty() || mValidRanges.back().second < startLine) {
		mValidRanges.emplace_back(startLine, endLine);
		return;
	}
	if (mValidRanges.back().first <= startLine) {
		mValidRanges.back().second = std::max(mValidRanges.back().second, endLine);
		return;
	}
	auto first = std::lower_bound(mValidRanges.begin(), mValidRanges.end(), startLine,
	                              [](const LineRange &range, std::size_t line) { return range.second < line; });
	if (endLine < first->first) {
		mValidRanges.emplace(first, startLine, endLine);
		return;
	}
	first->first = std::min(first->first, startLine);
	first->second = std::max(first->second, endLine);
	auto after = first + 1;
	while (after != mValidRanges.end() && after->first <= first->second) {
		first->second = std::max(first->second, after->second);
		++after;
	}
	mValidRanges.erase(first + 1, after);
}

void MRSyntaxDerivedState::invalidateValidRangesFrom(std::size_t lineIndex) noexcept {
	auto first = std::upper_bound(mValidRanges.begin(), mValidRanges.end(), lineIndex,
	                              [](std::size_t line, const LineRange &range) { return line < range.second; });
	if (first != mValidRanges.end() && first->first < lineIndex) {
		first->second = lineIndex;
		++first;
	}
	mValidRanges.erase(first, mValidRanges.end());
}

bool MRSyntaxDerivedState::validRangeCovered(std::size_t startLine, std::size_t endLine) const noexcept {
	if (endLine <= startLine) return true;
	const auto range = std::lower_bound(mValidRanges.begin(), mValidRanges.end(), endLine,
	                                    [](const LineRange &item, std::size_t end) { return item.second < end; });
	return range != mValidRanges.end() && range->first <= startLine;
}
