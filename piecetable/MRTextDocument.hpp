#ifndef MRTEXTDOCUMENT_HPP
#define MRTEXTDOCUMENT_HPP

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mr {
namespace editor {

using Offset = std::size_t;

struct Range {
	Offset start;
	Offset end;

	Range() noexcept : start(0), end(0) {
	}

	Range(Offset aStart, Offset aEnd) noexcept : start(aStart), end(aEnd) {
	}

	[[nodiscard]] bool empty() const noexcept;
	[[nodiscard]] Offset length() const noexcept;
	void normalize() noexcept;
	[[nodiscard]] Range normalized() const noexcept;
	[[nodiscard]] Range clamped(Offset maxOffset) const noexcept;
};

struct Cursor {
	Offset offset;

	Cursor() noexcept : offset(0) {
	}

	explicit Cursor(Offset aOffset) noexcept : offset(aOffset) {
	}

	void clamp(Offset maxOffset) noexcept;
};

struct Selection {
	Offset anchor;
	Offset cursor;

	Selection() noexcept : anchor(0), cursor(0) {
	}

	Selection(Offset anAnchor, Offset aCursor) noexcept : anchor(anAnchor), cursor(aCursor) {
	}

	[[nodiscard]] bool empty() const noexcept;
	[[nodiscard]] Range range() const noexcept;
	void clamp(Offset maxOffset) noexcept;
};

struct Snapshot {
	std::string text;
	std::size_t version;

	Snapshot() noexcept : text(), version(0) {
	}

	Snapshot(const std::string &aText, std::size_t aVersion) : text(aText), version(aVersion) {
	}
};

enum class BufferKind : unsigned char {
	Original,
	Add
};

struct TextSpan {
	Offset start;
	Offset length;

	TextSpan() noexcept : start(0), length(0) {
	}

	TextSpan(Offset aStart, Offset aLength) noexcept : start(aStart), length(aLength) {
	}

	[[nodiscard]] bool empty() const noexcept;
	[[nodiscard]] Offset end() const noexcept;
	[[nodiscard]] TextSpan clamped(Offset maxLength) const noexcept;
};

// Exclusive ends share an origin equal to the last end minus document length.
// Unsigned differences allow the origin to move in either direction, including
// across zero. Only offsets relative to the origin are ordered and searchable.
struct Piece {
	BufferKind source;
	Offset sourceStart;
	Offset end;

	Piece(BufferKind aSource, Offset aSourceStart, Offset anEnd) noexcept :
	    source(aSource), sourceStart(aSourceStart), end(anEnd) {
	}
};

class MappedFileSource {
 public:
	MappedFileSource() noexcept : mState() {
	}

	bool openReadOnly(const std::string &path, std::string &error);
	// A valid descriptor is owned by the mapped source after this call, including on failure.
	bool openReadOnly(int fileDescriptor, const std::string &path, std::string &error);
	void reset() noexcept;

	[[nodiscard]] bool mapped() const noexcept {
		return static_cast<bool>(mState);
	}

	[[nodiscard]] bool empty() const noexcept {
		return size() == 0;
	}

	[[nodiscard]] std::size_t size() const noexcept;
	[[nodiscard]] const char *data() const noexcept;
	[[nodiscard]] const std::string &path() const noexcept;
	[[nodiscard]] std::string sliceText(TextSpan span) const;
#if defined(__linux__)
	[[nodiscard]] std::size_t copyRangeTo(int target, TextSpan span) const noexcept;
#endif

 private:
	struct State;
	std::shared_ptr<State> mState;
};

class AppendBuffer {
 public:
	AppendBuffer() noexcept : mText(std::make_shared<std::string>()) {
	}

	TextSpan append(std::string_view text);
	void clear() noexcept;

	[[nodiscard]] const std::string &text() const noexcept {
		return *mText;
	}

	[[nodiscard]] std::size_t size() const noexcept {
		return mText != nullptr ? mText->size() : 0;
	}

	[[nodiscard]] std::shared_ptr<const std::string> sharedText() const noexcept {
		return mText;
	}

	void setSharedText(const std::shared_ptr<const std::string> &text) noexcept;

	[[nodiscard]] std::string sliceText(TextSpan span) const;

 private:
	void ensureUnique();

	std::shared_ptr<std::string> mText;
};

class ReadSnapshot;

// Separate producer-side buffer for future async macro work; commits remain serialized.
class StagedAddBuffer {
 public:
	StagedAddBuffer() noexcept : mText() {
	}

	TextSpan append(std::string_view text);
	void clear() noexcept;

	[[nodiscard]] bool empty() const noexcept {
		return mText.empty();
	}

	[[nodiscard]] std::size_t size() const noexcept {
		return mText.size();
	}

	[[nodiscard]] const std::string &text() const noexcept {
		return mText;
	}

	[[nodiscard]] std::string sliceText(TextSpan span) const;

 private:
	std::string mText;
};

enum class EditKind : unsigned char {
	SetText,
	Insert,
	Erase,
	Replace
};

struct EditOperation {
	EditKind kind;
	Range range;
	std::string text;

	EditOperation() noexcept : kind(EditKind::Replace), range(), text() {
	}

	EditOperation(EditKind aKind, Range aRange, std::string_view aText) : kind(aKind), range(aRange), text(aText) {
	}
};

class EditTransaction {
 public:
	EditTransaction() noexcept : mLabel(), mOperations() {
	}

	explicit EditTransaction(std::string_view label) : mLabel(label), mOperations() {
	}

	[[nodiscard]] const std::string &label() const noexcept {
		return mLabel;
	}

	void setLabel(std::string_view label) {
		mLabel = label;
	}

	[[nodiscard]] bool empty() const noexcept {
		return mOperations.empty();
	}

	[[nodiscard]] const std::vector<EditOperation> &operations() const noexcept {
		return mOperations;
	}

	void setText(std::string_view text);
	void insert(Offset offset, std::string_view text);
	void erase(Range range);
	void replace(Range range, std::string_view text);

 private:
	std::string mLabel;
	std::vector<EditOperation> mOperations;
};

struct StagedEditOperation {
	EditKind kind;
	Range range;
	TextSpan span;

	StagedEditOperation() noexcept : kind(EditKind::Replace), range(), span() {
	}

	StagedEditOperation(EditKind aKind, Range aRange, TextSpan aSpan) noexcept : kind(aKind), range(aRange), span(aSpan) {
	}
};

class StagedEditTransaction {
 public:
	StagedEditTransaction() noexcept : mBaseVersion(0), mLabel(), mAddBuffer(), mOperations() {
	}

	explicit StagedEditTransaction(std::size_t aBaseVersion, std::string_view label = {}) : mBaseVersion(aBaseVersion), mLabel(label), mAddBuffer(), mOperations() {
	}

	explicit StagedEditTransaction(const Snapshot &snapshot, std::string_view label = {}) : mBaseVersion(snapshot.version), mLabel(label), mAddBuffer(), mOperations() {
	}

	explicit StagedEditTransaction(const ReadSnapshot &snapshot, std::string_view label = {});

	std::size_t baseVersion() const noexcept {
		return mBaseVersion;
	}

	void setBaseVersion(std::size_t value) noexcept {
		mBaseVersion = value;
	}

	[[nodiscard]] const std::string &label() const noexcept {
		return mLabel;
	}

	void setLabel(std::string_view label) {
		mLabel = label;
	}

	[[nodiscard]] bool empty() const noexcept {
		return mOperations.empty();
	}

	[[nodiscard]] const StagedAddBuffer &buffer() const noexcept {
		return mAddBuffer;
	}

	[[nodiscard]] StagedAddBuffer &buffer() noexcept {
		return mAddBuffer;
	}

	[[nodiscard]] const std::vector<StagedEditOperation> &operations() const noexcept {
		return mOperations;
	}

	void setText(std::string_view text);
	void insert(Offset offset, std::string_view text);
	void erase(Range range);
	void replace(Range range, std::string_view text);

 private:
	std::size_t mBaseVersion;
	std::string mLabel;
	StagedAddBuffer mAddBuffer;
	std::vector<StagedEditOperation> mOperations;
};

struct DocumentChangeSet {
	bool changed;
	Range touchedRange;
	Offset oldLength;
	Offset newLength;
	std::size_t oldVersion;
	std::size_t newVersion;

	DocumentChangeSet() noexcept : changed(false), touchedRange(), oldLength(0), newLength(0), oldVersion(0), newVersion(0) {
	}
};

enum class CommitStatus : unsigned char {
	Applied,
	VersionConflict,
	NoOp
};

struct CommitResult {
	CommitStatus status;
	std::size_t expectedVersion;
	std::size_t actualVersion;
	DocumentChangeSet change;

	CommitResult() noexcept : status(CommitStatus::NoOp), expectedVersion(0), actualVersion(0), change() {
	}

	[[nodiscard]] bool applied() const noexcept {
		return status == CommitStatus::Applied;
	}

	[[nodiscard]] bool conflicted() const noexcept {
		return status == CommitStatus::VersionConflict;
	}

	[[nodiscard]] bool changed() const noexcept {
		return change.changed;
	}
};

struct PieceChunkView {
	const char *data;
	Offset length;

	PieceChunkView() noexcept : data(nullptr), length(0) {
	}

	PieceChunkView(const char *aData, Offset aLength) noexcept : data(aData), length(aLength) {
	}
};

struct LineIndexCheckpoint {
	Offset offset;
	std::size_t lineIndex;

	LineIndexCheckpoint() noexcept : offset(0), lineIndex(0) {
	}

	LineIndexCheckpoint(Offset anOffset, std::size_t aLineIndex) noexcept : offset(anOffset), lineIndex(aLineIndex) {
	}
};

struct LineIndexWarmupData {
	std::vector<LineIndexCheckpoint> checkpoints;
	Offset lazyIndexedOffset;
	std::size_t lazyIndexedLine;
	bool lazyLineIndexComplete;
	std::size_t lazyTotalLineCount;

	LineIndexWarmupData() noexcept : checkpoints(), lazyIndexedOffset(0), lazyIndexedLine(0), lazyLineIndexComplete(false), lazyTotalLineCount(1) {
	}
};

enum class LineIndexScanDirection : unsigned char {
	Bof,
	Eof
};

struct LineIndexScanCheckpoint {
	Offset offset;
	std::size_t lineBreakCount;

	LineIndexScanCheckpoint() noexcept : offset(0), lineBreakCount(0) {
	}

	LineIndexScanCheckpoint(Offset anOffset, std::size_t aLineBreakCount) noexcept : offset(anOffset), lineBreakCount(aLineBreakCount) {
	}
};

struct LineIndexScanPacket {
	std::uint64_t reservationId;
	Offset startOffset;
	Offset endOffset;
	std::size_t lineBreakCount;
	std::vector<LineIndexScanCheckpoint> checkpoints;

	LineIndexScanPacket() noexcept : reservationId(0), startOffset(0), endOffset(0), lineBreakCount(0), checkpoints() {
	}
};

struct LineIndexScanReservation {
	std::uint64_t reservationId;
	Offset startOffset;
	Offset endOffset;
	LineIndexScanDirection direction;

	LineIndexScanReservation() noexcept : reservationId(0), startOffset(0), endOffset(0), direction(LineIndexScanDirection::Eof) {
	}

	LineIndexScanReservation(std::uint64_t anId, Offset aStartOffset, Offset anEndOffset, LineIndexScanDirection aDirection) noexcept
	    : reservationId(anId), startOffset(aStartOffset), endOffset(anEndOffset), direction(aDirection) {
	}
};

class ReadSnapshot {
 public:
	ReadSnapshot() noexcept;

	[[nodiscard]] std::size_t documentId() const noexcept {
		return mDocumentId;
	}

	[[nodiscard]] std::size_t version() const noexcept {
		return mVersion;
	}

	[[nodiscard]] Offset length() const noexcept;
	[[nodiscard]] bool empty() const noexcept;
	[[nodiscard]] char charAt(Offset pos) const noexcept;
	[[nodiscard]] const std::string &text() const;

	[[nodiscard]] bool hasMappedOriginal() const noexcept {
		return mMappedOriginal.mapped();
	}

	[[nodiscard]] const std::string &mappedPath() const noexcept {
		return mMappedOriginal.path();
	}

	[[nodiscard]] std::size_t addBufferLength() const noexcept;
	[[nodiscard]] std::size_t pieceCount() const noexcept;
	// At EOF return pieceCount() with start set to the document length.
	[[nodiscard]] std::size_t pieceIndexAt(Offset pos, Offset &start) const noexcept;
	[[nodiscard]] PieceChunkView pieceChunk(std::size_t index) const noexcept;

	[[nodiscard]] Offset clampOffset(Offset pos) const noexcept;
	[[nodiscard]] std::size_t lineCount() const noexcept;
	[[nodiscard]] Offset lineStart(Offset pos) const noexcept;
	[[nodiscard]] Offset lineEnd(Offset pos) const noexcept;
	[[nodiscard]] Offset nextLine(Offset pos) const noexcept;
	[[nodiscard]] Offset prevLine(Offset pos) const noexcept;
	[[nodiscard]] std::size_t lineIndex(Offset pos) const noexcept;
	[[nodiscard]] std::size_t estimatedLineIndex(Offset pos) const noexcept;
	[[nodiscard]] Offset lineStartByIndex(std::size_t index) const noexcept;
	[[nodiscard]] std::size_t estimatedLineCount() const noexcept;
	[[nodiscard]] bool exactLineCountKnown() const noexcept;
	[[nodiscard]] std::size_t column(Offset pos) const noexcept;
	[[nodiscard]] std::string lineText(Offset pos) const;
	[[nodiscard]] LineIndexWarmupData completeLineIndexWarmup() const;
	bool warmLineIndexChunk(LineIndexWarmupData &warmup, std::size_t maxStrides, const std::atomic_bool *cancelFlag = nullptr) const;
	bool completeLineIndexWarmup(LineIndexWarmupData &warmup, const std::atomic_bool *cancelFlag = nullptr) const;
	bool scanLineIndexSpan(LineIndexScanPacket &packet, std::uint64_t reservationId, Offset startOffset, Offset endOffset, const std::atomic_bool *cancelFlag = nullptr) const;
	void compactLineIndexForUndo(Offset focusOffset) noexcept;

 private:
	friend class TextDocument;

	bool isLineBreakChar(char ch) const noexcept;
	bool hasEditedLineStartIndex() const noexcept;
	const char *directTextData() const noexcept;
	void resetLazyLineIndex() noexcept;
	bool advanceLine(Offset &offset) const noexcept;
	bool directAdvanceLine(Offset &offset) const noexcept;
	void ensureLazyIndexSeeded() const noexcept;
	void advanceLazyIndexByStride() const noexcept;
	void ensureLazyIndexComplete() const noexcept;
	const char *originalData() const noexcept;
	void ensureMaterialized() const noexcept;

	std::size_t mDocumentId;
	std::size_t mVersion;
	MappedFileSource mMappedOriginal;
	std::shared_ptr<const std::string> mOriginalBuffer;
	std::shared_ptr<const std::string> mAddBuffer;
	std::shared_ptr<const std::vector<Piece>> mPieces;
	Offset mLength;
	mutable bool mCacheDirty;
	mutable std::string mMaterializedText;
	mutable std::vector<LineIndexCheckpoint> mLineIndexCheckpoints;
	mutable Offset mLazyIndexedOffset;
	mutable std::size_t mLazyIndexedLine;
	mutable bool mLazyLineIndexComplete;
	mutable std::size_t mLazyTotalLineCount;
	std::shared_ptr<const std::vector<Offset>> mEditedLineStarts;
};

// The snapshot must outlive the reader. A line view is valid until the
// next read, which can reuse the buffer for a line split across pieces.
class SnapshotLineReader {
 public:
	SnapshotLineReader(const ReadSnapshot &snapshot, std::size_t startLine) noexcept;
	SnapshotLineReader(ReadSnapshot &&, std::size_t) = delete;

	[[nodiscard]] Offset offset() const noexcept {
		return mOffset;
	}

	[[nodiscard]] std::string_view next();
	// Compiler output uses LF records. Keep any CR
	// in the returned view for the consumer to interpret.
	[[nodiscard]] std::string_view nextLfLine();

 private:
	void advancePiece() noexcept;

	const ReadSnapshot &mSnapshot;
	Offset mOffset;
	Offset mPieceStart = 0;
	std::size_t mNextPiece = 0;
	PieceChunkView mPiece;
	std::string mJoinedLine;
};

class TextDocument {
 public:
	TextDocument() noexcept;
	explicit TextDocument(std::string_view text);
	TextDocument(const TextDocument &source);
	TextDocument &operator=(const TextDocument &source);
	TextDocument(TextDocument &&source) noexcept = default;
	TextDocument &operator=(TextDocument &&source) noexcept = default;

	[[nodiscard]] const std::string &text() const noexcept;
	[[nodiscard]] std::string rangeText(Range range) const;
	[[nodiscard]] Offset length() const noexcept;
	[[nodiscard]] bool empty() const noexcept;
	[[nodiscard]] char charAt(Offset pos) const noexcept;
	[[nodiscard]] Snapshot snapshot() const;
	[[nodiscard]] ReadSnapshot readSnapshot() const;
	void restoreFromSnapshot(const ReadSnapshot &snapshot);
	[[nodiscard]] bool adoptLineIndexWarmup(const LineIndexWarmupData &warmup, std::size_t expectedVersion) noexcept;
	[[nodiscard]] std::vector<LineIndexScanReservation> reserveLineIndexScanSpans(Offset focusOffset, std::size_t maximumCount, Offset targetSpanLength);
	void releaseLineIndexScanReservation(std::uint64_t reservationId) noexcept;
	[[nodiscard]] bool adoptLineIndexScanPacket(const LineIndexScanPacket &packet, std::size_t expectedVersion) noexcept;

	[[nodiscard]] std::size_t version() const noexcept {
		return mVersion;
	}

	[[nodiscard]] std::size_t documentId() const noexcept {
		return mDocumentId;
	}

	[[nodiscard]] bool matchesVersion(std::size_t expectedVersion) const noexcept {
		return expectedVersion == mVersion;
	}

	[[nodiscard]] bool matchesSnapshot(const Snapshot &snapshot) const noexcept {
		return matchesVersion(snapshot.version);
	}

	[[nodiscard]] std::size_t originalLength() const noexcept {
		return mMappedOriginal.mapped() ? mMappedOriginal.size() : (mOriginalBuffer != nullptr ? mOriginalBuffer->size() : 0);
	}

	[[nodiscard]] std::size_t addBufferLength() const noexcept {
		return mAddBuffer.size();
	}

	[[nodiscard]] std::size_t pieceCount() const noexcept {
		return mPieces != nullptr ? mPieces->size() : 0;
	}

	bool loadMappedFile(const std::string &path, std::string &error);
	// A valid descriptor is transferred to the document, including when mapping fails.
	bool loadMappedFile(int fileDescriptor, const std::string &path, std::string &error);
	[[nodiscard]] bool hasMappedOriginal() const noexcept {
		return mMappedOriginal.mapped();
	}

	[[nodiscard]] const std::string &mappedPath() const noexcept {
		return mMappedOriginal.path();
	}

	// At EOF return pieceCount() with start set to the document length.
	[[nodiscard]] std::size_t pieceIndexAt(Offset pos, Offset &start) const noexcept;
	[[nodiscard]] PieceChunkView pieceChunk(std::size_t index) const noexcept;
#if defined(__linux__)
	[[nodiscard]] std::size_t copyMappedPieceTo(int target, std::size_t index, std::size_t skip) const noexcept;
#endif

	void setText(std::string_view text);
	[[nodiscard]] CommitResult adoptReadOnlyProjectionText(const std::shared_ptr<const std::string> &text, std::size_t expectedDocumentId, std::size_t expectedVersion);
	void apply(const EditTransaction &transaction);
	[[nodiscard]] CommitResult tryApply(const EditTransaction &transaction, std::size_t expectedVersion);
	[[nodiscard]] CommitResult tryApply(const StagedEditTransaction &transaction);
	[[nodiscard]] CommitResult tryApplyReplacements(const std::vector<Range> &ranges, std::string_view replacement, std::size_t expectedVersion);
	void insert(Offset offset, std::string_view text);
	void erase(Range range);
	void replace(Range range, std::string_view text);

	[[nodiscard]] Offset clampOffset(Offset pos) const noexcept;
	[[nodiscard]] std::size_t lineCount() const noexcept;
	[[nodiscard]] Offset lineStart(Offset pos) const noexcept;
	[[nodiscard]] Offset lineEnd(Offset pos) const noexcept;
	[[nodiscard]] Offset nextLine(Offset pos) const noexcept;
	[[nodiscard]] Offset prevLine(Offset pos) const noexcept;
	[[nodiscard]] std::size_t lineIndex(Offset pos) const noexcept;
	[[nodiscard]] std::size_t estimatedLineIndex(Offset pos) const noexcept;
	[[nodiscard]] Offset lineStartByIndex(std::size_t index) const noexcept;
	[[nodiscard]] bool lineStartByIndexKnown(std::size_t index) const noexcept;
	[[nodiscard]] std::size_t estimatedLineCount() const noexcept;
	[[nodiscard]] bool exactLineCountKnown() const noexcept;
	[[nodiscard]] std::size_t column(Offset pos) const noexcept;
	[[nodiscard]] std::string lineText(Offset pos) const;

 private:
	bool isLineBreakChar(char ch) const noexcept;
	void initializeFromOriginal(std::string_view text, bool bumpVersionFlag);
	void initializeFromMappedSource(const MappedFileSource &source, bool bumpVersionFlag);
	void bumpVersion() noexcept;
	void markDirty() noexcept;
	void ensureMaterialized() const noexcept;
	const char *originalData() const noexcept;
	bool setTextNoVersionBump(std::string_view text);
	bool applyOperationNoVersionBump(const EditOperation &operation);
	bool applyStagedOperationNoVersionBump(const StagedEditOperation &operation, const StagedAddBuffer &buffer);
	bool replaceNoVersionBump(Range range, std::string_view text);
	bool hasEditedLineStartIndex() const noexcept;
	const char *directTextData() const noexcept;
	void rebuildEditedLineStartIndex();
	void updateEditedLineStartIndexForInsert(Offset offset, std::string_view text);
	void updateEditedLineStartIndexForErase(Range range);
	void resetLazyLineIndex() noexcept;
	bool advanceLine(Offset &offset) const noexcept;
	bool directAdvanceLine(Offset &offset) const noexcept;
	void ensureLazyIndexSeeded() const noexcept;
	void advanceLazyIndexByStride() const noexcept;
	void ensureLazyIndexComplete() const noexcept;
	void shiftLazyLineIndexForInsertWithoutLineBreak(Offset offset, Offset length) noexcept;
	void shiftLazyLineIndexForEraseWithoutLineBreak(Offset offset, Offset length) noexcept;
	void invalidateLazyLineIndexFrom(Offset offset) noexcept;
	void clearLineIndexScanLedger() noexcept;
	void ensureUniquePieces();

	std::size_t splitAt(Offset offset);
	bool eraseNoVersionBump(Range range);
	bool insertAddSpanNoVersionBump(Offset offset, TextSpan span);
	void mergeAdjacentPiecesAt(std::size_t index);

	std::shared_ptr<const std::string> mOriginalBuffer;
	MappedFileSource mMappedOriginal;
	AppendBuffer mAddBuffer;
	std::shared_ptr<std::vector<Piece>> mPieces;
	Offset mLength;
	std::size_t mDocumentId;
	std::size_t mVersion;
	mutable bool mCacheDirty;
	mutable std::string mMaterializedText;
	mutable std::vector<LineIndexCheckpoint> mLineIndexCheckpoints;
	mutable Offset mLazyIndexedOffset;
	mutable std::size_t mLazyIndexedLine;
	mutable bool mLazyLineIndexComplete;
	mutable std::size_t mLazyTotalLineCount;
	std::vector<LineIndexScanPacket> mPendingLineIndexScanPackets;
	std::vector<LineIndexScanReservation> mLineIndexScanReservations;
	std::uint64_t mNextLineIndexScanReservationId;
	std::shared_ptr<std::vector<Offset>> mEditedLineStarts;
};

} // namespace editor
} // namespace mr

#endif
