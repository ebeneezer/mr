#include "../../app/utils/MRStringUtils.hpp"
#include "MRSettingsSourceModel.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

std::string unescapeMrmacSingleQuotedLiteral(const std::string &value) {
	std::string out;
	out.reserve(value.size());
	for (std::size_t i = 0; i < value.size(); ++i) {
		char ch = value[i];
		if (ch == '\'' && i + 1 < value.size() && value[i + 1] == '\'') {
			out.push_back('\'');
			++i;
		} else
			out.push_back(ch);
	}
	return out;
}

std::string joinStrings(const std::vector<std::string> &values, std::string_view separator) {
	std::string out;

	for (std::size_t i = 0; i < values.size(); ++i) {
		if (i != 0) out += separator;
		out += values[i];
	}
	return out;
}

namespace {

bool asciiEqualAt(std::string_view source, std::size_t pos, std::string_view token) {
	if (pos + token.size() > source.size()) return false;
	for (std::size_t i = 0; i < token.size(); ++i) {
		const unsigned char lhs = static_cast<unsigned char>(source[pos + i]);
		const unsigned char rhs = static_cast<unsigned char>(token[i]);

		if (std::toupper(lhs) != std::toupper(rhs)) return false;
	}
	return true;
}

void skipSettingsDirectiveSpace(std::string_view source, std::size_t &pos) {
	while (pos < source.size()) {
		const char ch = source[pos];

		if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') return;
		++pos;
	}
}

bool parseSettingsQuotedLiteral(std::string_view source, std::size_t &pos, std::string &value) {
	value.clear();
	if (pos >= source.size() || source[pos] != '\'') return false;
	++pos;
	while (pos < source.size()) {
		const std::size_t quote = source.find('\'', pos);
		if (quote == std::string_view::npos) return false;
		value.append(source.substr(pos, quote - pos));
		pos = quote + 1;
		if (pos == source.size() || source[pos] != '\'') return true;
		value.push_back('\'');
		++pos;
	}
	return false;
}

bool parseSettingsDirectiveAt(std::string_view source, std::size_t pos, std::string_view token, std::size_t argCount, std::array<std::string, 4> &args, std::size_t &endPos) {
	if (!asciiEqualAt(source, pos, token)) return false;

	pos += token.size();
	skipSettingsDirectiveSpace(source, pos);
	if (pos >= source.size() || source[pos] != '(') return false;
	++pos;
	skipSettingsDirectiveSpace(source, pos);

	for (std::size_t argIndex = 0; argIndex < argCount; ++argIndex) {
		if (!parseSettingsQuotedLiteral(source, pos, args[argIndex])) return false;
		skipSettingsDirectiveSpace(source, pos);
		if (argIndex + 1 < argCount) {
			if (pos >= source.size() || source[pos] != ',') return false;
			++pos;
			skipSettingsDirectiveSpace(source, pos);
		}
	}
	if (pos >= source.size() || source[pos] != ')') return false;
	endPos = pos + 1;
	return true;
}

} // namespace

MRParsedSettingsDocument parseSettingsDocument(std::string_view source, bool acceptLegacyFeProfileToken) {
	MRParsedSettingsDocument document;
	std::array<std::string, 4> args;

	for (std::size_t pos = 0; pos < source.size(); ++pos) {
		if (source[pos] != 'M' && source[pos] != 'm') continue;
		std::size_t endPos = pos;

		if (parseSettingsDirectiveAt(source, pos, "MRSETUP", 2, args, endPos)) {
			MRParsedSettingsAssignment assignment;
			assignment.key = upperAscii(trimAscii(args[0]));
			assignment.value = std::move(args[1]);
			document.assignments.push_back(std::move(assignment));
			pos = endPos - 1;
			continue;
		}
		if (parseSettingsDirectiveAt(source, pos, "MRFEPROFILE", 4, args, endPos) || (acceptLegacyFeProfileToken && parseSettingsDirectiveAt(source, pos, "MREDITPROFILE", 4, args, endPos))) {
			MRParsedEditProfileDirective directive;
			directive.operation = std::move(args[0]);
			directive.profileId = std::move(args[1]);
			directive.arg3 = std::move(args[2]);
			directive.arg4 = std::move(args[3]);
			document.profileDirectives.push_back(std::move(directive));
			pos = endPos - 1;
			continue;
		}
		if (parseSettingsDirectiveAt(source, pos, "MRCOMPILERPROFILE", 4, args, endPos)) {
			MRParsedCompilerProfileDirective directive;
			directive.operation = std::move(args[0]);
			directive.profileId = std::move(args[1]);
			directive.arg3 = std::move(args[2]);
			directive.arg4 = std::move(args[3]);
			document.compilerProfileDirectives.push_back(std::move(directive));
			pos = endPos - 1;
		}
	}
	return document;
}

