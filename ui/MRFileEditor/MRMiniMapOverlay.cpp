#include "MRMiniMap.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace {

int overlayTabDisplayWidth(const MREditSetupSettings &settings, int visualColumn) noexcept {
	const int currentColumn = std::max(1, visualColumn + 1);
	const int targetColumn = resolvedEditFormatTabDisplayColumn(settings.formatLine, settings.tabSize, settings.leftMargin, settings.rightMargin, currentColumn);
	return std::max(1, targetColumn - currentColumn);
}

bool nextOverlayDisplayChar(TStringView text, std::size_t &index, std::size_t &width, int visualColumn, const MREditSetupSettings &settings) noexcept {
	if (index >= text.size()) return false;
	if (text[index] == '\t') {
		++index;
		width = static_cast<std::size_t>(overlayTabDisplayWidth(settings, visualColumn));
		return true;
	}
	return TText::next(text, index, width);
}

void normalizeOverlayLineMasks(MRMiniMapRenderer::OverlayState::LineMasks &masks) {
	auto earlier = [](const MRMiniMapRenderer::OverlayState::LineMask &left, const MRMiniMapRenderer::OverlayState::LineMask &right) {
		return left.lineIndex < right.lineIndex;
	};
	if (!std::is_sorted(masks.begin(), masks.end(), earlier)) std::sort(masks.begin(), masks.end(), earlier);
	std::size_t write = 0;
	for (const MRMiniMapRenderer::OverlayState::LineMask &mask : masks) {
		if (write != 0 && masks[write - 1].lineIndex == mask.lineIndex)
			masks[write - 1].dotColumnBits |= mask.dotColumnBits;
		else
			masks[write++] = mask;
	}
	masks.resize(write);
}

} // namespace

