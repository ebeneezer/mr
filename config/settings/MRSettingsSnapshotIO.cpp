#include "../../app/MRVersion.hpp"
#include "../../app/utils/MRFileIOUtils.hpp"
#include "../../app/utils/MRStringUtils.hpp"
#include "MRSettingsEditSetup.hpp"
#include "MRSettingsHistory.hpp"
#include "MRSettingsCompilerProfiles.hpp"
#include "MRSettingsRuntimeState.hpp"
#include "MRSettingsSnapshotIO.hpp"
#include "MRSettingsSourceModel.hpp"
#include "MRSettingsStorage.hpp"
#include "MRSettingsThemesProfiles.hpp"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/types.h>
#include <utility>
#include <vector>

namespace {

static const char *const kWindowColorThemeProfileKey = "WINDOW_COLORTHEME_URI";
static const char *const kSearchTextTypeLiteral = "LITERAL";
static const char *const kSearchTextTypePcre = "PCRE";
static const char *const kSearchTextTypeWord = "WORD";
static const char *const kSearchDirectionForward = "FORWARD";
static const char *const kSearchDirectionBackward = "BACKWARD";
static const char *const kSearchModeStopFirst = "STOP_FIRST_OCCURRENCE";
static const char *const kSearchModePromptNext = "PROMPT_FOR_NEXT_MATCH";
static const char *const kSearchModeListAll = "LIST_ALL_OCCURRENCES";
static const char *const kSarModeReplaceFirst = "REPLACE_FIRST_OCCURRENCE";
static const char *const kSarModePromptEach = "PROMPT_FOR_EACH_REPLACE";
static const char *const kSarModeReplaceAll = "REPLACE_ALL_OCCURRENCES";
static const char *const kSarLeaveCursorEnd = "END_OF_REPLACE_STRING";
static const char *const kSarLeaveCursorStart = "START_OF_REPLACE_STRING";
static const char *const kLogHandlingVolatile = "VOLATILE";
static const char *const kLogHandlingPersist = "PERSIST";
static const char *const kLogHandlingJournalctl = "JOURNALCTL";
static const char *const kCursorBehaviourBoundToText = "BOUND_TO_TEXT";
static const char *const kCursorBehaviourFreeMovement = "FREE_MOVEMENT";
static const char *const kCompilerErrorMessageUnderCode = "UNDER_CODE";
static const char *const kCompilerErrorMessageRightMargin = "RIGHT_MARGIN";
static const char *const kScrollbarVisibilitySmart = "SMART";
static const char *const kScrollbarVisibilityAlways = "ALWAYS";
static const char *const kDialogLastPathKey = "DIALOG_LAST_PATH";
static const char *const kDialogPathHistoryKey = "DIALOG_PATH_HISTORY";
static const char *const kDialogFileHistoryKey = "DIALOG_FILE_HISTORY";

bool setError(std::string *errorMessage, const std::string &message) {
	if (errorMessage != nullptr) *errorMessage = message;
	return false;
}

std::string formatLogHandlingLiteral(MRLogHandling handling) {
	switch (handling) {
		case MRLogHandling::Volatile:
			return kLogHandlingVolatile;
		case MRLogHandling::Persist:
			return kLogHandlingPersist;
		case MRLogHandling::Journalctl:
			return kLogHandlingJournalctl;
	}
	return kLogHandlingVolatile;
}

std::string formatLiveLogScrollDirectionLiteral(MRLiveLogScrollDirection direction) {
	switch (direction) {
		case MRLiveLogScrollDirection::Up:
			return "UP";
		case MRLiveLogScrollDirection::Down:
		default:
			return "DOWN";
	}
}

std::string formatCursorBehaviourLiteral(MRCursorBehaviour behaviour) {
	return behaviour == MRCursorBehaviour::FreeMovement ? kCursorBehaviourFreeMovement : kCursorBehaviourBoundToText;
}

std::string formatCompilerErrorMessagePlacementLiteral(MRCompilerErrorMessagePlacement placement) {
	return placement == MRCompilerErrorMessagePlacement::UnderCode ? kCompilerErrorMessageUnderCode : kCompilerErrorMessageRightMargin;
}

std::string formatApiReferencePlacementLiteral(MRApiReferencePlacement placement) {
	return placement == MRApiReferencePlacement::UnderCode ? "UNDER_CODE" : "RIGHT_MARGIN";
}

std::string formatScrollbarVisibilityLiteral(MRScrollbarVisibility visibility) {
	return visibility == MRScrollbarVisibility::Always ? kScrollbarVisibilityAlways : kScrollbarVisibilitySmart;
}

std::string formatColorOutputModeLiteral(MRColorOutputMode mode) {
	return mode == MRColorOutputMode::TerminalPalette ? "TERMINAL_PALETTE" : "RGB_AUTOMATIC";
}

std::string formatUiIndentStyleLiteral(MRUiIndentStyle style) {
	switch (style) {
		case MRUiIndentStyle::KandR4:
			return "K_AND_R4";
		case MRUiIndentStyle::Allman:
			return "ALLMAN";
		case MRUiIndentStyle::Gnome:
			return "GNOME";
		case MRUiIndentStyle::Whitesmiths:
			return "WHITESMITHS";
		case MRUiIndentStyle::Horstmann:
			return "HORSTMANN";
		case MRUiIndentStyle::KandR:
		default:
			return "K_AND_R";
	}
}

std::string formatFileCompareStartConfigurationLiteral(MRFileCompareStartConfiguration configuration) {
	return configuration == MRFileCompareStartConfiguration::CompareOriginal ? "COMPARE_ORIGINAL" : "ORIGINAL_COMPARE";
}

std::string formatSearchTextType(MRSearchTextType value) {
	if (value == MRSearchTextType::Word) return kSearchTextTypeWord;
	if (value == MRSearchTextType::Pcre) return kSearchTextTypePcre;
	return kSearchTextTypeLiteral;
}

std::string formatSearchDirection(MRSearchDirection value) {
	return value == MRSearchDirection::Backward ? kSearchDirectionBackward : kSearchDirectionForward;
}

std::string formatSearchMode(MRSearchMode value) {
	if (value == MRSearchMode::PromptNext) return kSearchModePromptNext;
	if (value == MRSearchMode::ListAll) return kSearchModeListAll;
	return kSearchModeStopFirst;
}

std::string formatSarMode(MRSarMode value) {
	if (value == MRSarMode::PromptEach) return kSarModePromptEach;
	if (value == MRSarMode::ReplaceAll) return kSarModeReplaceAll;
	return kSarModeReplaceFirst;
}

std::string formatSarLeaveCursor(MRSarLeaveCursor value) {
	return value == MRSarLeaveCursor::StartOfReplaceString ? kSarLeaveCursorStart : kSarLeaveCursorEnd;
}

void trimHistoryToLimit(std::vector<std::string> &entries, int limit) {
	if (limit < 0) limit = 0;
	if (entries.size() > static_cast<std::size_t>(limit)) entries.resize(static_cast<std::size_t>(limit));
}

void addHistoryEntry(std::vector<std::string> &entries, const std::string &value, int limit) {
	if (value.empty()) return;
	entries.erase(std::remove(entries.begin(), entries.end(), value), entries.end());
	entries.insert(entries.begin(), value);
	trimHistoryToLimit(entries, limit);
}

std::string fallbackRememberedLoadDirectory(const MRSettingsSnapshot &snapshot, MRDialogHistoryScope scope) {
	const char *homeEnv = std::getenv("HOME");
	std::string home = homeEnv != nullptr && *homeEnv != '\0' ? normalizeConfiguredPathInput(homeEnv) : std::string();
	std::string cwd = currentWorkingDirectory();

	switch (scope) {
		case MRDialogHistoryScope::WorkspaceLoad:
		case MRDialogHistoryScope::WorkspaceSave:
			return workspaceAutosaveDirectoryPath();
		case MRDialogHistoryScope::MacroFile:
		case MRDialogHistoryScope::SetupMacroDirectory:
		case MRDialogHistoryScope::ExtensionPostLoadMacro:
		case MRDialogHistoryScope::ExtensionPreSaveMacro: {
			const std::string macroDirectory = makeAbsolutePath(snapshot.paths.macroPath);
			if (isReadableDirectory(macroDirectory)) return macroDirectory;
			break;
		}
		default:
			break;
	}
	if (isReadableDirectory(home)) return home;
	if (isReadableDirectory(cwd)) return cwd;
	return std::string();
}

int snapshotFileHistoryLimitForScope(const MRSettingsSnapshot &snapshot, MRDialogHistoryScope scope) {
	switch (scope) {
		case MRDialogHistoryScope::WorkspaceLoad:
		case MRDialogHistoryScope::WorkspaceSave:
			return snapshot.maxWorkspaceHistory;
		default:
			return snapshot.maxFileHistory;
	}
}

std::string appendFileName(std::string_view directory, const char *fileName) {
	std::string base(directory);

	if (fileName == nullptr || *fileName == '\0') return base;
	if (base.empty()) return std::string(fileName);
	if (base.back() != '/') base.push_back('/');
	base += fileName;
	return base;
}

std::string builtInTempDirectoryPath() {
	std::string cwd;

	if (isWritableDirectory("/tmp")) return "/tmp";
	cwd = currentWorkingDirectory();
	if (!cwd.empty() && isWritableDirectory(cwd)) return cwd;
	return "/tmp";
}

void accumulateSettingsChangeCounts(const std::vector<MRSettingsChangeEntry> &changes, std::size_t &addedCount, std::size_t &removedCount, std::size_t &changedCount) {
	addedCount = 0;
	removedCount = 0;
	changedCount = 0;
	for (const MRSettingsChangeEntry &change : changes)
		if (change.kind == MRSettingsChangeEntry::Kind::Added) ++addedCount;
		else if (change.kind == MRSettingsChangeEntry::Kind::Removed)
			++removedCount;
		else
			++changedCount;
}

void appendEscapedLiteral(std::string &source, std::string_view value) {
	std::size_t start = 0;
	for (std::size_t quote = value.find('\''); quote != std::string_view::npos; quote = value.find('\'', start)) {
		source.append(value.substr(start, quote - start + 1));
		source.push_back('\'');
		start = quote + 1;
	}
	source.append(value.substr(start));
}

void appendSettingsRecord(std::string &source, std::string_view key, std::string_view value, std::string_view prefix = "MRSETUP('") {
	source += prefix;
	source += key;
	source += "', '";
	appendEscapedLiteral(source, value);
	source += "');\n";
}

std::string escapePayloadQuotedString(std::string_view value) {
	std::string escaped;

	escaped.reserve(value.size() + 8);
	for (const char ch : value)
		switch (ch) {
			case '"':
				escaped += "\\\"";
				break;
			case '\\':
				escaped += "\\\\";
				break;
			case '\n':
				escaped += "\\n";
				break;
			case '\r':
				escaped += "\\r";
				break;
			case '\t':
				escaped += "\\t";
				break;
			default:
				escaped.push_back(ch);
				break;
		}
	return escaped;
}

void appendScopedHistoryRecord(std::string &source, std::string_view key, MRDialogHistoryScope scope, std::string_view valueMemberName, std::string_view value) {
	std::string payload = "scope=\"";
	payload += escapePayloadQuotedString(dialogHistoryScopeName(scope));
	payload += "\" ";
	payload += valueMemberName;
	payload += "=\"";
	payload += escapePayloadQuotedString(value);
	payload += '"';
	appendSettingsRecord(source, key, payload);
}

void appendHistoryRecords(std::string &source, const char *key, const std::vector<std::string> &values) {
	for (const std::string &value : values)
		appendSettingsRecord(source, key, value);
}

void appendScopedHistoryRecords(std::string &source, const char *key, MRDialogHistoryScope scope, const std::vector<std::string> &values) {
	for (const std::string &value : values)
		appendScopedHistoryRecord(source, key, scope, "value", value);
}

} // namespace