std::size_t countLegacyFeProfileDirectives(std::string_view source) {
	std::array<std::string, 4> args;
	std::size_t count = 0;

	for (std::size_t pos = 0; pos < source.size(); ++pos) {
		if (source[pos] != 'M' && source[pos] != 'm') continue;
		std::size_t endPos = pos;

		if (!parseSettingsDirectiveAt(source, pos, "MREDITPROFILE", 4, args, endPos)) continue;
		++count;
		pos = endPos - 1;
	}
	return count;
}

void preserveWorkspaceRecords(std::string &canonicalSource, std::string_view previousSource) {
	// WORKSPACE is external to the canonical model. Preserve the original
	// escaped bytes, including doubled quotes, in their original order.
	std::string lines;
	constexpr std::string_view command = "MRSETUP";
	constexpr std::string_view key = "'WORKSPACE'";
	constexpr std::string_view spaces = " \t\r\n\v\f";
	for (std::size_t i = 0; i < previousSource.size(); ++i) {
		if (previousSource[i] != 'M' && previousSource[i] != 'm') continue;
		if (!asciiEqualAt(previousSource, i, command)) continue;
		std::size_t pos = previousSource.find_first_not_of(spaces, i + command.size());
		if (pos == std::string_view::npos || previousSource[pos] != '(') continue;
		pos = previousSource.find_first_not_of(spaces, pos + 1);
		if (pos == std::string_view::npos || !asciiEqualAt(previousSource, pos, key)) continue;
		pos = previousSource.find_first_not_of(spaces, pos + key.size());
		if (pos == std::string_view::npos || previousSource[pos] != ',') continue;
		pos = previousSource.find_first_not_of(spaces, pos + 1);
		if (pos == std::string_view::npos || previousSource[pos] != '\'') continue;
		const std::size_t start = pos + 1;
		std::size_t quote = previousSource.find('\'', start);
		while (quote < previousSource.size() - 1 && previousSource[quote + 1] == '\'')
			quote = previousSource.find('\'', quote + 2);
		if (quote == std::string_view::npos) continue;
		pos = previousSource.find_first_not_of(spaces, quote + 1);
		if (pos == std::string_view::npos || previousSource[pos] != ')') continue;
		lines += "MRSETUP('WORKSPACE', '";
		lines.append(previousSource.substr(start, quote - start));
		lines += "');\n";
		i = pos;
	}
	if (lines.empty()) return;
	const std::size_t endMacro = canonicalSource.rfind("END_MACRO;");
	if (endMacro != std::string::npos) canonicalSource.insert(endMacro, lines);
}

MRFlattenedSettingsDocument flattenSettingsDocument(const MRParsedSettingsDocument &document) {
	MRFlattenedSettingsDocument flattened;
	std::size_t pathHistoryIndex = 1;
	std::size_t fileHistoryIndex = 1;
	std::size_t dialogLastPathIndex = 1;
	std::size_t dialogPathHistoryIndex = 1;
	std::size_t dialogFileHistoryIndex = 1;
	std::size_t autoexecMacroIndex = 1;

	for (const MRParsedSettingsAssignment &assignment : document.assignments)
		if (assignment.key == "PATH_HISTORY") flattened.globals[assignment.key + "[" + std::to_string(pathHistoryIndex++) + "]"] = assignment.value;
		else if (assignment.key == "FILE_HISTORY")
			flattened.globals[assignment.key + "[" + std::to_string(fileHistoryIndex++) + "]"] = assignment.value;
		else if (assignment.key == "DIALOG_LAST_PATH")
			flattened.globals[assignment.key + "[" + std::to_string(dialogLastPathIndex++) + "]"] = assignment.value;
		else if (assignment.key == "DIALOG_PATH_HISTORY")
			flattened.globals[assignment.key + "[" + std::to_string(dialogPathHistoryIndex++) + "]"] = assignment.value;
		else if (assignment.key == "DIALOG_FILE_HISTORY")
			flattened.globals[assignment.key + "[" + std::to_string(dialogFileHistoryIndex++) + "]"] = assignment.value;
		else if (assignment.key == "AUTOEXEC_MACRO")
			flattened.globals[assignment.key + "[" + std::to_string(autoexecMacroIndex++) + "]"] = assignment.value;
		else
			flattened.globals[assignment.key] = assignment.value;

	for (const MRParsedEditProfileDirective &directive : document.profileDirectives) {
		const std::string op = upperAscii(trimAscii(directive.operation));
		const std::string profileId = trimAscii(directive.profileId);
		MRFlattenedEditProfile &profile = flattened.profiles[profileId];

		if (op == "DEFINE") {
			profile.name = trimAscii(directive.arg3);
			if (profile.name.empty()) profile.name = trimAscii(directive.arg4);
			if (profile.name.empty()) profile.name = profileId;
		} else if (op == "EXT") {
			profile.extensions.push_back(normalizeEditExtensionSelector(directive.arg3));
		} else if (op == "SET")
			profile.settings[upperAscii(trimAscii(directive.arg3))] = directive.arg4;
	}

	for (auto &entry : flattened.profiles) {
		auto &extensions = entry.second.extensions;
		std::sort(extensions.begin(), extensions.end());
		extensions.erase(std::unique(extensions.begin(), extensions.end()), extensions.end());
		// Explicit SET records take precedence over the derived fields.
		entry.second.settings.try_emplace("PROFILE_NAME", std::move(entry.second.name));
		if (!extensions.empty()) entry.second.settings.try_emplace("EXTENSIONS", joinStrings(extensions, ", "));
	}
	for (const MRParsedCompilerProfileDirective &directive : document.compilerProfileDirectives) {
		const std::string op = upperAscii(trimAscii(directive.operation));
		const std::string profileId = trimAscii(directive.profileId);
		MRFlattenedEditProfile &profile = flattened.compilerProfiles[profileId];

		if (op == "DEFINE") {
			profile.name = trimAscii(directive.arg3);
			profile.settings["TOOLCHAIN"] = directive.arg4;
		} else if (op == "SET")
			profile.settings[upperAscii(trimAscii(directive.arg3))] = directive.arg4;
	}

	for (auto &entry : flattened.compilerProfiles)
		entry.second.settings.try_emplace("PROFILE_NAME", std::move(entry.second.name));
	return flattened;
}

