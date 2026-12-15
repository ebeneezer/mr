#include "MRVMRuntimeGlobals.hpp"

#include "MRVMHash.hpp"

#include "../mrmac.h"

#include <cctype>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <utility>

namespace {
using Value = VirtualMachine::Value;

std::string upperKey(std::string value) {
	for (char &c : value)
		c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
	return value;
}

Value makeIntValue(int value) {
	Value result;
	result.type = TYPE_INT;
	result.i = value;
	return result;
}

Value makeStringValue(const std::string &value) {
	Value result;
	result.type = TYPE_STR;
	result.s = value;
	return result;
}

bool parseUint64Text(const std::string &text, std::uint64_t &value) {
	value = 0;
	if (text.empty()) return false;
	for (std::size_t index = 0; index < text.size(); ++index) {
		const unsigned char ch = static_cast<unsigned char>(text[index]);
		std::uint64_t digit;
		if (std::isdigit(ch) == 0) return false;
		digit = static_cast<std::uint64_t>(ch - static_cast<unsigned char>('0'));
		if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) return false;
		value = value * 10 + digit;
	}
	return true;
}

int valueAsInt(const Value &value, int fallback) {
	std::uint64_t parsed = 0;

	if (value.type == TYPE_INT) return value.i;
	if (value.type == TYPE_STR && parseUint64Text(value.s, parsed)) return static_cast<int>(parsed);
	return fallback;
}

std::uint64_t valueAsUint64(const Value &value, std::uint64_t fallback) {
	std::uint64_t parsed = 0;

	if (value.type == TYPE_INT) return value.i > 0 ? static_cast<std::uint64_t>(value.i) : 0;
	if (value.type == TYPE_STR && parseUint64Text(value.s, parsed)) return parsed;
	return fallback;
}

Value ensureMacroGlobalsHash(MRVMRuntimeKv &runtimeKv) {
	return runtimeKv.ensureRoot("MACROGLOBALS");
}

bool findMacroGlobalsHash(MRVMRuntimeKv &runtimeKv, Value &root) {
	return runtimeKv.findRoot("MACROGLOBALS", root);
}

Value ensureMacroGlobalsChildPath(MRVMRuntimeKv &runtimeKv, std::initializer_list<const char *> keys) {
	Value current = ensureMacroGlobalsHash(runtimeKv);

	for (const char *key : keys)
		current = runtimeKv.ensureChild(current, key != nullptr ? key : "");
	return current;
}

bool findMacroGlobalsChildPath(MRVMRuntimeKv &runtimeKv, std::initializer_list<const char *> keys, Value &child) {
	Value current;

	if (!findMacroGlobalsHash(runtimeKv, current)) return false;
	for (const char *key : keys) {
		if (!runtimeKv.findChild(current, key != nullptr ? key : "", child)) return false;
		current = child;
	}
	return true;
}

void hashWriteInt(MRVMRuntimeKv &runtimeKv, const Value &hash, const std::string &key, int value) {
	MRVMHashStore &store = runtimeKv.globalStore();

	mrvmHashWriteValue(store, store, hash, key, makeIntValue(value));
}

void hashWriteUint(MRVMRuntimeKv &runtimeKv, const Value &hash, const std::string &key, std::uint64_t value) {
	MRVMHashStore &store = runtimeKv.globalStore();

	mrvmHashWriteValue(store, store, hash, key, makeStringValue(std::to_string(value)));
}

void hashWriteString(MRVMRuntimeKv &runtimeKv, const Value &hash, const std::string &key, const std::string &value) {
	MRVMHashStore &store = runtimeKv.globalStore();

	mrvmHashWriteValue(store, store, hash, key, makeStringValue(value));
}

int hashReadInt(MRVMRuntimeKv &runtimeKv, const Value &hash, const std::string &key, int fallback) {
	MRVMHashStore &store = runtimeKv.globalStore();

	Value value;
	if (!store.tryRead(hash.hashHandle, key, value)) return fallback;
	return valueAsInt(value, fallback);
}

std::uint64_t hashReadUint(MRVMRuntimeKv &runtimeKv, const Value &hash, const std::string &key, std::uint64_t fallback) {
	MRVMHashStore &store = runtimeKv.globalStore();

	Value value;
	if (!store.tryRead(hash.hashHandle, key, value)) return fallback;
	return valueAsUint64(value, fallback);
}

std::string hashReadString(MRVMRuntimeKv &runtimeKv, const Value &hash, const std::string &key) {
	MRVMHashStore &store = runtimeKv.globalStore();

	Value value;
	if (!store.tryRead(hash.hashHandle, key, value)) return std::string();
	if (value.type == TYPE_STR) return std::move(value.s);
	if (value.type == TYPE_INT) return std::to_string(value.i);
	return std::string();
}

