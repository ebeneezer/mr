#include "config/settings/MRSettingsSourceModel.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {
bool checkWorkspace() {
	std::string source = "MRSETUP('TAB_SIZE', '3');\nEND_MACRO;\n";
	preserveWorkspaceRecords(source,
		"mrsetup\t( 'Workspace', 'dir/Müller''s file' )\r\n"
		"MRSETUP('TAB_SIZE', '8');\n"
		"MRSETUP('WORKSPACE', 'incomplete', 'unexpected');\n"
		"MRSETUP('WORKSPACE', 'second''');\n");
	return source == "MRSETUP('TAB_SIZE', '3');\n"
		"MRSETUP('WORKSPACE', 'dir/Müller''s file');\n"
		"MRSETUP('WORKSPACE', 'second''');\nEND_MACRO;\n";
}

bool checkChangeReport() {
	const std::string before =
		"MREDITPROFILE('SET', 'e', 'PROFILE_NAME', 'First');\n"
		"MRFEPROFILE('DEFINE', 'e', 'Derived', '');\n"
		"MRSETUP('TAB_SIZE', '3');\n";
	const std::string after =
		"MRFEPROFILE('DEFINE', 'e', 'Second', '');\n"
		"MRSETUP('TAB_SIZE', '4');\n";
	std::vector<MRSettingsChangeEntry> changes;
	if (!diffSettingsSources(before, after, changes) || changes.size() != 2) return false;
	if (changes[0].scope != "settings" || changes[0].key != "TAB_SIZE") return false;
	if (changes[1].scope != "fe-profile 'e'" || changes[1].key != "PROFILE_NAME") return false;
	if (changes[1].oldValue != "First" || changes[1].newValue != "Second") return false;
	std::string error = "stale";
	return diffSettingsSources(after, after, changes, &error) && changes.empty() && error.empty();
}
} // namespace

int main() {
	if (checkWorkspace() && checkChangeReport()) return 0;
	std::cerr << "Workspace preservation or settings change report failed.\n";
	return 1;
}