std::string defaultLogFilePathForSettings(std::string_view settingsPath) {
	std::string dir = directoryPartOf(makeAbsolutePath(std::string(settingsPath)));
	if (dir.empty() || !isWritableDirectory(dir)) dir = builtInTempDirectoryPath();
	return appendFileName(dir, "mr.log");
}

bool ensureDirectoryTree(const std::string &directoryPath, std::string *errorMessage) {
	struct stat st;
	std::string parentPath;

	if (directoryPath.empty() || directoryPath == "." || directoryPath == "/") {
		if (errorMessage != nullptr) errorMessage->clear();
		return true;
	}
	if (::stat(directoryPath.c_str(), &st) == 0) {
		if (S_ISDIR(st.st_mode)) {
			if (errorMessage != nullptr) errorMessage->clear();
			return true;
		}
		if (errorMessage != nullptr) *errorMessage = "Path exists and is not a path container: " + directoryPath;
		return false;
	}
	parentPath = directoryPartOf(directoryPath);
	if (!parentPath.empty() && parentPath != directoryPath)
		if (!ensureDirectoryTree(parentPath, errorMessage)) return false;
	if (::mkdir(directoryPath.c_str(), 0755) != 0 && errno != EEXIST) {
		if (errorMessage != nullptr) *errorMessage = "Unable to create path container: " + directoryPath;
		return false;
	}
	if (errorMessage != nullptr) errorMessage->clear();
	return true;
}