std::shared_ptr<const MRMiniMapRenderer::OverlayState> MRMiniMapRenderer::computeOverlayState(
    const mr::editor::ReadSnapshot &snapshot, const mr::editor::Range &selection, const OverlaySources &sources, std::size_t totalLines,
    int viewportWidth, int miniMapBodyWidth, bool useBraille, const MREditSetupSettings &settings, unsigned int componentMask) {
	std::shared_ptr<OverlayState> overlay = std::make_shared<OverlayState>();
	const int dotColumns = useBraille ? std::max(1, miniMapBodyWidth * 2) : std::max(1, miniMapBodyWidth);
	const int normalizedViewportWidth = std::max(1, viewportWidth);
	const std::size_t length = snapshot.length();
	if (length == 0 || totalLines == 0 || miniMapBodyWidth <= 0 || (componentMask & ~overlayAll) != 0) return overlay;

	auto rangeMaskForLineSlice = [&](std::string_view lineText, std::size_t sliceStart, std::size_t sliceEnd) {
		if (sliceEnd <= sliceStart || sliceStart >= lineText.size() || dotColumns <= 0) return std::uint64_t(0);
		sliceEnd = std::min(sliceEnd, lineText.size());
		const TStringView text(lineText.data(), lineText.size());
		std::size_t index = 0;
		int from = 0;
		int to = 0;
		while (index < sliceEnd && to < normalizedViewportWidth) {
			std::size_t width = 0;
			if (!nextOverlayDisplayChar(text, index, width, to, settings)) break;
			to += static_cast<int>(std::min<std::size_t>(width, normalizedViewportWidth - to));
			if (index <= sliceStart) from = to;
		}
		if (to <= from) return std::uint64_t(0);

		// Intersect the contiguous display span with the dot grid once.
		// Round the left edge down and the exclusive right edge up.
		const std::uint64_t first = static_cast<std::uint64_t>(from) * dotColumns / normalizedViewportWidth;
		if (first >= 64) return std::uint64_t(0);
		const std::uint64_t limit = (static_cast<std::uint64_t>(to) * dotColumns + normalizedViewportWidth - 1) / normalizedViewportWidth;
		const std::uint64_t all = ~std::uint64_t(0);
		return (all << first) & (all >> (64 - std::min<std::uint64_t>(limit, 64)));
	};

	// Keep only the current line in this task. Nearby ranges reuse the
	// reader, while distant or backward jumps seek through the index.
	constexpr std::size_t maxForwardGap = 4096;
	std::optional<mr::editor::SnapshotLineReader> lines;
	std::size_t lineStart = 0;
	std::size_t lineIndex = 0;
	std::string_view lineText;
	auto appendRangeMasks = [&](OverlayState::LineMasks &target, mr::editor::Range range, bool markTouchedBlankLines) {
		range = range.clamped(length);
		if (range.end <= range.start) return;
		if (!lines || range.start < lineStart || (range.start > lines->offset() && range.start - lines->offset() > maxForwardGap)) {
			const std::size_t firstLine = snapshot.lineIndex(range.start);
			if (firstLine >= totalLines) return;
			lineIndex = firstLine;
			lines.emplace(snapshot, lineIndex);
			lineStart = lines->offset();
			lineText = lines->next();
		}
		while (lineStart < range.end) {
			const std::size_t next = lines->offset();
			if (next <= lineStart) break;
			if (range.start < next) {
				const std::size_t sliceStart = range.start > lineStart ? range.start - lineStart : 0;
				const std::size_t sliceEnd = std::min(range.end, next) - lineStart;
				std::uint64_t mask = rangeMaskForLineSlice(lineText, sliceStart, sliceEnd);
				if (mask == 0 && markTouchedBlankLines) mask = 1ULL;
				if (mask != 0) target.push_back({lineIndex, mask});
			}
			if (next >= range.end || lineIndex + 1 >= totalLines) break;
			lineStart = next;
			++lineIndex;
			lineText = lines->next();
		}
	};

	if ((componentMask & overlayFind) != 0) {
		std::shared_ptr<OverlayState::LineMasks> masks = std::make_shared<OverlayState::LineMasks>();
		if (selection.end > selection.start) appendRangeMasks(*masks, selection, false);
		for (const mr::editor::Range &range : *sources.findRanges)
			appendRangeMasks(*masks, range, false);
		normalizeOverlayLineMasks(*masks);
		overlay->findLineMasks = std::move(masks);
	}
	if ((componentMask & overlayDirty) != 0) {
		std::shared_ptr<OverlayState::LineMasks> masks = std::make_shared<OverlayState::LineMasks>();
		for (const mr::editor::Range &range : *sources.dirtyRanges)
			appendRangeMasks(*masks, range, true);
		normalizeOverlayLineMasks(*masks);
		overlay->dirtyLineMasks = std::move(masks);
	}
	if ((componentMask & overlayError) != 0) {
		std::shared_ptr<OverlayState::LineMasks> masks = std::make_shared<OverlayState::LineMasks>();
		for (const mr::editor::Range &range : *sources.errorRanges)
			appendRangeMasks(*masks, range, true);
		normalizeOverlayLineMasks(*masks);
		overlay->errorLineMasks = std::move(masks);
	}
	if ((componentMask & overlayWarning) != 0) {
		std::shared_ptr<OverlayState::LineMasks> masks = std::make_shared<OverlayState::LineMasks>();
		for (const mr::editor::Range &range : *sources.warningRanges)
			appendRangeMasks(*masks, range, true);
		normalizeOverlayLineMasks(*masks);
		overlay->warningLineMasks = std::move(masks);
	}
	if ((componentMask & overlayDiff) != 0) {
		std::shared_ptr<OverlayState::LineMasks> equalMasks = std::make_shared<OverlayState::LineMasks>();
		std::shared_ptr<OverlayState::LineMasks> missingMasks = std::make_shared<OverlayState::LineMasks>();
		std::shared_ptr<OverlayState::LineMasks> insertMasks = std::make_shared<OverlayState::LineMasks>();
		std::shared_ptr<OverlayState::LineMasks> offsetMasks = std::make_shared<OverlayState::LineMasks>();
		auto appendDiffMask = [&](unsigned char lineKind, std::size_t lineIndex, std::uint64_t mask) {
			if (mask == 0) return;
			switch (lineKind) {
				case mrfclkEqual:
					equalMasks->push_back({lineIndex, mask});
					break;
				case mrfclkMissing:
					missingMasks->push_back({lineIndex, mask});
					break;
				case mrfclkInsert:
					insertMasks->push_back({lineIndex, mask});
					break;
				case mrfclkOffset:
					offsetMasks->push_back({lineIndex, mask});
					break;
				default:
					break;
			}
		};
		const std::vector<unsigned char> &lineKinds = *sources.fileCompareLineKinds;
		const std::vector<MRFileCompareMiniMapSlice> &slices = *sources.fileCompareMiniMapSlices;
		if (!lineKinds.empty()) {
			const std::uint64_t fullLineMask = dotColumns >= 64 ? ~0ULL : ((1ULL << static_cast<unsigned int>(dotColumns)) - 1ULL);
			const std::size_t count = std::min(totalLines, lineKinds.size());
			std::vector<bool> slicedChangedLines(count, false);
			for (const MRFileCompareMiniMapSlice &slice : slices)
				if (slice.lineIndex < count && slice.lineKind != mrfclkEqual) slicedChangedLines[slice.lineIndex] = true;
			for (std::size_t lineIndex = 0; lineIndex < count; ++lineIndex) {
				if (lineKinds[lineIndex] != mrfclkEqual && slicedChangedLines[lineIndex]) continue;
				appendDiffMask(lineKinds[lineIndex], lineIndex, fullLineMask);
			}
			for (const MRFileCompareMiniMapSlice &slice : slices) {
				if (slice.lineIndex >= totalLines) continue;
				std::uint64_t mask = fullLineMask;
				if (!slice.fullLine) {
					const std::size_t lineStart = snapshot.lineStartByIndex(slice.lineIndex);
					mask = lineStart < length ? rangeMaskForLineSlice(snapshot.lineText(lineStart), slice.sliceStart, slice.sliceEnd) : 0;
					if (mask == 0) mask = 1ULL;
				}
				appendDiffMask(slice.lineKind, slice.lineIndex, mask);
			}
		}
		normalizeOverlayLineMasks(*equalMasks);
		normalizeOverlayLineMasks(*missingMasks);
		normalizeOverlayLineMasks(*insertMasks);
		normalizeOverlayLineMasks(*offsetMasks);
		overlay->diffEqualLineMasks = std::move(equalMasks);
		overlay->diffMissingLineMasks = std::move(missingMasks);
		overlay->diffInsertLineMasks = std::move(insertMasks);
		overlay->diffOffsetLineMasks = std::move(offsetMasks);
	}
	return overlay;
}
