#include "MRTextDocument.hpp"
#include "MRTextDocumentLineIndex.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace mr {
namespace editor {

namespace {
constexpr Offset kLazyLineIndexEraseProbeLimit = 4096;

std::size_t allocateDocumentId() noexcept {
	static std::atomic<std::size_t> nextId(1);
	return nextId.fetch_add(1, std::memory_order_relaxed);
}
} // namespace

struct MappedFileSource::State {
	int fd;
	const char *data;
	std::size_t size;
	std::string path;

	State() noexcept : fd(-1), data(nullptr), size(0) {
	}

	~State() {
		if (data != nullptr && size != 0) ::munmap(const_cast<char *>(data), size);
		if (fd >= 0) ::close(fd);
	}
};

bool Range::empty() const noexcept {
	return start == end;
}

Offset Range::length() const noexcept {
	return start <= end ? end - start : start - end;
}

void Range::normalize() noexcept {
	if (end < start) std::swap(start, end);
}

Range Range::normalized() const noexcept {
	Range result(*this);
	result.normalize();
	return result;
}

Range Range::clamped(Offset maxOffset) const noexcept {
	Range result(std::min(start, maxOffset), std::min(end, maxOffset));
	result.normalize();
	return result;
}

void Cursor::clamp(Offset maxOffset) noexcept {
	if (offset > maxOffset) offset = maxOffset;
}

bool Selection::empty() const noexcept {
	return anchor == cursor;
}

Range Selection::range() const noexcept {
	return Range(anchor, cursor).normalized();
}

void Selection::clamp(Offset maxOffset) noexcept {
	if (anchor > maxOffset) anchor = maxOffset;
	if (cursor > maxOffset) cursor = maxOffset;
}

bool TextSpan::empty() const noexcept {
	return length == 0;
}

Offset TextSpan::end() const noexcept {
	return start + length;
}

TextSpan TextSpan::clamped(Offset maxLength) const noexcept {
	if (start >= maxLength) return TextSpan(maxLength, 0);
	return TextSpan(start, std::min(length, maxLength - start));
}

bool MappedFileSource::openReadOnly(const std::string &path, std::string &error) {
	int fd = -1;

	error.clear();
	fd = ::open(path.c_str(), O_RDONLY);
	if (fd < 0) {
		error = std::strerror(errno);
		return false;
	}
	return openReadOnly(fd, path, error);
}

bool MappedFileSource::openReadOnly(int fileDescriptor, const std::string &path, std::string &error) {
	struct stat st;
	void *mapping = MAP_FAILED;
	std::shared_ptr<State> state(new State());

	error.clear();
	if (fileDescriptor < 0) {
		error = "Invalid file descriptor.";
		return false;
	}
	state->fd = fileDescriptor;
	if (::fstat(fileDescriptor, &st) != 0) {
		error = std::strerror(errno);
		return false;
	}
	if (!S_ISREG(st.st_mode)) {
		error = "Only regular files can be memory-mapped.";
		return false;
	}

	state->path = path;
	state->size = static_cast<std::size_t>(st.st_size);
	if (state->size != 0) {
		mapping = ::mmap(nullptr, state->size, PROT_READ, MAP_PRIVATE, fileDescriptor, 0);
		if (mapping == MAP_FAILED) {
			error = std::strerror(errno);
			return false;
		}
		state->data = static_cast<const char *>(mapping);
	}

	mState = state;
	return true;
}

void MappedFileSource::reset() noexcept {
	mState.reset();
}

std::size_t MappedFileSource::size() const noexcept {
	return mState != nullptr ? mState->size : 0;
}

const char *MappedFileSource::data() const noexcept {
	return mState != nullptr ? mState->data : nullptr;
}

const std::string &MappedFileSource::path() const noexcept {
	static const std::string emptyPath;
	return mState != nullptr ? mState->path : emptyPath;
}

std::string MappedFileSource::sliceText(TextSpan span) const {
	TextSpan bounded = span.clamped(size());
	if (bounded.length == 0 || data() == nullptr) return std::string();
	return std::string(data() + bounded.start, bounded.length);
}

#if defined(__linux__)
std::size_t MappedFileSource::copyRangeTo(int target, TextSpan span) const noexcept {
	const TextSpan range = span.clamped(size());
	off_t offset = static_cast<off_t>(range.start);
	std::size_t copied = 0;
	// Use the mapping's descriptor even if the pathname now names another file.
	// An explicit source offset leaves readers of the same descriptor alone.
	while (copied < range.length) {
		const std::size_t count = std::min<std::size_t>(range.length - copied, 1u << 30);
		const ssize_t n = ::copy_file_range(mState->fd, &offset, target, nullptr, count, 0);
		if (n > 0) copied += static_cast<std::size_t>(n);
		else if (n == 0 || errno != EINTR) break;
	}
	return copied;
}

std::size_t TextDocument::copyMappedPieceTo(int target, std::size_t index, std::size_t skip) const noexcept {
	if (index >= pieceCount() || !mMappedOriginal.mapped()) return 0;
	const Piece &piece = (*mPieces)[index];
	const Offset length = lineindex::pieceLength(*mPieces, index, mLength);
	if (piece.source != BufferKind::Original || skip >= length) return 0;
	return mMappedOriginal.copyRangeTo(target, TextSpan(piece.sourceStart + skip, length - skip));
}
#endif

void AppendBuffer::ensureUnique() {
	if (!mText) {
		mText = std::make_shared<std::string>();
		return;
	}
	if (mText.use_count() != 1) mText = std::make_shared<std::string>(*mText);
}

TextSpan AppendBuffer::append(std::string_view text) {
	ensureUnique();
	TextSpan span(mText->size(), text.size());
	mText->append(text.data(), text.size());
	return span;
}

void AppendBuffer::clear() noexcept {
	if (!mText) {
		mText = std::make_shared<std::string>();
		return;
	}
	if (mText.use_count() == 1) mText->clear();
	else
		mText = std::make_shared<std::string>();
}

void AppendBuffer::setSharedText(const std::shared_ptr<const std::string> &text) noexcept {
	mText = text != nullptr ? std::const_pointer_cast<std::string>(text) : std::make_shared<std::string>();
}

std::string AppendBuffer::sliceText(TextSpan span) const {
	TextSpan bounded = span.clamped(size());
	return mText != nullptr ? mText->substr(bounded.start, bounded.length) : std::string();
}

TextSpan StagedAddBuffer::append(std::string_view text) {
	TextSpan span(mText.size(), text.size());
	mText.append(text.data(), text.size());
	return span;
}

void StagedAddBuffer::clear() noexcept {
	mText.clear();
}

std::string StagedAddBuffer::sliceText(TextSpan span) const {
	TextSpan bounded = span.clamped(mText.size());
	return mText.substr(bounded.start, bounded.length);
}

void EditTransaction::setText(std::string_view text) {
	mOperations.push_back(EditOperation(EditKind::SetText, Range(), text));
}

void EditTransaction::insert(Offset offset, std::string_view text) {
	mOperations.push_back(EditOperation(EditKind::Insert, Range(offset, offset), text));
}

void EditTransaction::erase(Range range) {
	range.normalize();
	mOperations.push_back(EditOperation(EditKind::Erase, range, std::string()));
}

void EditTransaction::replace(Range range, std::string_view text) {
	range.normalize();
	mOperations.push_back(EditOperation(EditKind::Replace, range, text));
}

void StagedEditTransaction::setText(std::string_view text) {
	mOperations.push_back(StagedEditOperation(EditKind::SetText, Range(), mAddBuffer.append(text)));
}

void StagedEditTransaction::insert(Offset offset, std::string_view text) {
	mOperations.push_back(StagedEditOperation(EditKind::Insert, Range(offset, offset), mAddBuffer.append(text)));
}

void StagedEditTransaction::erase(Range range) {
	range.normalize();
	mOperations.push_back(StagedEditOperation(EditKind::Erase, range, TextSpan()));
}

void StagedEditTransaction::replace(Range range, std::string_view text) {
	range.normalize();
	mOperations.push_back(StagedEditOperation(EditKind::Replace, range, mAddBuffer.append(text)));
}

StagedEditTransaction::StagedEditTransaction(const ReadSnapshot &snapshot, std::string_view label) : mBaseVersion(snapshot.version()), mLabel(label) {
}

TextDocument::TextDocument() noexcept : mOriginalBuffer(std::make_shared<std::string>()), mLength(0), mDocumentId(allocateDocumentId()), mVersion(0), mCacheDirty(false), mLazyIndexedOffset(0), mLazyIndexedLine(0), mLazyLineIndexComplete(false), mLazyTotalLineCount(1), mPendingLineIndexScanPackets(), mLineIndexScanReservations(), mNextLineIndexScanReservationId(1) {
	mPieces = std::make_shared<std::vector<Piece>>();
	resetLazyLineIndex();
	mEditedLineStarts = std::make_shared<std::vector<Offset>>(1, 0);
}

TextDocument::TextDocument(std::string_view text) : mOriginalBuffer(std::make_shared<std::string>()), mLength(0), mDocumentId(allocateDocumentId()), mVersion(0), mCacheDirty(false), mLazyIndexedOffset(0), mLazyIndexedLine(0), mLazyLineIndexComplete(false), mLazyTotalLineCount(1), mPendingLineIndexScanPackets(), mLineIndexScanReservations(), mNextLineIndexScanReservationId(1) {
	mPieces = std::make_shared<std::vector<Piece>>();
	resetLazyLineIndex();
	mEditedLineStarts = std::make_shared<std::vector<Offset>>(1, 0);
	initializeFromOriginal(text, true);
}

TextDocument::TextDocument(const TextDocument &source)
    : mOriginalBuffer(source.mOriginalBuffer), mMappedOriginal(source.mMappedOriginal), mAddBuffer(source.mAddBuffer), mPieces(source.mPieces), mLength(source.mLength), mDocumentId(source.mDocumentId),
      mVersion(source.mVersion), mCacheDirty(source.mCacheDirty), mMaterializedText(source.mMaterializedText), mLineIndexCheckpoints(source.mLineIndexCheckpoints),
      mLazyIndexedOffset(source.mLazyIndexedOffset), mLazyIndexedLine(source.mLazyIndexedLine), mLazyLineIndexComplete(source.mLazyLineIndexComplete), mLazyTotalLineCount(source.mLazyTotalLineCount),
      mPendingLineIndexScanPackets(), mLineIndexScanReservations(), mNextLineIndexScanReservationId(1), mEditedLineStarts(source.mEditedLineStarts) {
}

TextDocument &TextDocument::operator=(const TextDocument &source) {
	if (this == &source) return *this;
	mOriginalBuffer = source.mOriginalBuffer;
	mMappedOriginal = source.mMappedOriginal;
	mAddBuffer = source.mAddBuffer;
	mPieces = source.mPieces;
	mLength = source.mLength;
	mDocumentId = source.mDocumentId;
	mVersion = source.mVersion;
	mCacheDirty = source.mCacheDirty;
	mMaterializedText = source.mMaterializedText;
	mLineIndexCheckpoints = source.mLineIndexCheckpoints;
	mLazyIndexedOffset = source.mLazyIndexedOffset;
	mLazyIndexedLine = source.mLazyIndexedLine;
	mLazyLineIndexComplete = source.mLazyLineIndexComplete;
	mLazyTotalLineCount = source.mLazyTotalLineCount;
	clearLineIndexScanLedger();
	mEditedLineStarts = source.mEditedLineStarts;
	return *this;
}

const std::string &TextDocument::text() const noexcept {
	ensureMaterialized();
	return mMaterializedText;
}

std::string TextDocument::rangeText(Range range) const {
	range = range.clamped(mLength);
	if (range.empty()) return {};
	if (!mCacheDirty) return mMaterializedText.substr(range.start, range.length());
	return lineindex::piecewiseRangeText(*this, range.start, range.end);
}

Offset TextDocument::length() const noexcept {
	return mLength;
}

bool TextDocument::empty() const noexcept {
	return mLength == 0;
}

Snapshot TextDocument::snapshot() const {
	return Snapshot(text(), mVersion);
}

bool TextDocument::loadMappedFile(const std::string &path, std::string &error) {
	MappedFileSource source;
	if (!source.openReadOnly(path, error)) return false;
	initializeFromMappedSource(source, true);
	return true;
}

bool TextDocument::loadMappedFile(int fileDescriptor, const std::string &path, std::string &error) {
	MappedFileSource source;
	if (!source.openReadOnly(fileDescriptor, path, error)) return false;
	initializeFromMappedSource(source, true);
	return true;
}

PieceChunkView TextDocument::pieceChunk(std::size_t index) const noexcept {
	if (mPieces == nullptr || index >= mPieces->size()) return PieceChunkView();

	const Piece &piece = (*mPieces)[index];
	const char *data = nullptr;
	if (piece.source == BufferKind::Original) data = originalData();
	else if (piece.sourceStart < mAddBuffer.size()) data = mAddBuffer.text().data();
	if (data == nullptr) return PieceChunkView();
	return PieceChunkView(data + piece.sourceStart, lineindex::pieceLength(*mPieces, index, mLength));
}

void TextDocument::setText(std::string_view text) {
	if (setTextNoVersionBump(text)) bumpVersion();
}

CommitResult TextDocument::adoptReadOnlyProjectionText(const std::shared_ptr<const std::string> &text, std::size_t expectedDocumentId, std::size_t expectedVersion) {
	CommitResult result;
	result.expectedVersion = expectedVersion;
	result.actualVersion = mVersion;
	if (text == nullptr) return result;
	if (mDocumentId != expectedDocumentId || !matchesVersion(expectedVersion)) {
		result.status = CommitStatus::VersionConflict;
		return result;
	}

	const Offset oldLength = mLength;
	const std::size_t oldVersion = mVersion;
	mOriginalBuffer = text;
	mMappedOriginal.reset();
	mAddBuffer.clear();
	mPieces = std::make_shared<std::vector<Piece>>();
	mLength = text->size();
	if (mLength != 0) mPieces->emplace_back(BufferKind::Original, 0, mLength);
	mMaterializedText.clear();
	mCacheDirty = mLength != 0;
	resetLazyLineIndex();
	mEditedLineStarts.reset();
	bumpVersion();

	result.status = CommitStatus::Applied;
	result.actualVersion = mVersion;
	result.change.changed = true;
	result.change.touchedRange = Range(0, std::max(oldLength, mLength));
	result.change.oldLength = oldLength;
	result.change.newLength = mLength;
	result.change.oldVersion = oldVersion;
	result.change.newVersion = mVersion;
	return result;
}

void TextDocument::apply(const EditTransaction &transaction) {
	const std::vector<EditOperation> &ops = transaction.operations();
	bool mutated = false;
	for (const auto &op : ops) {
		mutated = applyOperationNoVersionBump(op) || mutated;
	}
	if (mutated) bumpVersion();
}

CommitResult TextDocument::tryApply(const EditTransaction &transaction, std::size_t expectedVersion) {
	CommitResult result;
	result.expectedVersion = expectedVersion;
	result.actualVersion = mVersion;
	if (!matchesVersion(expectedVersion)) {
		result.status = CommitStatus::VersionConflict;
		return result;
	}

	const std::size_t oldVersion = mVersion;
	const Offset oldLength = mLength;
	bool mutated = false;
	Offset touchStart = oldLength;
	Offset touchEnd = 0;
	bool touched = false;

	const std::vector<EditOperation> &ops = transaction.operations();
	for (const auto &op : ops) {
		if (op.kind == EditKind::SetText) {
			touchStart = 0;
			touchEnd = std::max(oldLength, static_cast<Offset>(op.text.size()));
			touched = true;
		} else {
			Range range = op.range.normalized();
			Offset end = range.end;
			if (op.kind == EditKind::Insert) end = range.start + op.text.size();
			else if (op.kind == EditKind::Replace)
				end = std::max(range.end, static_cast<Offset>(range.start + op.text.size()));

			touchStart = touched ? std::min(touchStart, range.start) : range.start;
			touchEnd = touched ? std::max(touchEnd, end) : end;
			touched = true;
		}
		mutated = applyOperationNoVersionBump(op) || mutated;
	}

	if (!mutated) {
		result.status = CommitStatus::NoOp;
		return result;
	}

	bumpVersion();
	result.status = CommitStatus::Applied;
	result.actualVersion = mVersion;
	result.change.changed = true;
	result.change.oldVersion = oldVersion;
	result.change.newVersion = mVersion;
	result.change.oldLength = oldLength;
	result.change.newLength = mLength;
	if (touched) result.change.touchedRange = Range(touchStart, touchEnd).normalized();
	return result;
}

namespace {
// Separated edits in descending order address the same bytes in the initial
// document. Build their pieces in source order without moving the suffix for
// every edit. A failed check leaves the document ready for sequential replay.
std::shared_ptr<std::vector<Piece>> separatedReplacementPieces(const TextDocument &document, const std::vector<Piece> &source, const StagedEditTransaction &transaction) {
	const std::vector<StagedEditOperation> &ops = transaction.operations();
	const std::string &added = transaction.buffer().text();
	Offset staged = 0;
	for (std::size_t i = 0; i < ops.size(); ++i) {
		const StagedEditOperation &op = ops[i];
		if (op.kind != EditKind::Replace || op.range.end > document.length() || op.range.start > op.range.end) return {};
		if (i != 0 && op.range.end >= ops[i - 1].range.start) return {};
		if (op.range.length() > kLazyLineIndexEraseProbeLimit || (op.range.empty() && op.span.empty())) return {};
		if (op.span.start != staged || op.span.length > added.size() - staged) return {};
		staged += op.span.length;
	}
	if (staged != added.size() || std::memchr(added.data(), '\r', staged) || std::memchr(added.data(), '\n', staged)) return {};

	auto result = std::make_shared<std::vector<Piece>>();
	result->reserve(source.size() + 2 * ops.size());
	const auto append = [&result](BufferKind kind, Offset start, Offset length) {
		const Offset end = result->empty() ? 0 : result->back().end;
		if (!result->empty() && result->back().source == kind &&
		    result->back().sourceStart + lineindex::pieceLength(*result, result->size() - 1, end) == start)
			result->back().end += length;
		else
			result->emplace_back(kind, start, end + length);
	};

	const Offset origin = source.empty() ? 0 : source.back().end - document.length();
	// Each surviving gap contributes original or add-buffer spans. The new
	// spans keep their offsets within the producer's buffer, in reverse order.
	std::size_t index = 0;
	Offset local = 0;
	Offset cursor = 0;
	for (std::size_t remaining = ops.size();; --remaining) {
		const Offset keepEnd = remaining == 0 ? document.length() : ops[remaining - 1].range.start;
		bool afterCR = false;
		while (cursor < keepEnd) {
			const Piece &piece = source[index];
			const Offset length = std::min(keepEnd, piece.end - origin) - cursor;
			append(piece.source, piece.sourceStart + local, length);
			cursor += length;
			local += length;
			if (cursor == keepEnd && remaining != 0) afterCR = document.pieceChunk(index).data[local - 1] == '\r';
			if (cursor == piece.end - origin) {
				++index;
				local = 0;
			}
		}
		if (remaining == 0) break;

		const StagedEditOperation &op = ops[remaining - 1];
		while (cursor < op.range.end) {
			const PieceChunkView chunk = document.pieceChunk(index);
			const Offset length = std::min(op.range.end - cursor, chunk.length - local);
			if (std::memchr(chunk.data + local, '\r', length) || std::memchr(chunk.data + local, '\n', length)) return {};
			cursor += length;
			local += length;
			if (local == chunk.length) {
				++index;
				local = 0;
			}
		}
		// Even a temporary join of CR and LF affects the line index.
		if (afterCR && cursor < document.length() && document.pieceChunk(index).data[local] == '\n') return {};
		if (!op.span.empty()) append(BufferKind::Add, document.addBufferLength() + op.span.start, op.span.length);
	}
	return result;
}
} // namespace

CommitResult TextDocument::tryApply(const StagedEditTransaction &transaction) {
	CommitResult result;
	result.expectedVersion = transaction.baseVersion();
	result.actualVersion = mVersion;
	if (!matchesVersion(transaction.baseVersion())) {
		result.status = CommitStatus::VersionConflict;
		return result;
	}

	const std::size_t oldVersion = mVersion;
	const Offset oldLength = mLength;
	bool mutated = false;
	Offset touchStart = oldLength;
	Offset touchEnd = 0;
	bool touched = false;

	const std::vector<StagedEditOperation> &ops = transaction.operations();
	std::shared_ptr<std::vector<Piece>> replacements;
	if (ops.size() > 1 && !hasEditedLineStartIndex() && mPieces)
		replacements = separatedReplacementPieces(*this, *mPieces, transaction);
	if (replacements && !transaction.buffer().empty()) mAddBuffer.append(transaction.buffer().text());
	for (const auto &op : ops) {
		if (op.kind == EditKind::SetText) {
			touchStart = 0;
			touchEnd = std::max(oldLength, op.span.length);
			touched = true;
		} else {
			Range range = op.range.normalized();
			Offset end = range.end;
			if (op.kind == EditKind::Insert) end = range.start + op.span.length;
			else if (op.kind == EditKind::Replace)
				end = std::max(range.end, static_cast<Offset>(range.start + op.span.length));

			touchStart = touched ? std::min(touchStart, range.start) : range.start;
			touchEnd = touched ? std::max(touchEnd, end) : end;
			touched = true;
		}
		if (!replacements) {
			mutated = applyStagedOperationNoVersionBump(op, transaction.buffer()) || mutated;
			continue;
		}
		// Keep the original erase/insert order for checkpoint offsets.
		if (!op.range.empty()) {
			mLength -= op.range.length();
			if (mLazyLineIndexComplete) shiftLazyLineIndexForEraseWithoutLineBreak(op.range.start, op.range.length());
			else
				invalidateLazyLineIndexFrom(op.range.start);
		}
		mLength += op.span.length;
		shiftLazyLineIndexForInsertWithoutLineBreak(op.range.start, op.span.length);
	}
	if (replacements) {
		mPieces = std::move(replacements);
		markDirty();
		mutated = true;
	}

	if (!mutated) {
		result.status = CommitStatus::NoOp;
		return result;
	}

	bumpVersion();
	result.status = CommitStatus::Applied;
	result.actualVersion = mVersion;
	result.change.changed = true;
	result.change.oldVersion = oldVersion;
	result.change.newVersion = mVersion;
	result.change.oldLength = oldLength;
	result.change.newLength = mLength;
	if (touched) result.change.touchedRange = Range(touchStart, touchEnd).normalized();
	return result;
}

CommitResult TextDocument::tryApplyReplacements(const std::vector<Range> &ranges, std::string_view replacement, std::size_t expectedVersion) {
	CommitResult result;
	result.expectedVersion = expectedVersion;
	result.actualVersion = mVersion;
	if (!matchesVersion(expectedVersion)) {
		result.status = CommitStatus::VersionConflict;
		return result;
	}
	if (ranges.empty()) return result;

	Offset newLength = mLength;
	Offset previousEnd = 0;
	bool changesText = false;

	for (const Range &range : ranges) {
		if (range.start > range.end || range.end > mLength || range.start < previousEnd) return result;
		newLength -= range.length();
		if (replacement.size() > static_cast<std::size_t>(-1) - newLength) return result;
		newLength += replacement.size();
		previousEnd = range.end;
		changesText = changesText || !range.empty() || !replacement.empty();
	}
	if (!changesText) return result;

	std::string finalText;
	finalText.reserve(newLength);
	std::size_t pieceIndex = 0;
	Offset pieceOffset = 0;
	Offset sourceOffset = 0;

	for (const Range &range : ranges) {
		while (sourceOffset < range.start) {
			if (pieceIndex >= pieceCount()) return result;
			const PieceChunkView chunk = pieceChunk(pieceIndex);
			if (chunk.data == nullptr || pieceOffset >= chunk.length) {
				++pieceIndex;
				pieceOffset = 0;
				continue;
			}
			const Offset copyLength = std::min(range.start - sourceOffset, chunk.length - pieceOffset);
			finalText.append(chunk.data + pieceOffset, copyLength);
			sourceOffset += copyLength;
			pieceOffset += copyLength;
		}
		while (sourceOffset < range.end) {
			if (pieceIndex >= pieceCount()) return result;
			const PieceChunkView chunk = pieceChunk(pieceIndex);
			if (chunk.data == nullptr || pieceOffset >= chunk.length) {
				++pieceIndex;
				pieceOffset = 0;
				continue;
			}
			const Offset skipLength = std::min(range.end - sourceOffset, chunk.length - pieceOffset);
			sourceOffset += skipLength;
			pieceOffset += skipLength;
		}
		if (!replacement.empty()) finalText.append(replacement.data(), replacement.size());
	}
	while (sourceOffset < mLength) {
		if (pieceIndex >= pieceCount()) return result;
		const PieceChunkView chunk = pieceChunk(pieceIndex);
		if (chunk.data == nullptr || pieceOffset >= chunk.length) {
			++pieceIndex;
			pieceOffset = 0;
			continue;
		}
		const Offset copyLength = std::min(mLength - sourceOffset, chunk.length - pieceOffset);
		finalText.append(chunk.data + pieceOffset, copyLength);
		sourceOffset += copyLength;
		pieceOffset += copyLength;
	}
	if (finalText.size() != newLength) return result;

	const Offset oldLength = mLength;
	const std::size_t oldVersion = mVersion;
	mOriginalBuffer = std::make_shared<std::string>(std::move(finalText));
	mMappedOriginal.reset();
	mAddBuffer.clear();
	mPieces = std::make_shared<std::vector<Piece>>();
	mLength = newLength;
	if (mLength != 0) mPieces->emplace_back(BufferKind::Original, 0, mLength);
	mMaterializedText.clear();
	mCacheDirty = mLength != 0;
	resetLazyLineIndex();
	mEditedLineStarts.reset();
	bumpVersion();

	result.status = CommitStatus::Applied;
	result.actualVersion = mVersion;
	result.change.changed = true;
	result.change.touchedRange = Range(ranges.front().start, std::max(oldLength, mLength));
	result.change.oldLength = oldLength;
	result.change.newLength = mLength;
	result.change.oldVersion = oldVersion;
	result.change.newVersion = mVersion;
	return result;
}

void TextDocument::insert(Offset offset, std::string_view text) {
	if (text.empty()) return;
	if (insertAddSpanNoVersionBump(offset, mAddBuffer.append(text))) bumpVersion();
}

void TextDocument::erase(Range range) {
	if (eraseNoVersionBump(range)) bumpVersion();
}

void TextDocument::replace(Range range, std::string_view text) {
	if (replaceNoVersionBump(range, text)) bumpVersion();
}

bool TextDocument::setTextNoVersionBump(std::string_view text) {
	if (text == this->text()) return false;
	initializeFromOriginal(text, false);
	return true;
}

void TextDocument::bumpVersion() noexcept {
	++mVersion;
}

void TextDocument::markDirty() noexcept {
	mCacheDirty = true;
}

void TextDocument::ensureUniquePieces() {
	if (!mPieces) {
		mPieces = std::make_shared<std::vector<Piece>>();
		return;
	}
	if (mPieces.use_count() != 1) mPieces = std::make_shared<std::vector<Piece>>(*mPieces);
}

void TextDocument::ensureMaterialized() const noexcept {
	if (!mCacheDirty) return;

	mMaterializedText.clear();
	mMaterializedText.reserve(mLength);
	const std::size_t count = pieceCount();
	for (std::size_t i = 0; i < count; ++i) {
		const PieceChunkView chunk = pieceChunk(i);
		if (chunk.length != 0) mMaterializedText.append(chunk.data, chunk.length);
	}
	mCacheDirty = false;
}

const char *TextDocument::originalData() const noexcept {
	return mMappedOriginal.mapped() ? mMappedOriginal.data() : (mOriginalBuffer != nullptr ? mOriginalBuffer->data() : nullptr);
}

bool TextDocument::applyOperationNoVersionBump(const EditOperation &operation) {
	switch (operation.kind) {
		case EditKind::SetText:
			return setTextNoVersionBump(operation.text);
		case EditKind::Insert:
			if (operation.text.empty()) return false;
			return insertAddSpanNoVersionBump(operation.range.start, mAddBuffer.append(operation.text));
		case EditKind::Erase:
			return eraseNoVersionBump(operation.range);
		case EditKind::Replace:
			return replaceNoVersionBump(operation.range, operation.text);
	}
	return false;
}

bool TextDocument::applyStagedOperationNoVersionBump(const StagedEditOperation &operation, const StagedAddBuffer &buffer) {
	switch (operation.kind) {
		case EditKind::SetText:
			return setTextNoVersionBump(buffer.sliceText(operation.span));
		case EditKind::Insert:
			if (operation.span.empty()) return false;
			return insertAddSpanNoVersionBump(operation.range.start, mAddBuffer.append(buffer.sliceText(operation.span)));
		case EditKind::Erase:
			return eraseNoVersionBump(operation.range);
		case EditKind::Replace:
			return replaceNoVersionBump(operation.range, buffer.sliceText(operation.span));
	}
	return false;
}

std::size_t TextDocument::splitAt(Offset offset) {
	Offset start;
	const std::size_t index = pieceIndexAt(offset, start);
	if (offset == start || index == pieceCount()) return index;

	Piece right = (*mPieces)[index];
	right.sourceStart += offset - start;
	mPieces->insert(mPieces->begin() + static_cast<std::ptrdiff_t>(index + 1), right);
	(*mPieces)[index].end = mPieces->back().end - mLength + offset;
	return index + 1;
}

bool TextDocument::eraseNoVersionBump(Range range) {
	Range bounded = range.clamped(mLength);
	if (bounded.empty()) return false;
	bool preserveLazyLineIndex = false;
	if (!hasEditedLineStartIndex() && mLazyLineIndexComplete && bounded.length() <= kLazyLineIndexEraseProbeLimit) {
		const char *directData = directTextData();
		const std::size_t removedLineBreaks = directData != nullptr ? lineindex::directCountLineBreaksInRange(directData, mLength, bounded.start, bounded.end)
		                                                            : lineindex::piecewiseCountLineBreaksInRange(*this, bounded.start, bounded.end);
		const bool createsCrLf = bounded.start > 0 && bounded.end < mLength && charAt(bounded.start - 1) == '\r' && charAt(bounded.end) == '\n';
		preserveLazyLineIndex = removedLineBreaks == 0 && !createsCrLf;
	}

	ensureUniquePieces();
	const std::size_t startIndex = splitAt(bounded.start);
	const std::size_t endIndex = splitAt(bounded.end);
	const Offset removed = bounded.length();
	auto &pieces = *mPieces;
	pieces.erase(pieces.begin() + static_cast<std::ptrdiff_t>(startIndex), pieces.begin() + static_cast<std::ptrdiff_t>(endIndex));
	// Shift only the shorter side. Keeping the last end moves the origin instead.
	if (startIndex < pieces.size() - startIndex) {
		for (std::size_t i = 0; i < startIndex; ++i) pieces[i].end += removed;
	} else {
		for (std::size_t i = startIndex; i < pieces.size(); ++i) pieces[i].end -= removed;
	}
	mLength -= removed;
	mergeAdjacentPiecesAt(startIndex);
	if (preserveLazyLineIndex) shiftLazyLineIndexForEraseWithoutLineBreak(bounded.start, bounded.length());
	else
		invalidateLazyLineIndexFrom(bounded.start);
	if (hasEditedLineStartIndex()) updateEditedLineStartIndexForErase(bounded);
	markDirty();
	return true;
}

bool TextDocument::replaceNoVersionBump(Range range, std::string_view text) {
	Range bounded = range.clamped(mLength);
	bool removed = eraseNoVersionBump(bounded);
	bool inserted = false;
	if (!text.empty()) inserted = insertAddSpanNoVersionBump(bounded.start, mAddBuffer.append(text));
	return inserted || removed;
}

bool TextDocument::insertAddSpanNoVersionBump(Offset offset, TextSpan span) {
	Offset logical = clampOffset(offset);

	if (span.empty()) return false;
	ensureUniquePieces();
	std::size_t index = splitAt(logical);
	auto &pieces = *mPieces;
	// Consecutive typing extends the preceding add-buffer piece in place.
	if (index > 0 && pieces[index - 1].source == BufferKind::Add &&
	    pieces[index - 1].sourceStart + lineindex::pieceLength(pieces, index - 1, mLength) == span.start) {
		--index;
	} else {
		const Offset origin = pieces.empty() ? 0 : pieces.back().end - mLength;
		pieces.emplace(pieces.begin() + static_cast<std::ptrdiff_t>(index), BufferKind::Add, span.start, origin + logical);
	}
	if (index < pieces.size() - index) {
		for (std::size_t i = 0; i < index; ++i) pieces[i].end -= span.length;
	} else {
		for (std::size_t i = index; i < pieces.size(); ++i) pieces[i].end += span.length;
	}
	mLength += span.length;
	std::string_view inserted(mAddBuffer.text().data() + span.start, span.length);
	bool insertedLineBreak = false;
	for (char ch : inserted) {
		if (isLineBreakChar(ch)) {
			insertedLineBreak = true;
			break;
		}
	}
	if (insertedLineBreak) invalidateLazyLineIndexFrom(logical);
	else
		shiftLazyLineIndexForInsertWithoutLineBreak(logical, span.length);
	if (hasEditedLineStartIndex()) updateEditedLineStartIndexForInsert(logical, inserted);
	markDirty();
	return true;
}

void TextDocument::mergeAdjacentPiecesAt(std::size_t index) {
	if (index == 0 || index >= mPieces->size()) return;
	Piece &left = (*mPieces)[index - 1];
	const Piece &right = (*mPieces)[index];
	if (left.source == right.source && left.sourceStart + lineindex::pieceLength(*mPieces, index - 1, mLength) == right.sourceStart) {
		left.end = right.end;
		mPieces->erase(mPieces->begin() + static_cast<std::ptrdiff_t>(index));
	}
}

} // namespace editor
} // namespace mr