bool writeNormalizedBootstrapFiles(const MRSettingsSnapshot &snapshot, std::string_view previousSource, const std::string &canonicalSource, std::string *errorMessage) {
	const std::string settingsPath = normalizeConfiguredPathInput(snapshot.paths.settingsMacroUri);
	const std::filesystem::path settingsDir = std::filesystem::path(settingsPath).parent_path();
	std::string finalSource = canonicalSource;
	std::error_code ec;

	preserveWorkspaceRecords(finalSource, previousSource);
	if (!validateSettingsMacroFilePath(settingsPath, errorMessage)) return false;
	if (!settingsDir.empty()) {
		std::filesystem::create_directories(settingsDir, ec);
		if (ec) {
			if (errorMessage != nullptr) *errorMessage = "Unable to create settings directory: " + settingsDir.string();
			return false;
		}
	}
	if (!writeTextFile(settingsPath, finalSource)) {
		if (errorMessage != nullptr) *errorMessage = "Unable to write settings macro file: " + settingsPath;
		return false;
	}
	if (errorMessage != nullptr) errorMessage->clear();
	return true;
}

bool setSnapshotScopedDialogLastPath(MRSettingsSnapshot &snapshot, MRDialogHistoryScope scope, const std::string &path, std::string *errorMessage) {
	std::string normalized = normalizeConfiguredPathInput(path);
	std::string directory;
	MRSettingsSnapshot::DialogHistoryState &state = snapshot.dialogHistory[dialogHistoryScopeIndex(scope)];

	if (!normalized.empty() && isReadableDirectory(normalized)) {
		state.lastPath = normalized;
		addHistoryEntry(state.pathHistory, normalized, snapshot.maxPathHistory);
	} else if (!normalized.empty()) {
		addHistoryEntry(state.fileHistory, normalized, snapshotFileHistoryLimitForScope(snapshot, scope));
		directory = normalizedDialogDirectoryFromPath(normalized);
		if (!directory.empty()) {
			state.lastPath = directory;
			addHistoryEntry(state.pathHistory, directory, snapshot.maxPathHistory);
		}
	} else if (state.lastPath.empty()) {
		directory = fallbackRememberedLoadDirectory(snapshot, scope);
		if (!directory.empty()) {
			state.lastPath = directory;
			addHistoryEntry(state.pathHistory, directory, snapshot.maxPathHistory);
		}
	}
	if (errorMessage != nullptr) errorMessage->clear();
	return true;
}

bool setSnapshotPathHistoryLimit(MRSettingsSnapshot &snapshot, int value, std::string *errorMessage) {
	if (value < kHistoryLimitMin || value > kHistoryLimitMax) return setError(errorMessage, "MAX_PATH_HISTORY must be within 5..50.");
	snapshot.maxPathHistory = value;
	for (MRSettingsSnapshot::DialogHistoryState &state : snapshot.dialogHistory)
		trimHistoryToLimit(state.pathHistory, value);
	trimHistoryToLimit(snapshot.multiPathHistory, value);
	if (errorMessage != nullptr) errorMessage->clear();
	return true;
}

bool setSnapshotFileHistoryLimit(MRSettingsSnapshot &snapshot, int value, std::string *errorMessage) {
	if (value < kHistoryLimitMin || value > kHistoryLimitMax) return setError(errorMessage, "MAX_FILE_HISTORY must be within 5..50.");
	snapshot.maxFileHistory = value;
	for (std::size_t i = 0; i < snapshot.dialogHistory.size(); ++i) {
		const MRDialogHistoryScope scope = static_cast<MRDialogHistoryScope>(i);
		if (scope != MRDialogHistoryScope::WorkspaceLoad && scope != MRDialogHistoryScope::WorkspaceSave) trimHistoryToLimit(snapshot.dialogHistory[i].fileHistory, value);
	}
	trimHistoryToLimit(snapshot.multiFilespecHistory, value);
	if (errorMessage != nullptr) errorMessage->clear();
	return true;
}

bool setSnapshotWorkspaceHistoryLimit(MRSettingsSnapshot &snapshot, int value, std::string *errorMessage) {
	if (value < kHistoryLimitMin || value > kHistoryLimitMax) return setError(errorMessage, "MAX_WORKSPACE_HISTORY must be within 5..50.");
	snapshot.maxWorkspaceHistory = value;
	trimHistoryToLimit(snapshot.dialogHistory[dialogHistoryScopeIndex(MRDialogHistoryScope::WorkspaceLoad)].fileHistory, value);
	trimHistoryToLimit(snapshot.dialogHistory[dialogHistoryScopeIndex(MRDialogHistoryScope::WorkspaceSave)].fileHistory, value);
	if (errorMessage != nullptr) errorMessage->clear();
	return true;
}

bool setSnapshotEditProfiles(MRSettingsSnapshot &snapshot, std::vector<MREditExtensionProfile> normalized, std::string *errorMessage) {
	for (MREditExtensionProfile &profile : normalized) {
		profile.id = canonicalEditProfileId(profile.id);
		profile.name = canonicalEditProfileName(profile.name);
		profile.windowColorThemeUri = canonicalWindowColorThemeUri(profile.windowColorThemeUri);
		if (!normalizeEditExtensionSelectorsInPlace(profile.extensions, errorMessage)) return false;
		if (!normalizeEditProfileOverridesInPlace(profile, errorMessage)) return false;
	}
	if (!validateNormalizedEditProfiles(normalized, errorMessage)) return false;
	snapshot.editProfiles = std::move(normalized);
	if (errorMessage != nullptr) errorMessage->clear();
	return true;
}

