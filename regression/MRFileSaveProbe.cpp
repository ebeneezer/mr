#include "app/utils/MRFileIOUtils.hpp"
#include "ui/MREditWindow.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>

namespace {
bool checkStream() {
	MRTextSaveOptions options;
	options.tabSize = 4;
	options.useTabs = false;
	options.truncateTrailingWhitespace = true;
	options.eofCrLf = true;
	options.eofCtrlZ = true;
	const std::string source = "a\t \r\nb\tc \t\n\r\x1a\nlast  \r\n\x1a";
	const std::string expected = "a\nb   c\n\n\x1a\nlast\r\n\x1a";
	for (std::size_t width = 1; width <= source.size(); ++width) {
		MRTextSaveStreamState state;
		std::string saved;
		for (std::size_t pos = 0; pos < source.size(); pos += width) {
			std::string chunk;
			appendNormalizedTextSaveChunk(std::string_view(source).substr(pos, width), options, state, chunk);
			saved += chunk;
		}
		finalizeNormalizedTextSaveStream(options, state, saved);
		if (saved != expected) return false;
	}
	return true;
}

bool checkMappedSave(const std::string &directory) {
	auto settings = configuredEditSetupSettings();
	settings.fileType = "UNIX";
	settings.eofCtrlZ = settings.eofCrLf = false;
	settings.backupFiles = true;
	settings.backupMethod = "BAK_FILE";
	settings.backupExtension = "bak";
	settings.preSaveMacro.clear();
	if (!setConfiguredEditSetupSettings(settings)) return false;

	const std::string path = directory + "/doc.txt";
	const std::string replacement = directory + "/other.txt";
	const std::string backup = directory + "/doc.bak";
	const std::string initial = std::string(512 * 1024, 'a') + "\n";
	const std::string external = "external version\n";
	if (!writeTextFile(path, initial) || !writeTextFile(replacement, external)) return false;

	MREditWindow window(TRect(0, 0, 80, 25), "Save", 1);
	MRFileEditor &editor = *window.getEditor();
	editor.setPersistentFileName(path.c_str());
	auto &document = editor.bufferModel().document();
	std::string error;
	if (!document.loadMappedFile(path, error)) return false;
	const auto snapshot = document.readSnapshot();
	document.replace({7, 8}, "X");
	// The editor still owns the mapped inode. The backup belongs to the path.
	std::filesystem::rename(replacement, path);
	if (!editor.saveInPlace()) return false;
	std::string saved, old, expected = initial;
	expected[7] = 'X';
	return readTextFile(path, saved) && saved == expected && readTextFile(backup, old) && old == external && snapshot.text() == initial;
}
} // namespace

int main() {
	char directory[] = "/tmp/mr-save-test.XXXXXX";
	if (!mkdtemp(directory)) return 1;
	const bool ok = checkStream() && checkMappedSave(directory);
	std::filesystem::remove_all(directory);
	if (!ok) std::cerr << "Stream normalization or mapped save failed.\n";
	return ok ? 0 : 1;
}