void appendChange(std::vector<MRSettingsChangeEntry> &changes, MRSettingsChangeEntry::Kind kind, const std::string &scope, const std::string &key, const std::string &oldValue, const std::string &newValue) {
	MRSettingsChangeEntry change;

	change.kind = kind;
	change.scope = scope;
	change.key = key;
	change.oldValue = oldValue;
	change.newValue = newValue;
	changes.push_back(std::move(change));
}

void diffFlatMap(const std::string &scope, const std::map<std::string, std::string> &beforeMap, const std::map<std::string, std::string> &afterMap, std::vector<MRSettingsChangeEntry> &changes) {
	auto before = beforeMap.begin();
	auto after = afterMap.begin();
	while (before != beforeMap.end() || after != afterMap.end()) {
		if (after == afterMap.end() || (before != beforeMap.end() && before->first < after->first)) {
			appendChange(changes, MRSettingsChangeEntry::Kind::Removed, scope, before->first, before->second, {});
			++before;
		} else if (before == beforeMap.end() || after->first < before->first) {
			appendChange(changes, MRSettingsChangeEntry::Kind::Added, scope, after->first, {}, after->second);
			++after;
		} else {
			if (before->second != after->second) appendChange(changes, MRSettingsChangeEntry::Kind::Changed, scope, before->first, before->second, after->second);
			++before;
			++after;
		}
	}
}

namespace {
void diffProfiles(const char *scope, const std::map<std::string, MRFlattenedEditProfile> &before, const std::map<std::string, MRFlattenedEditProfile> &after, std::vector<MRSettingsChangeEntry> &changes) {
	const std::map<std::string, std::string> empty;
	auto left = before.begin();
	auto right = after.begin();
	while (left != before.end() || right != after.end()) {
		if (right == after.end() || (left != before.end() && left->first < right->first)) {
			diffFlatMap(scope + left->first + "'", left->second.settings, empty, changes);
			++left;
		} else if (left == before.end() || right->first < left->first) {
			diffFlatMap(scope + right->first + "'", empty, right->second.settings, changes);
			++right;
		} else {
			diffFlatMap(scope + left->first + "'", left->second.settings, right->second.settings, changes);
			++left;
			++right;
		}
	}
}
} // namespace

void diffFlattenedDocuments(const MRFlattenedSettingsDocument &before, const MRFlattenedSettingsDocument &after, std::vector<MRSettingsChangeEntry> &changes) {
	diffFlatMap("settings", before.globals, after.globals, changes);
	diffProfiles("fe-profile '", before.profiles, after.profiles, changes);
	diffProfiles("compiler-profile '", before.compilerProfiles, after.compilerProfiles, changes);
}

void markFlag(MRSettingsLoadReport &report, MRSettingsLoadReport::Flag flag) {
	report.flags |= static_cast<unsigned int>(flag);
}

bool hasFlag(const MRSettingsLoadReport &report, MRSettingsLoadReport::Flag flag) {
	return (report.flags & static_cast<unsigned int>(flag)) != 0;
}

std::string quoteValue(const std::string &value) {
	return "'" + value + "'";
}
