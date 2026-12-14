#include "MRVMRuntimeKv.hpp"

#include "../mrmac.h"

#include <cctype>

namespace {
using Value = VirtualMachine::Value;
}

MRVMRuntimeKv::MRVMRuntimeKv() : rootHandle(0) {
	store.setIoTrackingEnabled(true);
	rootHandle = store.createHash();
}

MRVMHashStore &MRVMRuntimeKv::globalStore() noexcept {
	return store;
}

const MRVMHashStore &MRVMRuntimeKv::globalStore() const noexcept {
	return store;
}

Value MRVMRuntimeKv::ensureRoot(const std::string &name) {
	return ensureChild(makeGlobalHashValue(rootHandle), upperKey(name));
}

bool MRVMRuntimeKv::findRoot(const std::string &name, Value &root) {
	return findChild(makeGlobalHashValue(rootHandle), upperKey(name), root);
}

Value MRVMRuntimeKv::ensureChild(const Value &parent, const std::string &key) {
	Value child;
	if (findChild(parent, key, child)) return child;
	child = makeGlobalHashValue(store.createHash());
	mrvmHashWriteValue(store, store, parent, key, child);
	return child;
}

bool MRVMRuntimeKv::findChild(const Value &parent, const std::string &key, Value &child) {
	return store.tryRead(parent.hashHandle, key, child) && child.type == TYPE_HASH;
}

bool MRVMRuntimeKv::eraseChild(const Value &parent, const std::string &key) {
	Value child;
	if (!store.tryRead(parent.hashHandle, key, child)) return false;
	mrvmHashEraseValue(store, store, parent, key);
	store.eraseValueTrees(child, true);
	return true;
}

Value MRVMRuntimeKv::replaceChild(const Value &parent, const std::string &key) {
	static_cast<void>(eraseChild(parent, key));
	return ensureChild(parent, key);
}

std::string MRVMRuntimeKv::upperKey(std::string value) {
	for (char &c : value)
		if (c < 'A' || c > 'Z') c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
	return value;
}

Value MRVMRuntimeKv::makeGlobalHashValue(int handle) {
	Value value;
	value.type = TYPE_HASH;
	value.hashHandle = handle;
	value.globalStorage = true;
	return value;
}
