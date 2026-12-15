#include "MRFileEditor.hpp"
#include "../../app/MRPrivilegedFileBroker.hpp"
#include "../../config/settings/MRSettingsStorage.hpp"
#include "../../mrmac/MRMacroRunner.hpp"
#include "../../app/commands/MRWindowCommands.hpp"
#include "../MREditWindow.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <fstream>
#include <filesystem>
#include <fcntl.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <copyfile.h>
#endif

namespace {
bool writeBytes(int descriptor, const char *data, std::size_t length) {
	while (length > 0) {
		const std::size_t part = std::min<std::size_t>(length, 1u << 30);
		const ssize_t written = ::write(descriptor, data, part);
		if (written < 0 && errno == EINTR) continue;
		if (written <= 0) {
			if (!written) errno = EIO;
			return false;
		}
		data += written;
		length -= static_cast<std::size_t>(written);
	}
	return true;
}

bool copyBackupData(int source, int target) {
#if defined(__APPLE__) || defined(__linux__)
#if defined(__APPLE__)
	if (::fcopyfile(source, target, nullptr, COPYFILE_DATA) == 0) return true;
	const int copyError = errno;
#else
	// Both offsets advance on short copies. Verify EOF with a regular read.
	ssize_t copied;
	do {
		copied = ::copy_file_range(source, nullptr, target, nullptr, 1u << 30, 0);
	} while (copied > 0 || (copied < 0 && errno == EINTR));
	const int copyError = copied < 0 ? errno : 0;
#endif
	// Unsupported acceleration is optional. Propagate actual I/O failures.
	switch (copyError) {
		case 0:
		case EXDEV:
		case EINVAL:
		case ENOSYS:
		case EPERM:
		case ENOTTY:
		case ENOTSUP:
#if ENOTSUP != EOPNOTSUPP
		case EOPNOTSUPP:
#endif
			break;
		default:
			return false;
	}
#if defined(__APPLE__)
	// fcopyfile does not report how much of the temporary file it wrote.
	if (::lseek(source, 0, SEEK_SET) < 0 || ::lseek(target, 0, SEEK_SET) < 0 || ::ftruncate(target, 0) != 0) return false;
#endif
#endif
	char bytes[64 * 1024];
	for (;;) {
		const ssize_t count = ::read(source, bytes, sizeof(bytes));
		if (count < 0 && errno == EINTR) continue;
		if (count <= 0) return count == 0;
		if (!writeBytes(target, bytes, static_cast<std::size_t>(count))) return false;
	}
}

bool canSaveTextVerbatim(const mr::editor::TextDocument &document, const MRTextSaveOptions &options) {
	if (options.eofCtrlZ || (options.eofCrLf && !options.legacyLineEndings)) return false;
	char previous = 0;
	for (std::size_t i = 0; i < document.pieceCount(); ++i) {
		const auto piece = document.pieceChunk(i);
		if (!piece.length) continue;
		const std::string_view text(piece.data, piece.length);
		if (!options.useTabs && text.find('\t') != std::string_view::npos) return false;
		if (!options.legacyLineEndings && text.find('\r') != std::string_view::npos) return false;
		if (options.legacyLineEndings || options.truncateTrailingWhitespace) {
			std::size_t start = 0;
			const char delimiter = options.legacyLineEndings ? '\r' : '\n';
			while (start < text.size()) {
				const std::size_t end = text.find(delimiter, start);
				const std::size_t limit = end == std::string_view::npos ? text.size() : end;
				if (options.legacyLineEndings && std::memchr(piece.data + start, '\n', limit - start)) return false;
				if (end == std::string_view::npos) break;
				const char last = end ? text[end - 1] : previous;
				if (options.truncateTrailingWhitespace && (last == ' ' || last == '\t' || last == '\v' || last == '\f')) return false;
				start = end + 1;
				if (options.legacyLineEndings) {
					// A split CRLF goes through the incremental normalizer.
					if (start == text.size() || text[start] != '\n') return false;
					++start;
				}
			}
		}
		previous = text.back();
	}
	return previous == '\n';
}
} // namespace

bool MRFileEditor::resolveSaveOptionsForPath(const char *path, MRTextSaveOptions &options, std::size_t *optionsHash) const {
	options = effectiveTextSaveOptionsForPath(path != nullptr ? path : "", optionsHash);
	if (mForceBinarySave) options.binaryMode = true;
	return true;
}