void writeGlobalEntryHash(MRVMRuntimeKv &runtimeKv, const Value &hash, int type, const Value &value) {
	MRVMHashStore &store = runtimeKv.globalStore();

	hashWriteInt(runtimeKv, hash, "type", type);
	mrvmHashWriteValue(store, store, hash, "value", value);
}

bool readGlobalEntryHash(MRVMRuntimeKv &runtimeKv, const Value &hash, MRVMRuntimeGlobalEntry &entry) {
	MRVMHashStore &store = runtimeKv.globalStore();

	Value type;
	if (!store.tryRead(hash.hashHandle, "type", type)) return false;
	if (!store.tryRead(hash.hashHandle, "value", entry.value)) return false;
	entry.type = valueAsInt(type, TYPE_INT);
	return true;
}

bool findRuntimeGlobalEntryHash(MRVMRuntimeKv &runtimeKv, const std::string &key, Value &entryHash) {
	Value byName;

	if (!findMacroGlobalsChildPath(runtimeKv, {"runtime", "byName"}, byName)) return false;
	return runtimeKv.findChild(byName, key, entryHash);
}

void appendMacroGlobalOrderKeyIfMissing(MRVMRuntimeKv &runtimeKv, const std::string &key) {
	Value order = ensureMacroGlobalsChildPath(runtimeKv, {"runtime", "order"});
	const int count = hashReadInt(runtimeKv, order, "count", 0);

	// Erased globals can keep their slot. The order can also be cleared independently.
	for (int index = 1; index <= count; ++index)
		if (!key.empty() && hashReadString(runtimeKv, order, std::to_string(index)) == key) return;
	hashWriteInt(runtimeKv, order, "count", count + 1);
	hashWriteString(runtimeKv, order, std::to_string(count + 1), key);
}
} // namespace

std::vector<std::string> mrvmRuntimeGlobalOrderValues(MRVMRuntimeKv &runtimeKv) {
	std::vector<std::string> values;
	Value order;
	const int count = findMacroGlobalsChildPath(runtimeKv, {"runtime", "order"}, order) ? hashReadInt(runtimeKv, order, "count", 0) : 0;

	values.reserve(count > 0 ? static_cast<std::size_t>(count) : 0);
	for (int index = 1; index <= count; ++index) {
		std::string key = hashReadString(runtimeKv, order, std::to_string(index));
		if (!key.empty()) values.push_back(std::move(key));
	}
	return values;
}

std::size_t mrvmRuntimeGlobalEnumIndex(MRVMRuntimeKv &runtimeKv) {
	Value enumeration;

	if (!findMacroGlobalsChildPath(runtimeKv, {"runtime", "enumeration"}, enumeration)) return 0;
	return static_cast<std::size_t>(hashReadUint(runtimeKv, enumeration, "globalIndex", 0));
}

void mrvmRuntimeGlobalSetEnumIndex(MRVMRuntimeKv &runtimeKv, std::size_t index) {
	hashWriteUint(runtimeKv, ensureMacroGlobalsChildPath(runtimeKv, {"runtime", "enumeration"}), "globalIndex", index);
}

bool mrvmRuntimeGlobalRead(MRVMRuntimeKv &runtimeKv, const std::string &name, MRVMRuntimeGlobalEntry &entry) {
	Value entryHash;
	const std::string key = upperKey(name);

	if (!findRuntimeGlobalEntryHash(runtimeKv, key, entryHash)) return false;
	return readGlobalEntryHash(runtimeKv, entryHash, entry);
}

void mrvmRuntimeGlobalWrite(MRVMRuntimeKv &runtimeKv, const std::string &name, int type, const Value &value) {
	Value byName = ensureMacroGlobalsChildPath(runtimeKv, {"runtime", "byName"});
	const std::string key = upperKey(name);
	Value entryHash = runtimeKv.ensureChild(byName, key);

	writeGlobalEntryHash(runtimeKv, entryHash, type, value);
	appendMacroGlobalOrderKeyIfMissing(runtimeKv, key);
}

bool mrvmRuntimeGlobalErase(MRVMRuntimeKv &runtimeKv, const std::string &name) {
	Value byName;

	if (!findMacroGlobalsChildPath(runtimeKv, {"runtime", "byName"}, byName)) return false;
	return runtimeKv.eraseChild(byName, upperKey(name));
}

void mrvmRuntimeGlobalClearOrderAndEnumeration(MRVMRuntimeKv &runtimeKv) {
	Value runtime = ensureMacroGlobalsChildPath(runtimeKv, {"runtime"});

	static_cast<void>(runtimeKv.eraseChild(runtime, "order"));
	static_cast<void>(runtimeKv.eraseChild(runtime, "enumeration"));
}