MRSettingsSnapshot captureConfiguredSettingsSnapshot(const MRSetupPaths &paths) {
	MRSettingsSnapshot snapshot;

	snapshot.paths = paths;
	snapshot.windowManagerEnabled = configuredWindowManager();
	snapshot.heroMessageSettings = configuredHeroMessageSettings();
	snapshot.autoDetectBinaryFiles = configuredAutoDetectBinaryFiles();
	snapshot.fileDialogShowHiddenFiles = configuredFileDialogShowHiddenFiles();
	snapshot.searchDialogOptions = configuredSearchDialogOptions();
	snapshot.sarDialogOptions = configuredSarDialogOptions();
	snapshot.multiSearchDialogOptions = configuredMultiSearchDialogOptions();
	snapshot.multiSarDialogOptions = configuredMultiSarDialogOptions();
	snapshot.pdfExportSettings = configuredPdfExportSettings();
	snapshot.acquireSettings = configuredAcquireSettings();
	snapshot.liveLogSettings = configuredLiveLogSettings();
	snapshot.audioPlayerPath = configuredAudioPlayerPath();
	snapshot.virtualDesktops = configuredVirtualDesktops();
	snapshot.cyclicVirtualDesktops = configuredCyclicVirtualDesktops();
	snapshot.cursorBehaviour = configuredCursorBehaviour();
	snapshot.compilerErrorMessagePlacement = configuredCompilerErrorMessagePlacement();
	snapshot.apiReferencePlacement = configuredApiReferencePlacement();
	snapshot.scrollbarVisibility = configuredScrollbarVisibility();
	snapshot.colorOutputMode = configuredColorOutputMode();
	snapshot.trackCompilerWarnings = configuredTrackCompilerWarnings();
	snapshot.trackCompilerNotes = configuredTrackCompilerNotes();
	snapshot.uiIndentStyle = configuredUiIndentStyle();
	snapshot.cursorPositionMarker = configuredCursorPositionMarker();
	snapshot.fileCompareOriginalLeadingGutters = configuredFileCompareOriginalLeadingGutters();
	snapshot.fileCompareOriginalTrailingGutters = configuredFileCompareOriginalTrailingGutters();
	snapshot.fileCompareCompareLeadingGutters = configuredFileCompareCompareLeadingGutters();
	snapshot.fileCompareCompareTrailingGutters = configuredFileCompareCompareTrailingGutters();
	snapshot.fileCompareStartConfiguration = configuredFileCompareStartConfiguration();
	snapshot.fileCompareComparePanelReadOnly = configuredFileCompareComparePanelReadOnly();
	snapshot.autosaveWorkspace = configuredAutosaveWorkspace();
	snapshot.workspaceAutosaveLimit = configuredWorkspaceAutosaveLimit();
	snapshot.autoloadWorkspace = configuredAutoloadWorkspace();
	snapshot.logHandling = configuredLogHandling();
	snapshot.logFilePath = configuredLogFilePath();
	configuredAutoexecMacroEntries(snapshot.autoexecMacros);
	snapshot.maxPathHistory = configuredMaxPathHistory();
	snapshot.maxFileHistory = configuredMaxFileHistory();
	snapshot.maxWorkspaceHistory = configuredMaxWorkspaceHistory();
	snapshot.defaultProfileDescription = configuredDefaultProfileDescription();
	snapshot.editSettings = configuredEditSetupSettings();
	snapshot.colorSettings = configuredColorSetupSettings();
	snapshot.colorThemeFilePath = configuredColorThemeFilePath();
	snapshot.compilerProfiles = configuredCompilerProfiles();
	snapshot.editProfiles = configuredEditExtensionProfiles();
	snapshot.keymapProfiles = configuredKeymapProfiles();
	snapshot.activeKeymapProfile = configuredActiveKeymapProfile();

	for (std::size_t i = 0; i < static_cast<std::size_t>(MRDialogHistoryScope::Count); ++i) {
		const MRDialogHistoryScope scope = static_cast<MRDialogHistoryScope>(i);
		const MRScopedDialogHistoryState &configuredState = dialogHistoryState(scope);
		MRSettingsSnapshot::DialogHistoryState &state = snapshot.dialogHistory[i];

		state.lastPath = configuredState.lastPath;
		for (const MRDialogHistoryEntry &entry : configuredState.pathHistory)
			state.pathHistory.push_back(entry.value);
		for (const MRDialogHistoryEntry &entry : configuredState.fileHistory)
			state.fileHistory.push_back(entry.value);
	}
	configuredMultiFilespecHistoryEntries(snapshot.multiFilespecHistory);
	configuredMultiPathHistoryEntries(snapshot.multiPathHistory);
	return snapshot;
}

void populateSettingsWriteReport(const std::string &settingsPath, const std::string &beforeSource, const std::string &afterSource, MRSettingsWriteReport *report) {
	std::vector<MRSettingsChangeEntry> changes;

	if (report == nullptr) return;
	*report = MRSettingsWriteReport();
	report->settingsPath = settingsPath;
	report->fileWritten = true;
	report->contentChanged = beforeSource != afterSource;
	if (!diffSettingsSources(beforeSource, afterSource, changes, nullptr)) return;
	accumulateSettingsChangeCounts(changes, report->addedCount, report->removedCount, report->changedCount);
	if (report->contentChanged && !changes.empty()) {
		report->logLines.push_back("settings.mrmac updated: " + std::to_string(report->changedCount) + " changed, " + std::to_string(report->addedCount) + " added, " + std::to_string(report->removedCount) + " removed.");
		for (const MRSettingsChangeEntry &change : changes)
			report->logLines.push_back(formatSettingsChangeForLog(change));
	} else if (report->contentChanged)
		report->logLines.push_back("settings.mrmac rewritten without semantic change.");
}

bool resetSettingsSnapshot(const std::string &settingsPath, MRSettingsSnapshot &snapshot, std::string *errorMessage) {
	MRSetupPaths paths = resolveSetupPathDefaults();
	std::string normalized;

	snapshot = MRSettingsSnapshot();
	snapshot.paths = paths;
	normalized = normalizeConfiguredPathInput(settingsPath);
	if (!validateSettingsMacroFilePath(normalized, errorMessage)) return false;
	snapshot.paths.settingsMacroUri = makeAbsolutePath(normalized);
	if (!setSnapshotScopedDialogLastPath(snapshot, MRDialogHistoryScope::SetupSettingsMacro, snapshot.paths.settingsMacroUri, errorMessage)) return false;
	normalized = normalizeConfiguredPathInput(paths.macroPath);
	if (!validateMacroDirectoryPath(paths.macroPath, errorMessage)) return false;
	snapshot.paths.macroPath = makeAbsolutePath(normalized);
	normalized = normalizeConfiguredPathInput(paths.helpUri);
	if (!validateHelpFilePath(paths.helpUri, errorMessage)) return false;
	snapshot.paths.helpUri = makeAbsolutePath(normalized);
	if (!setSnapshotScopedDialogLastPath(snapshot, MRDialogHistoryScope::SetupHelpFile, snapshot.paths.helpUri, errorMessage)) return false;
	normalized = normalizeConfiguredPathInput(paths.tempPath);
	if (!validateTempDirectoryPath(paths.tempPath, errorMessage)) return false;
	snapshot.paths.tempPath = makeAbsolutePath(normalized);
	normalized = normalizeConfiguredPathInput(paths.shellUri);
	if (!validateShellExecutablePath(paths.shellUri, errorMessage)) return false;
	snapshot.paths.shellUri = makeAbsolutePath(normalized);
	if (!setSnapshotScopedDialogLastPath(snapshot, MRDialogHistoryScope::SetupShellExecutable, snapshot.paths.shellUri, errorMessage)) return false;
	normalized = normalizeConfiguredPathInput(defaultLogFilePathForSettings(snapshot.paths.settingsMacroUri));
	if (!validateLogFilePath(normalized, errorMessage)) return false;
	snapshot.logFilePath = makeAbsolutePath(normalized);
	if (!setSnapshotScopedDialogLastPath(snapshot, MRDialogHistoryScope::SetupLogFile, snapshot.logFilePath, errorMessage)) return false;
	if (!setSnapshotScopedDialogLastPath(snapshot, MRDialogHistoryScope::General, fallbackRememberedLoadDirectory(snapshot, MRDialogHistoryScope::General), errorMessage)) return false;
	snapshot.multiSearchDialogOptions.startingPath = fallbackRememberedLoadDirectory(snapshot, MRDialogHistoryScope::General);
	snapshot.multiSarDialogOptions.startingPath = snapshot.multiSearchDialogOptions.startingPath;
	const std::string keymapDirectory = (std::filesystem::path(snapshot.paths.macroPath) / "keymaps").string();
	if (isReadableDirectory(keymapDirectory)) {
		if (!setSnapshotScopedDialogLastPath(snapshot, MRDialogHistoryScope::KeymapProfileLoad, keymapDirectory, errorMessage)) return false;
		if (!setSnapshotScopedDialogLastPath(snapshot, MRDialogHistoryScope::KeymapProfileSave, keymapDirectory, errorMessage)) return false;
	}
	snapshot.defaultProfileDescription = "Global defaults";
	snapshot.editSettings = resolveEditSetupDefaults();
	snapshot.colorSettings = resolveColorSetupDefaults();
	if (!setSnapshotEditProfiles(snapshot, std::vector<MREditExtensionProfile>(), errorMessage)) return false;
	snapshot.keymapFilePath.clear();
	normalized = normalizeConfiguredPathInput(defaultColorThemePathForSettings(snapshot.paths.settingsMacroUri));
	if (!validateColorThemeFilePath(normalized, errorMessage)) return false;
	snapshot.colorThemeFilePath = makeAbsolutePath(normalized);
	if (!setSnapshotScopedDialogLastPath(snapshot, MRDialogHistoryScope::SetupThemeLoad, snapshot.colorThemeFilePath, errorMessage)) return false;
	if (!setSnapshotScopedDialogLastPath(snapshot, MRDialogHistoryScope::SetupThemeSave, snapshot.colorThemeFilePath, errorMessage)) return false;
	if (errorMessage != nullptr) errorMessage->clear();
	return true;
}