void MRFileEditor::invalidateSaveNormalizationCache() noexcept {
	mSaveNormalizationCache.valid = false;
	mSaveNormalizationCache.documentId = 0;
	mSaveNormalizationCache.version = 0;
	mSaveNormalizationCache.optionsHash = 0;
	mSaveNormalizationCache.sourceBytes = 0;
}

void MRFileEditor::noteSaveNormalizationThroughput(std::size_t sourceBytes, double runMicros) noexcept {
	if (sourceBytes == 0 || runMicros <= 0.0) return;
	const double sampleBytesPerMicro = static_cast<double>(sourceBytes) / std::max(1.0, runMicros);
	if (mSaveNormalizationThroughputBytesPerMicro <= 0.0) mSaveNormalizationThroughputBytesPerMicro = sampleBytesPerMicro;
	else
		mSaveNormalizationThroughputBytesPerMicro = mSaveNormalizationThroughputBytesPerMicro * 0.75 + sampleBytesPerMicro * 0.25;
	++mSaveNormalizationThroughputSamples;
}

bool MRFileEditor::canSaveInPlace() const {
	std::string persistentName;

	if (mReadOnly || !hasPersistentFileName()) return false;
	persistentName = trimAscii(fileName);
	if (upperAscii(persistentName) == "?NO-FILE?") return false;
	if (looksLikeUri(persistentName)) return false;
	return true;
}

bool MRFileEditor::canSaveAs() const {
	return !mReadOnly;
}

bool MRFileEditor::loadMappedFile(TStringView path, std::string &error) {
	MRTextBufferModel::Document document;
	const auto mapStartedAt = std::chrono::steady_clock::now();

	mLastLoadTiming = LoadTiming();
	if (!document.loadMappedFile(path, error)) {
		if (!mrPrivilegedFileBrokerAvailable()) return false;
		int fileDescriptor = mrPrivilegedFileBrokerOpenReadOnly(path, error);
		if (fileDescriptor < 0 || !document.loadMappedFile(fileDescriptor, path, error)) return false;
	}
	const double mappedLoadMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - mapStartedAt).count();
	const std::size_t lines = document.estimatedLineCount();

	mLastLoadTiming.valid = true;
	mLastLoadTiming.bytes = document.length();
	mLastLoadTiming.lines = lines;
	mLastLoadTiming.linesExact = document.exactLineCountKnown();
	mLastLoadTiming.mappedLoadMs = mappedLoadMs;
	mLastLoadTiming.lineCountMs = 0.0;
	mLastSavedPath.clear();
	setPersistentFileName(path);
	if (!adoptCommittedDocument(document, 0, 0, 0, false)) {
		clearPersistentFileName();
		mLastLoadTiming = LoadTiming();
		error = "Unable to adopt mapped document.";
		return false;
	}
	mBufferModel.clearUndoRedo();
	scheduleLineIndexWarmupIfNeeded();
	return true;
}

Boolean MRFileEditor::saveInPlace() noexcept {
	if (!canSaveInPlace()) return False;
	Boolean ok = writeDocumentToPath(fileName) ? True : False;
	if (ok == True) setDocumentModified(false);
	return ok;
}

Boolean MRFileEditor::saveAsWithPrompt() noexcept {
	char saveName[MAXPATH];

	if (!canSaveAs()) return False;
	if (hasPersistentFileName()) strnzcpy(saveName, fileName, sizeof(saveName));
	else
		initRememberedLoadDialogPath(MRDialogHistoryScope::EditorSaveAs, saveName, sizeof(saveName), "*.*");
	if (TEditor::editorDialog(edSaveAs, saveName) == cmCancel) return False;
	fexpand(saveName);
	if (!samePath(saveName, fileName) && !confirmOverwriteForSaveAs(saveName)) return False;
	if (!writeDocumentToPath(saveName)) return False;
	rememberLoadDialogPath(MRDialogHistoryScope::EditorSaveAs, saveName);
	setPersistentFileName(saveName);
	if (owner != nullptr) message((TView *)owner, evBroadcast, cmUpdateTitle, 0);
	setDocumentModified(false);
	return True;
}

