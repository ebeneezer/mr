#include "keymap/MRKeymapResolver.hpp"

#include <iostream>
#include <vector>

namespace {
using Context = MRKeymapContext;
using Result = MRKeymapResolver::ResultKind;

bool checkKeymap() {
	const auto first = MRKeymapSequence::parse("<Ctrl+K> <Z>");
	const auto other = MRKeymapSequence::parse("<Ctrl+K> <A>");
	const auto prefix = MRKeymapSequence::parse("<CtrlK>");
	const auto escape = MRKeymapToken::parse("<Esc>");
	if (!first || !other || !prefix || !escape) return false;

	// Source order must win over alphabetical order for a shorter conflicting sequence.
	const MRKeymapBindingTarget up{MRKeymapBindingType::Action, "MRMAC_CURSOR_UP"};
	const MRKeymapBindingTarget down{MRKeymapBindingType::Action, "MRMAC_CURSOR_DOWN"};
	const std::vector<MRKeymapProfile> input{{"Test", "", {
	    {"Test", Context::Edit, up, *first, "Old"},
	    {"Test", Context::Edit, down, *other, "Down"},
	    {"Test", Context::Edit, up, *prefix, "Conflict"},
	    {"Test", Context::Edit, up, *first, "Updated"},
	    {"Test", Context::Dialog, down, *first, "Dialog"},
	}}};
	const auto result = canonicalizeKeymapProfiles(input, "Test", MRKeymapCanonicalizationMode::UntrustedIngress);
	if (result.profiles.size() != 1 || result.profiles.front().bindings.size() != 3 || result.diagnostics.size() != 1) return false;
	const auto &error = result.diagnostics.front();
	if (error.kind != MRKeymapDiagnosticKind::TerminalPrefixConflict || error.bindingIndex != 2 || error.message.find(first->toString()) == std::string::npos) return false;

	MRKeymapResolver resolver;
	if (!resolver.rebuild(result.profiles, result.activeProfileName)) return false;
	const MRKeymapToken &start = prefix->tokens().front();
	if (resolver.resolve(Context::Edit, start).kind != Result::Pending) return false;
	if (resolver.resolve(Context::Dialog, start).kind != Result::Pending) return false;
	if (resolver.resolve(Context::Dialog, *escape).kind != Result::Aborted) return false;
	if (resolver.hasPending(Context::Dialog) || !resolver.hasPending(Context::Edit)) return false;
	const auto match = resolver.resolve(Context::Edit, first->tokens().back());
	if (match.kind != Result::Matched || !(match.target == up) || match.description != "Updated") return false;
	if (resolver.resolve(Context::Edit, start).kind != Result::Pending) return false;
	if (resolver.resolve(Context::Edit, start).kind != Result::Invalid || resolver.hasPending(Context::Edit)) return false;
	if (resolver.resolve(Context::Dialog, start).kind != Result::Pending) return false;
	return resolver.rebuild(result.profiles, "") && !resolver.hasPending(Context::Dialog);
}
} // namespace

int main() {
	if (!checkKeymap()) {
		std::cerr << "Keymap conflict or context isolation regression\n";
		return 1;
	}
	return 0;
}
