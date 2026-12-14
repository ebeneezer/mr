#include "MRKeymapResolver.hpp"

#include "../config/settings/MRSettingsRuntime.hpp"
#include "../mrmac/mrmac.h"
#include "../mrmac/vm/MRVMRuntimeKv.hpp"
#include "../mrmac/vm/MRVMRuntimeState.hpp"
#include "../mrmac/vm/MRVMValue.hpp"

#include <mutex>
#include <utility>

namespace {
MRKeymapResolver g_runtimeKeymapResolver;

using Value = VirtualMachine::Value;

Value pendingKeymapRoot(MRVMRuntimeKv &runtimeKv) {
	Value keymap = runtimeKv.ensureRoot("KEYMAP");
	Value runtime = runtimeKv.ensureChild(keymap, "runtime");
	return runtimeKv.ensureChild(runtime, "pending");
}

const MRKeymapProfile *findActiveProfile(std::span<const MRKeymapProfile> profiles, std::string_view activeProfileName) noexcept {
	for (const MRKeymapProfile &profile : profiles)
		if (profile.name == activeProfileName) return &profile;
	return nullptr;
}
} // namespace

bool MRKeymapResolver::isAbortToken(const MRKeymapToken &token) noexcept {
	return token.baseKey() == MRKeymapBaseKey::Esc && token.modifiers() == 0;
}

std::string MRKeymapResolver::sequenceText(std::span<const MRKeymapToken> tokens) {
	std::string text;

	for (const MRKeymapToken &token : tokens)
		token.appendTo(text);
	return text;
}

bool MRKeymapResolver::rebuild(std::span<const MRKeymapProfile> profiles, std::string_view activeProfileName, std::string *errorMessage) {
	const MRKeymapProfile *activeProfile = findActiveProfile(profiles, activeProfileName);
	const std::span<const MRKeymapBindingRecord> bindings = activeProfile != nullptr ? std::span<const MRKeymapBindingRecord>(activeProfile->bindings) : std::span<const MRKeymapBindingRecord>();

	resetPending();
	return trie.rebuild(bindings, errorMessage);
}

MRKeymapResolver::Result MRKeymapResolver::resolve(MRKeymapContext context, const MRKeymapToken &token) {
	Result result;
	result.context = context;
	if (context == MRKeymapContext::None) return result;

	// Read and commit this context's sequence under one VM lock. The caller
	// dispatches the resulting action or macro only after resolve returns.
	std::lock_guard<std::recursive_mutex> lock(mrvmExecutionMutex());
	MRVMRuntimeKv &runtimeKv = mrvmRuntimeKv();
	MRVMHashStore &store = runtimeKv.globalStore();
	const Value pending = pendingKeymapRoot(runtimeKv);
	const std::string key = std::to_string(static_cast<std::size_t>(context));
	Value stored;
	const bool present = store.tryRead(pending.hashHandle, key, stored);
	std::vector<MRKeymapToken> tokens;
	if (present && stored.type == TYPE_STR_ARRAY) {
		tokens.reserve(stored.arrayValues.size() + 1);
		for (const Value &value : stored.arrayValues) {
			if (value.type != TYPE_STR) continue;
			const auto parsed = MRKeymapToken::parse(value.s);
			if (parsed) tokens.push_back(*parsed);
		}
	}
	if (!tokens.empty() && isAbortToken(token)) {
		result.kind = ResultKind::Aborted;
		result.sequenceText = sequenceText(tokens);
		mrvmHashEraseValue(store, store, pending, key);
		return result;
	}

	std::span<const MRKeymapToken> sequence(&token, 1);
	if (!tokens.empty()) {
		tokens.push_back(token);
		sequence = tokens;
	}
	result.sequenceText = sequenceText(sequence);
	MRKeymapTrie::Decision decision = trie.decide(context, sequence);
	switch (decision.kind) {
		case MRKeymapTrie::DecisionKind::Matched:
			result.kind = ResultKind::Matched;
			result.target = std::move(decision.target);
			result.description = std::move(decision.description);
			break;
		case MRKeymapTrie::DecisionKind::Pending: {
			result.kind = ResultKind::Pending;
			Value next = mrvmMakeArrayValue(TYPE_STR);
			next.globalStorage = true;
			next.arrayValues.reserve(sequence.size());
			for (const MRKeymapToken &part : sequence)
				next.arrayValues.push_back(mrvmMakeString(part.toString()));
			mrvmHashWriteValue(store, store, pending, key, next);
			return result;
		}
		case MRKeymapTrie::DecisionKind::NoMatch:
			if (sequence.size() > 1) result.kind = ResultKind::Invalid;
			break;
	}
	if (present) mrvmHashEraseValue(store, store, pending, key);
	return result;
}

bool MRKeymapResolver::hasPending(MRKeymapContext context) const {
	if (context == MRKeymapContext::None) return false;
	std::lock_guard<std::recursive_mutex> lock(mrvmExecutionMutex());
	MRVMRuntimeKv &runtimeKv = mrvmRuntimeKv();
	Value pending, stored;
	if (!runtimeKv.findRoot("KEYMAP", pending) || !runtimeKv.findChild(pending, "runtime", pending) || !runtimeKv.findChild(pending, "pending", pending)) return false;
	const std::string key = std::to_string(static_cast<std::size_t>(context));
	if (!runtimeKv.globalStore().tryRead(pending.hashHandle, key, stored) || stored.type != TYPE_STR_ARRAY) return false;
	for (const Value &value : stored.arrayValues)
		if (value.type == TYPE_STR && MRKeymapToken::parse(value.s)) return true;
	return false;
}

void MRKeymapResolver::resetPending() {
	std::lock_guard<std::recursive_mutex> lock(mrvmExecutionMutex());
	MRVMRuntimeKv &runtimeKv = mrvmRuntimeKv();
	Value keymap;
	Value runtime;

	if (!runtimeKv.findRoot("KEYMAP", keymap) || !runtimeKv.findChild(keymap, "runtime", runtime)) return;
	static_cast<void>(runtimeKv.eraseChild(runtime, "pending"));
}

MRKeymapResolver &runtimeKeymapResolver() noexcept {
	return g_runtimeKeymapResolver;
}