Boolean MRFileEditor::saveAsWithoutOverwritePrompt() noexcept {
	char saveName[MAXPATH];

	if (!canSaveAs()) return False;
	if (hasPersistentFileName()) strnzcpy(saveName, fileName, sizeof(saveName));
	else
		initRememberedLoadDialogPath(MRDialogHistoryScope::EditorSaveAs, saveName, sizeof(saveName), "*.*");
	if (TEditor::editorDialog(edSaveAs, saveName) == cmCancel) return False;
	fexpand(saveName);
	if (!writeDocumentToPath(saveName)) return False;
	rememberLoadDialogPath(MRDialogHistoryScope::EditorSaveAs, saveName);
	setPersistentFileName(saveName);
	if (owner != nullptr) message((TView *)owner, evBroadcast, cmUpdateTitle, 0);
	setDocumentModified(false);
	return True;
}

bool MRFileEditor::hasBeenSavedInSession() const noexcept {
	return !mLastSavedPath.empty();
}

void MRFileEditor::updateAutosaveState() {
	if (!isDocumentModified()) {
		if (mAutosaveTimer != nullptr) killTimer(mAutosaveTimer);
		mAutosaveTimer = nullptr;
		mAutosaveDirtySince = {};
		return;
	}
	const auto now = std::chrono::steady_clock::now();
	if (mAutosaveDirtySince == std::chrono::steady_clock::time_point()) mAutosaveDirtySince = now;
	mAutosaveLastActivity = now;
	if (mAutosaveTimer == nullptr) mAutosaveTimer = setTimer(1000, 1000);
}

void MRFileEditor::autosaveIfDue() {
	if (!isDocumentModified()) {
		updateAutosaveState();
		return;
	}
	if (!canSaveInPlace()) return;
	MREditSetupSettings settings;
	effectiveEditSetupSettingsForPath(fileName, settings);
	const auto now = std::chrono::steady_clock::now();
	const bool inactivityDue = settings.autosaveInactivitySeconds > 0 && now - mAutosaveLastActivity >= std::chrono::seconds(settings.autosaveInactivitySeconds);
	const bool intervalDue = settings.autosaveIntervalSeconds > 0 && now - mAutosaveDirtySince >= std::chrono::seconds(settings.autosaveIntervalSeconds);
	if (!inactivityDue && !intervalDue) return;
	if (writeDocumentToPath(fileName, false)) {
		mBufferModel.markSaved();
		clearDirtyRanges();
		updateAutosaveState();
		syncFromEditorState(false);
	} else {
		// Retry after a full configured period, without opening a modal dialog.
		mAutosaveDirtySince = now;
		mAutosaveLastActivity = now;
	}
}