std::string buildSettingsMacroSource(const MRSettingsSnapshot &snapshot) {
	std::string settingsPath = normalizeConfiguredPathInput(snapshot.paths.settingsMacroUri);
	std::string macroDir = normalizeConfiguredPathInput(snapshot.paths.macroPath);
	std::string helpPath = normalizeConfiguredPathInput(snapshot.paths.helpUri);
	std::string tempDir = normalizeConfiguredPathInput(snapshot.paths.tempPath);
	std::string shellPath = normalizeConfiguredPathInput(snapshot.paths.shellUri);
	const MREditSetupSettings &edit = snapshot.editSettings;
	std::string source;
	std::size_t descriptorCount = 0;
	const MREditSettingDescriptor *descriptors = editSettingDescriptors(descriptorCount);

	source += "$MACRO MR_SETTINGS FROM EDIT;\n";
	appendSettingsRecord(source, mrSettingsVersionSetupKey(), mrCurrentPersistenceVersionString());
	appendSettingsRecord(source, "SETTINGSPATH", settingsPath);
	appendSettingsRecord(source, "MACROPATH", macroDir);
	appendSettingsRecord(source, "HELPPATH", helpPath);
	appendSettingsRecord(source, "TEMPDIR", tempDir);
	appendSettingsRecord(source, "SHELLPATH", shellPath);
	appendSettingsRecord(source, "WINDOW_MANAGER", formatEditSetupBoolean(snapshot.windowManagerEnabled));
	appendSettingsRecord(source, "HERO_MESSAGES_ON_MESSAGELINE", formatEditSetupBoolean(snapshot.heroMessageSettings.onMessageLine));
	appendSettingsRecord(source, "HERO_MESSAGES_IN_LOGFILE", formatEditSetupBoolean(snapshot.heroMessageSettings.inLogFile));
	appendSettingsRecord(source, "HERO_MESSAGES_FILE_THRESHOLD_MB", std::to_string(snapshot.heroMessageSettings.fileThresholdMb));
	appendSettingsRecord(source, "AUTODETECT_BINARY_FILES", formatEditSetupBoolean(snapshot.autoDetectBinaryFiles));
	appendSettingsRecord(source, "FILE_DIALOG_SHOW_HIDDEN_FILES", formatEditSetupBoolean(snapshot.fileDialogShowHiddenFiles));
	appendSettingsRecord(source, "SEARCH_TEXT_TYPE", formatSearchTextType(snapshot.searchDialogOptions.textType));
	appendSettingsRecord(source, "SEARCH_DIRECTION", formatSearchDirection(snapshot.searchDialogOptions.direction));
	appendSettingsRecord(source, "SEARCH_MODE", formatSearchMode(snapshot.searchDialogOptions.mode));
	appendSettingsRecord(source, "SEARCH_CASE_SENSITIVE", formatEditSetupBoolean(snapshot.searchDialogOptions.caseSensitive));
	appendSettingsRecord(source, "SEARCH_GLOBAL_SEARCH", formatEditSetupBoolean(snapshot.searchDialogOptions.globalSearch));
	appendSettingsRecord(source, "SEARCH_RESTRICT_MARKED_BLOCK", formatEditSetupBoolean(snapshot.searchDialogOptions.restrictToMarkedBlock));
	appendSettingsRecord(source, "SEARCH_ALL_WINDOWS", formatEditSetupBoolean(snapshot.searchDialogOptions.searchAllWindows));
	appendSettingsRecord(source, "SAR_TEXT_TYPE", formatSearchTextType(snapshot.sarDialogOptions.textType));
	appendSettingsRecord(source, "SAR_DIRECTION", formatSearchDirection(snapshot.sarDialogOptions.direction));
	appendSettingsRecord(source, "SAR_MODE", formatSarMode(snapshot.sarDialogOptions.mode));
	appendSettingsRecord(source, "SAR_LEAVE_CURSOR_AT", formatSarLeaveCursor(snapshot.sarDialogOptions.leaveCursorAt));
	appendSettingsRecord(source, "SAR_CASE_SENSITIVE", formatEditSetupBoolean(snapshot.sarDialogOptions.caseSensitive));
	appendSettingsRecord(source, "SAR_GLOBAL_SEARCH", formatEditSetupBoolean(snapshot.sarDialogOptions.globalSearch));
	appendSettingsRecord(source, "SAR_RESTRICT_MARKED_BLOCK", formatEditSetupBoolean(snapshot.sarDialogOptions.restrictToMarkedBlock));
	appendSettingsRecord(source, "SAR_ALL_WINDOWS", formatEditSetupBoolean(snapshot.sarDialogOptions.searchAllWindows));
	appendSettingsRecord(source, "MULTI_SEARCH_FILESPEC", snapshot.multiSearchDialogOptions.filespec);
	appendSettingsRecord(source, "MULTI_SEARCH_TEXT", snapshot.multiSearchDialogOptions.searchText);
	appendSettingsRecord(source, "MULTI_SEARCH_STARTING_PATH", normalizeConfiguredPathInput(snapshot.multiSearchDialogOptions.startingPath));
	appendSettingsRecord(source, "MULTI_SEARCH_SUBDIRECTORIES", formatEditSetupBoolean(snapshot.multiSearchDialogOptions.searchSubdirectories));
	appendSettingsRecord(source, "MULTI_SEARCH_CASE_SENSITIVE", formatEditSetupBoolean(snapshot.multiSearchDialogOptions.caseSensitive));
	appendSettingsRecord(source, "MULTI_SEARCH_REGULAR_EXPRESSIONS", formatEditSetupBoolean(snapshot.multiSearchDialogOptions.regularExpressions));
	appendSettingsRecord(source, "MULTI_SEARCH_WHOLE_WORDS", formatEditSetupBoolean(snapshot.multiSearchDialogOptions.wholeWords));
	appendSettingsRecord(source, "MULTI_SEARCH_FILES_IN_MEMORY", formatEditSetupBoolean(snapshot.multiSearchDialogOptions.searchFilesInMemory));
	appendSettingsRecord(source, "MULTI_SEARCH_RESTRICT_WORKSPACE", formatEditSetupBoolean(snapshot.multiSearchDialogOptions.restrictToWorkspace));
	appendSettingsRecord(source, "MULTI_SAR_FILESPEC", snapshot.multiSarDialogOptions.filespec);
	appendSettingsRecord(source, "MULTI_SAR_TEXT", snapshot.multiSarDialogOptions.searchText);
	appendSettingsRecord(source, "MULTI_SAR_REPLACEMENT", snapshot.multiSarDialogOptions.replacementText);
	appendSettingsRecord(source, "MULTI_SAR_STARTING_PATH", normalizeConfiguredPathInput(snapshot.multiSarDialogOptions.startingPath));
	appendSettingsRecord(source, "MULTI_SAR_SUBDIRECTORIES", formatEditSetupBoolean(snapshot.multiSarDialogOptions.searchSubdirectories));
	appendSettingsRecord(source, "MULTI_SAR_CASE_SENSITIVE", formatEditSetupBoolean(snapshot.multiSarDialogOptions.caseSensitive));
	appendSettingsRecord(source, "MULTI_SAR_REGULAR_EXPRESSIONS", formatEditSetupBoolean(snapshot.multiSarDialogOptions.regularExpressions));
	appendSettingsRecord(source, "MULTI_SAR_WHOLE_WORDS", formatEditSetupBoolean(snapshot.multiSarDialogOptions.wholeWords));
	appendSettingsRecord(source, "MULTI_SAR_FILES_IN_MEMORY", formatEditSetupBoolean(snapshot.multiSarDialogOptions.searchFilesInMemory));
	appendSettingsRecord(source, "MULTI_SAR_KEEP_FILES_OPEN", formatEditSetupBoolean(snapshot.multiSarDialogOptions.keepFilesOpen));
	appendSettingsRecord(source, "MULTI_SAR_RESTRICT_WORKSPACE", formatEditSetupBoolean(snapshot.multiSarDialogOptions.restrictToWorkspace));
	appendSettingsRecord(source, "PDF_EXPORT_PATH", snapshot.pdfExportSettings.outputPath);
	appendSettingsRecord(source, "PDF_EXPORT_PAGE_SEPARATOR", snapshot.pdfExportSettings.pageSeparatorLiteral);
	appendSettingsRecord(source, "PDF_EXPORT_FONT_FAMILY", snapshot.pdfExportSettings.fontFamily);
	appendSettingsRecord(source, "PDF_EXPORT_FONT_SIZE", std::to_string(snapshot.pdfExportSettings.fontSizePoints));
	appendSettingsRecord(source, "PDF_EXPORT_HEADER_LINE", snapshot.pdfExportSettings.headerLine);
	appendSettingsRecord(source, "PDF_EXPORT_FOOTER_LINE", snapshot.pdfExportSettings.footerLine);
	appendSettingsRecord(source, "PDF_EXPORT_TEXT_WIDTH", snapshot.pdfExportSettings.textWidth);
	appendSettingsRecord(source, "PDF_EXPORT_LEFT_MARGIN_POINTS", snapshot.pdfExportSettings.leftMarginPoints);
	appendSettingsRecord(source, "PDF_EXPORT_RIGHT_MARGIN_POINTS", snapshot.pdfExportSettings.rightMarginPoints);
	appendSettingsRecord(source, "PDF_EXPORT_TOP_MARGIN_POINTS", snapshot.pdfExportSettings.topMarginPoints);
	appendSettingsRecord(source, "PDF_EXPORT_BOTTOM_MARGIN_POINTS", snapshot.pdfExportSettings.bottomMarginPoints);
	appendSettingsRecord(source, "ACQUIRE_COMMAND", snapshot.acquireSettings.commandLine);
	appendHistoryRecords(source, "ACQUIRE_COMMAND_HISTORY", snapshot.acquireSettings.commandHistory);
	appendSettingsRecord(source, "LIVE_LOG_REPORT_MESSAGE_LINE", formatEditSetupBoolean(snapshot.liveLogSettings.reportSearchHitsOnMessageLine));
	appendSettingsRecord(source, "LIVE_LOG_REPORT_BEEP", formatEditSetupBoolean(snapshot.liveLogSettings.reportSearchHitsWithSystemBeep));
	appendSettingsRecord(source, "LIVE_LOG_REPORT_AUDIO", formatEditSetupBoolean(snapshot.liveLogSettings.reportSearchHitsWithAudioSignal));
	appendSettingsRecord(source, "LIVE_LOG_SCROLL_DIRECTION", formatLiveLogScrollDirectionLiteral(snapshot.liveLogSettings.scrollDirection));
	appendSettingsRecord(source, "LIVE_LOG_LINE_NUMBERS", formatEditSetupBoolean(snapshot.liveLogSettings.showLineNumbers));
	appendSettingsRecord(source, "LIVE_LOG_TIMESTAMPS", formatEditSetupBoolean(snapshot.liveLogSettings.showTimestamps));
	appendSettingsRecord(source, "LIVE_LOG_SYNTAX_HIGHLIGHTING", formatEditSetupBoolean(snapshot.liveLogSettings.syntaxHighlighting));
	appendSettingsRecord(source, "LIVE_LOG_AUDIO_URI", snapshot.liveLogSettings.audioSignalUri);
	appendHistoryRecords(source, "LIVE_LOG_JOURNAL_TAG_HISTORY", snapshot.liveLogSettings.journalAppTagHistory);
	appendSettingsRecord(source, "AUDIO_PLAYER", snapshot.audioPlayerPath);
	appendSettingsRecord(source, "VIRTUAL_DESKTOPS", std::to_string(snapshot.virtualDesktops));
	appendSettingsRecord(source, "CYCLIC_VIRTUAL_DESKTOPS", formatEditSetupBoolean(snapshot.cyclicVirtualDesktops));
	appendSettingsRecord(source, "CURSOR_BEHAVIOUR", formatCursorBehaviourLiteral(snapshot.cursorBehaviour));
	appendSettingsRecord(source, "COMPILER_ERROR_MESSAGE_PLACEMENT", formatCompilerErrorMessagePlacementLiteral(snapshot.compilerErrorMessagePlacement));
	appendSettingsRecord(source, "API_REFERENCE_PLACEMENT", formatApiReferencePlacementLiteral(snapshot.apiReferencePlacement));
	appendSettingsRecord(source, "SCROLLBAR_VISIBILITY", formatScrollbarVisibilityLiteral(snapshot.scrollbarVisibility));
	appendSettingsRecord(source, "COLOR_OUTPUT_MODE", formatColorOutputModeLiteral(snapshot.colorOutputMode));
	appendSettingsRecord(source, "TRACK_COMPILER_WARNINGS", formatEditSetupBoolean(snapshot.trackCompilerWarnings));
	appendSettingsRecord(source, "TRACK_COMPILER_NOTES", formatEditSetupBoolean(snapshot.trackCompilerNotes));
	appendSettingsRecord(source, "UI_INDENT_STYLE", formatUiIndentStyleLiteral(snapshot.uiIndentStyle));
	appendSettingsRecord(source, "CURSOR_POSITION_MARKER", snapshot.cursorPositionMarker);
	appendSettingsRecord(source, "WINDOW_COLORTHEME_URI", normalizeConfiguredPathInput(snapshot.colorThemeFilePath));
	appendSettingsRecord(source, "FILE_COMPARE_ORIGINAL_LEADING_GUTTERS", snapshot.fileCompareOriginalLeadingGutters);
	appendSettingsRecord(source, "FILE_COMPARE_ORIGINAL_TRAILING_GUTTERS", snapshot.fileCompareOriginalTrailingGutters);
	appendSettingsRecord(source, "FILE_COMPARE_COMPARE_LEADING_GUTTERS", snapshot.fileCompareCompareLeadingGutters);
	appendSettingsRecord(source, "FILE_COMPARE_COMPARE_TRAILING_GUTTERS", snapshot.fileCompareCompareTrailingGutters);
	appendSettingsRecord(source, "FILE_COMPARE_START_CONFIGURATION", formatFileCompareStartConfigurationLiteral(snapshot.fileCompareStartConfiguration));
	appendSettingsRecord(source, "FILE_COMPARE_COMPARE_PANEL_READ_ONLY", formatEditSetupBoolean(snapshot.fileCompareComparePanelReadOnly));
	appendSettingsRecord(source, "AUTOSAVE_WORKSPACE", formatEditSetupBoolean(snapshot.autosaveWorkspace));
	appendSettingsRecord(source, "WORKSPACE_AUTOSAVE_LIMIT", std::to_string(snapshot.workspaceAutosaveLimit));
	appendSettingsRecord(source, "AUTOLOAD_WORKSPACE", formatEditSetupBoolean(snapshot.autoloadWorkspace));
	appendSettingsRecord(source, "LOG_HANDLING", formatLogHandlingLiteral(snapshot.logHandling));
	appendSettingsRecord(source, "LOGFILE", snapshot.logFilePath);
	for (const std::string &autoexecMacro : snapshot.autoexecMacros)
		appendSettingsRecord(source, "AUTOEXEC_MACRO", autoexecMacro);
	appendSettingsRecord(source, "MAX_PATH_HISTORY", std::to_string(snapshot.maxPathHistory));
	appendSettingsRecord(source, "MAX_FILE_HISTORY", std::to_string(snapshot.maxFileHistory));
	appendSettingsRecord(source, "MAX_WORKSPACE_HISTORY", std::to_string(snapshot.maxWorkspaceHistory));
	for (const MRDialogHistoryScopeSpec &scopeSpec : kDialogHistoryScopeSpecs) {
		const MRSettingsSnapshot::DialogHistoryState &state = snapshot.dialogHistory[dialogHistoryScopeIndex(scopeSpec.scope)];

		if (!state.lastPath.empty()) appendScopedHistoryRecord(source, kDialogLastPathKey, scopeSpec.scope, "path", state.lastPath);
		appendScopedHistoryRecords(source, kDialogPathHistoryKey, scopeSpec.scope, state.pathHistory);
		appendScopedHistoryRecords(source, kDialogFileHistoryKey, scopeSpec.scope, state.fileHistory);
	}
	appendHistoryRecords(source, "MULTI_FILESPEC_HISTORY", snapshot.multiFilespecHistory);
	appendHistoryRecords(source, "MULTI_PATH_HISTORY", snapshot.multiPathHistory);
	appendSettingsRecord(source, "DEFAULT_PROFILE_DESCRIPTION", snapshot.defaultProfileDescription);
	appendSettingsRecord(source, "PAGE_BREAK", edit.pageBreak);
	appendSettingsRecord(source, "WORD_DELIMITERS", edit.wordDelimiters);
	appendSettingsRecord(source, "DEFAULT_EXTENSIONS", edit.defaultExtensions);
	appendSettingsRecord(source, "TRUNCATE_SPACES", formatEditSetupBoolean(edit.truncateSpaces));
	appendSettingsRecord(source, "EOF_CTRL_Z", formatEditSetupBoolean(edit.eofCtrlZ));
	appendSettingsRecord(source, "EOF_CR_LF", formatEditSetupBoolean(edit.eofCrLf));
	appendSettingsRecord(source, "TAB_EXPAND", formatEditSetupBoolean(edit.tabExpand));
	appendSettingsRecord(source, "DISPLAY_TABS", formatEditSetupBoolean(edit.displayTabs));
	appendSettingsRecord(source, "TAB_SIZE", std::to_string(edit.tabSize));
	appendSettingsRecord(source, "LEFT_MARGIN", std::to_string(edit.leftMargin));
	appendSettingsRecord(source, "RIGHT_MARGIN", std::to_string(edit.rightMargin));
	appendSettingsRecord(source, "FORMAT_RULER", formatEditSetupBoolean(edit.formatRuler));
	appendSettingsRecord(source, "WORD_WRAP", formatEditSetupBoolean(edit.wordWrap));
	appendSettingsRecord(source, "INDENT_STYLE", edit.indentStyle);
	appendSettingsRecord(source, "CODE_LANGUAGE", edit.codeLanguage);
	appendSettingsRecord(source, "CODE_COLORING", formatEditSetupBoolean(edit.codeColoring));
	appendSettingsRecord(source, "API_REFERENCE", formatEditSetupBoolean(edit.apiReference));
	appendSettingsRecord(source, "SNIPPETS", formatEditSetupBoolean(edit.snippets));
	appendSettingsRecord(source, "AUTO_PAIR_BRACKETS", formatEditSetupBoolean(edit.autoPairBrackets));
	appendSettingsRecord(source, "FILE_TYPE", edit.fileType);
	appendSettingsRecord(source, "BINARY_RECORD_LENGTH", std::to_string(edit.binaryRecordLength));
	appendSettingsRecord(source, "POST_LOAD_MACRO", edit.postLoadMacro);
	appendSettingsRecord(source, "PRE_SAVE_MACRO", edit.preSaveMacro);
	appendSettingsRecord(source, "DEFAULT_PATH", edit.defaultPath);
	appendSettingsRecord(source, "FORMAT_LINE", edit.formatLine);
	appendSettingsRecord(source, "BACKUP_DIRECTORY", edit.backupDirectory);
	appendSettingsRecord(source, "BACKUP_EXTENSION", edit.backupExtension);
	appendSettingsRecord(source, "BACKUP_METHOD", edit.backupMethod);
	appendSettingsRecord(source, "BACKUP_FREQUENCY", edit.backupFrequency);
	appendSettingsRecord(source, "AUTOSAVE_INACTIVITY_SECONDS", std::to_string(edit.autosaveInactivitySeconds));
	appendSettingsRecord(source, "AUTOSAVE_INTERVAL_SECONDS", std::to_string(edit.autosaveIntervalSeconds));
	appendSettingsRecord(source, "BACKUP_FILES", formatEditSetupBoolean(edit.backupFiles));
	appendSettingsRecord(source, "SHOW_EOF_MARKER", formatEditSetupBoolean(edit.showEofMarker));
	appendSettingsRecord(source, "SHOW_EOF_MARKER_EMOJI", formatEditSetupBoolean(edit.showEofMarkerEmoji));
	appendSettingsRecord(source, "LINE_NUMBERS_POSITION", edit.lineNumbersPosition);
	appendSettingsRecord(source, "LINE_NUM_ZERO_FILL", formatEditSetupBoolean(edit.lineNumZeroFill));
	appendSettingsRecord(source, "MINIMAP_POSITION", edit.miniMapPosition);
	appendSettingsRecord(source, "MINIMAP_WIDTH", std::to_string(edit.miniMapWidth));
	appendSettingsRecord(source, "MINIMAP_MARKER_GLYPH", edit.miniMapMarkerGlyph);
	appendSettingsRecord(source, "GUTTERS", edit.gutters);
	appendSettingsRecord(source, "PERSISTENT_BLOCKS", formatEditSetupBoolean(edit.persistentBlocks));
	appendSettingsRecord(source, "CODE_FOLDING_POSITION", edit.codeFoldingPosition);
	appendSettingsRecord(source, "BLOCK_MOVE", edit.columnBlockMove);
	appendSettingsRecord(source, "DEFAULT_MODE", edit.defaultMode);
	appendSettingsRecord(source, "CURSOR_STATUS_COLOR", edit.cursorStatusColor);

	for (const MRCompilerProfile &profile : snapshot.compilerProfiles) {
		std::string id;
		appendEscapedLiteral(id, profile.id);
		source += "MRCOMPILERPROFILE('DEFINE', '";
		source += id;
		source += "', '";
		appendEscapedLiteral(source, profile.name);
		source += "', '";
		appendEscapedLiteral(source, profile.toolchain);
		source += "');\n";
		const std::string prefix = "MRCOMPILERPROFILE('SET', '" + id + "', '";
		appendSettingsRecord(source, "EXECUTABLE", profile.executablePath, prefix);
		appendSettingsRecord(source, "VERSION", profile.versionText, prefix);
		appendSettingsRecord(source, "TARGET", profile.targetTriple, prefix);
		appendSettingsRecord(source, "FLAGS", profile.buildFlags, prefix);
		appendSettingsRecord(source, "PRE_BUILD_COMMAND", profile.preBuildCommand, prefix);
		appendSettingsRecord(source, "BUILD_SUCCEEDED_COMMAND", profile.buildSucceededCommand, prefix);
		appendSettingsRecord(source, "BUILD_FAILED_COMMAND", profile.buildFailedCommand, prefix);
		appendSettingsRecord(source, "PRE_BUILD_MACRO", profile.preBuildMacro, prefix);
		appendSettingsRecord(source, "POST_BUILD_MACRO", profile.postBuildMacro, prefix);
		appendSettingsRecord(source, "INCLUDES", normalizeCompilerProfilePathList(profile.includePaths), prefix);
		appendSettingsRecord(source, "LIBRARIES", normalizeCompilerProfilePathList(profile.libraryPaths), prefix);
		appendSettingsRecord(source, "RUNTIME", normalizeCompilerProfilePathList(profile.runtimePaths), prefix);
		appendSettingsRecord(source, "SUCCESS_AUDIO_URI", profile.buildSuccessAudioUri, prefix);
		appendSettingsRecord(source, "FAILURE_AUDIO_URI", profile.buildFailureAudioUri, prefix);
	}

	for (const auto &profile : snapshot.editProfiles) {
		std::string id;
		appendEscapedLiteral(id, profile.id);
		source += "MRFEPROFILE('DEFINE', '";
		source += id;
		source += "', '";
		appendEscapedLiteral(source, profile.name);
		source += "', '');\n";
		for (const std::string &ext : profile.extensions) {
			source += "MRFEPROFILE('EXT', '";
			source += id;
			source += "', '";
			appendEscapedLiteral(source, ext);
			source += "', '');\n";
		}
		const std::string prefix = "MRFEPROFILE('SET', '" + id + "', '";
		if (!profile.windowColorThemeUri.empty()) appendSettingsRecord(source, kWindowColorThemeProfileKey, profile.windowColorThemeUri, prefix);
		if (!profile.compilerProfileId.empty()) appendSettingsRecord(source, "COMPILER_PROFILE", profile.compilerProfileId, prefix);
		for (std::size_t i = 0; i < descriptorCount; ++i)
			if (descriptors[i].profileSupported && (profile.overrides.mask & descriptors[i].overrideBit) != 0)
				appendSettingsRecord(source, descriptors[i].key, editSetupValueLiteral(profile.overrides.values, descriptors[i]), prefix);
	}
	source += "END_MACRO;\n";
	return source;
}