bool MRFileEditor::writeDocumentToPath(const char *targetPath, bool interactive) {
	MRTextSaveOptions saveOptions;
	MREditSetupSettings settings;
	effectiveEditSetupSettingsForPath(targetPath != nullptr ? targetPath : "", settings);
	if (!mPreSaveMacroActive && !settings.preSaveMacro.empty()) {
		MREditWindow *targetWindow = dynamic_cast<MREditWindow *>(owner);
		mPreSaveMacroActive = true;
		static_cast<void>(runFileProfileMacro(settings.preSaveMacro, targetWindow, "Pre-save"));
		mPreSaveMacroActive = false;
	}
	const std::size_t pieceCount = mBufferModel.document().pieceCount();
	const bool backupEnabled = settings.backupFiles && settings.backupMethod != "OFF" &&
	                           (settings.backupFrequency == "EVERY_SAVE" || !samePath(mLastSavedPath.c_str(), targetPath));
	const bool privilegedSave = targetPath != nullptr && mrPrivilegedFileBrokerAllowsPath(targetPath);
	const bool brokerBackup = privilegedSave && backupEnabled && settings.backupMethod == "BAK_FILE" && settings.backupExtension == "bak";
	int outputDescriptor = -1;
	std::string saveError;
	std::string temporaryTargetPath;
	std::string temporaryBackupPath;
	std::string outputTargetPath = targetPath != nullptr ? targetPath : "";
	std::filesystem::path backupPath;
	struct stat originalStatus {};
	const bool targetExists = ::stat(outputTargetPath.c_str(), &originalStatus) == 0;

	resolveSaveOptionsForPath(targetPath, saveOptions);
	auto failWrite = [&]() -> bool {
		if (saveError.empty()) saveError = std::strerror(errno);
		if (outputDescriptor >= 0) {
			::close(outputDescriptor);
			outputDescriptor = -1;
		}
		if (privilegedSave) mrPrivilegedFileBrokerAbortSave();
		if (!temporaryTargetPath.empty()) ::unlink(temporaryTargetPath.c_str());
		if (!temporaryBackupPath.empty()) ::unlink(temporaryBackupPath.c_str());
		mrLogMessage("Save failed for " + outputTargetPath + ": " + saveError);
		if (interactive) TEditor::editorDialog(edWriteError, targetPath);
		else mr::messageline::postAutoTimed(mr::messageline::Owner::DialogInteraction, "Autosave failed: " + outputTargetPath + ": " + saveError, mr::messageline::Kind::Warning, mr::messageline::kPriorityMedium);
		return false;
	};
	if (outputTargetPath.empty() || (targetExists && !S_ISREG(originalStatus.st_mode))) {
		saveError = "Save target is not a regular file.";
		return failWrite();
	}
	if (targetExists && !privilegedSave) {
		if (::access(outputTargetPath.c_str(), W_OK) != 0) return failWrite();
		std::error_code error;
		outputTargetPath = std::filesystem::canonical(outputTargetPath, error).string();
		if (error) {
			saveError = error.message();
			return failWrite();
		}
	}
	if (backupEnabled && !brokerBackup) {
		backupPath = outputTargetPath;
		if (settings.backupMethod == "DIRECTORY") backupPath = std::filesystem::path(settings.backupDirectory) / backupPath.filename();
		else backupPath.replace_extension("." + settings.backupExtension);
		std::error_code error;
		if (backupPath == std::filesystem::path(outputTargetPath) || std::filesystem::equivalent(backupPath, outputTargetPath, error)) {
			saveError = "Backup path identifies the original file.";
			return failWrite();
		}
	}
	if (privilegedSave) {
		if (!mrPrivilegedFileBrokerBeginSave(targetPath, brokerBackup, outputDescriptor, saveError)) return failWrite();
	} else {
		temporaryTargetPath = outputTargetPath + ".mr-save-XXXXXX";
		outputDescriptor = ::mkstemp(temporaryTargetPath.data());
		if (outputDescriptor < 0) {
			temporaryTargetPath.clear();
			return failWrite();
		}
		if (targetExists && ::fchmod(outputDescriptor, originalStatus.st_mode & 07777) != 0) return failWrite();
	}
	auto finishWrite = [&]() -> bool {
		if (::fsync(outputDescriptor) != 0) return failWrite();
		if (::close(outputDescriptor) != 0) {
			outputDescriptor = -1;
			return failWrite();
		}
		outputDescriptor = -1;
		if (backupEnabled && !brokerBackup && (targetExists || privilegedSave)) {
			// Copy to a new inode: an older backup may still back a mapped document.
			temporaryBackupPath = backupPath.string() + ".mr-backup-XXXXXX";
			int backupDescriptor = ::mkstemp(temporaryBackupPath.data());
			if (backupDescriptor < 0) {
				temporaryBackupPath.clear();
				return failWrite();
			}
			int sourceDescriptor = privilegedSave ? mrPrivilegedFileBrokerOpenReadOnly(targetPath, saveError) : ::open(outputTargetPath.c_str(), O_RDONLY | O_CLOEXEC);
			bool copied = sourceDescriptor >= 0 && copyBackupData(sourceDescriptor, backupDescriptor);
			if (!copied) saveError = std::strerror(errno);
			if (sourceDescriptor >= 0) ::close(sourceDescriptor);
			if (copied && ::fsync(backupDescriptor) != 0) { saveError = std::strerror(errno); copied = false; }
			if (::close(backupDescriptor) != 0) { saveError = std::strerror(errno); copied = false; }
			if (!copied || ::rename(temporaryBackupPath.c_str(), backupPath.c_str()) != 0) return failWrite();
			temporaryBackupPath.clear();
		}
		if (privilegedSave) {
			if (!mrPrivilegedFileBrokerCommitSave(saveError)) return failWrite();
		} else if (::rename(temporaryTargetPath.c_str(), outputTargetPath.c_str()) != 0) return failWrite();
		temporaryTargetPath.clear();
		mLastSavedPath = targetPath;
		return true;
	};

	const auto normalizeStartedAt = std::chrono::steady_clock::now();
	const auto &document = mBufferModel.document();
	const std::size_t sourceBytes = document.length();
	constexpr std::size_t flushThresholdBytes = 256 * 1024;
	const bool verbatim = saveOptions.binaryMode || canSaveTextVerbatim(document, saveOptions);
	[[maybe_unused]] std::size_t position = 0;
	MRTextSaveStreamState normalizeState;
	std::string outputBuffer;
	auto flushOutput = [&]() -> bool {
		if (outputBuffer.empty()) return true;
		const bool written = writeBytes(outputDescriptor, outputBuffer.data(), outputBuffer.size());
		outputBuffer.clear();
		return written;
	};

	if (!verbatim || pieceCount > 1) outputBuffer.reserve(std::min(sourceBytes, flushThresholdBytes) + 1024);
	for (std::size_t i = 0; i < pieceCount; ++i) {
		const auto chunk = document.pieceChunk(i);
		if (chunk.length == 0) continue;
		if (verbatim) {
			if (pieceCount > 1 && chunk.length < flushThresholdBytes) {
				outputBuffer.append(chunk.data, chunk.length);
				position += chunk.length;
				if (outputBuffer.size() >= flushThresholdBytes && !flushOutput()) return failWrite();
				continue;
			}
			if (!flushOutput()) return failWrite();
			std::size_t offset = 0;
#if defined(__linux__)
			if (document.hasMappedOriginal() && chunk.length >= flushThresholdBytes && !privilegedSave) {
				// Write the partial 64 KiB block before offering a bulk transfer.
				constexpr std::size_t alignment = 64 * 1024;
				offset = (alignment - position % alignment) % alignment;
				if (offset && !writeBytes(outputDescriptor, chunk.data, offset)) return failWrite();
				offset += document.copyMappedPieceTo(outputDescriptor, i, offset);
			}
#endif
			if (!writeBytes(outputDescriptor, chunk.data + offset, chunk.length - offset)) return failWrite();
			position += chunk.length;
			continue;
		}
		// A single mapped piece can span the entire file. Keep one stream
		// state across slices, including a pending CR or trailing Ctrl-Z.
		std::string_view remaining(chunk.data, chunk.length);
		while (!remaining.empty()) {
			const std::size_t count = std::min(remaining.size(), flushThresholdBytes);
			appendNormalizedTextSaveChunk(remaining.substr(0, count), saveOptions, normalizeState, outputBuffer);
			remaining.remove_prefix(count);
			if (outputBuffer.size() >= flushThresholdBytes && !flushOutput()) return failWrite();
		}
	}
	if (!verbatim) finalizeNormalizedTextSaveStream(saveOptions, normalizeState, outputBuffer);
	if (!flushOutput()) return failWrite();

	if (!saveOptions.binaryMode) noteSaveNormalizationThroughput(sourceBytes, static_cast<double>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - normalizeStartedAt).count()));
	return finishWrite();
}


Boolean MRFileEditor::confirmSaveOrDiscardUntitled() {
	const char *detail = nullptr;
	std::string persistentName;

	if (hasPersistentFileName()) {
		persistentName = trimAscii(fileName);
		if (!persistentName.empty() && upperAscii(persistentName) != "?NO-FILE?") detail = persistentName.c_str();
	}
	const mr::dialogs::UnsavedChangesChoice choice = mr::dialogs::showUnsavedChangesDialog("Save As", "Window has unsaved changes.", detail);
	switch (choice) {
		case mr::dialogs::UnsavedChangesChoice::Save:
			return saveAsWithPrompt();
		case mr::dialogs::UnsavedChangesChoice::Discard:
			setDocumentModified(false);
			return True;
		default:
			return False;
	}
}

Boolean MRFileEditor::confirmSaveOrDiscardNamed() {
	const mr::dialogs::UnsavedChangesChoice choice = mr::dialogs::showUnsavedChangesDialog("Save", "Save changes to:", fileName);
	switch (choice) {
		case mr::dialogs::UnsavedChangesChoice::Save:
			return saveInPlace();
		case mr::dialogs::UnsavedChangesChoice::Discard:
			setDocumentModified(false);
			return True;
		default:
			return False;
	}
}
