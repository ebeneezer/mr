#include "MRFileIOUtils.hpp"
#include "../MRPrivilegedFileBroker.hpp"
#include "../../config/settings/MRSettingsRuntime.hpp"
#include "MRStringUtils.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <limits.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#if defined(__x86_64__) || defined(__i386__)
#include <immintrin.h>
#endif

namespace {

constexpr unsigned char kCtrlZ = 0x1Au;
constexpr std::size_t kBinaryFileProbeSampleSize = 8192;

bool boundarySampleContainsNul(int fd, off_t offset, std::size_t length, std::array<char, kBinaryFileProbeSampleSize> &buffer) noexcept {
	ssize_t count = 0;

	if (length == 0) return false;
	for (;;) {
		count = ::pread(fd, buffer.data(), length, offset);
		if (count >= 0 || errno != EINTR) break;
	}
	return count > 0 && std::memchr(buffer.data(), '\0', static_cast<std::size_t>(count)) != nullptr;
}

bool readFileBytes(const std::string &path, std::string &out, std::string &outError, const std::atomic_bool *cancelFlag, bool &cancelled) {
	constexpr std::size_t kReadChunkSize = 64 * 1024;
	std::array<char, kReadChunkSize> buffer;
	struct stat st {};
	int fd = -1;

	// Ordinary reads publish the new value only on success. Cancellable
	// scans reuse their caller's buffer and clear it on failure.
	std::string staged;
	std::string &data = cancelFlag ? out : staged;
	data.clear();
	cancelled = false;
	if (cancelFlag && cancelFlag->load(std::memory_order_acquire)) {
		cancelled = true;
		outError.clear();
		return false;
	}
	fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if (fd < 0) {
		outError = "Could not open file: " + path;
		return false;
	}
	if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) data.reserve(static_cast<std::size_t>(st.st_size));
	for (;;) {
		ssize_t count = 0;

		if (cancelFlag && cancelFlag->load(std::memory_order_acquire)) {
			cancelled = true;
			data.clear();
			outError.clear();
			::close(fd);
			return false;
		}
		count = ::read(fd, buffer.data(), buffer.size());
		if (count > 0) {
			data.append(buffer.data(), static_cast<std::size_t>(count));
			continue;
		}
		if (count == 0) break;
		if (errno == EINTR) continue;
		// The ordinary stream reader returned empty content for an opened
		// directory. Cancellable search reads report it as an I/O error.
		if (errno == EISDIR && !cancelFlag) break;
		data.clear();
		outError = "Error while reading file: " + path;
		::close(fd);
		return false;
	}
	::close(fd);
	if (!cancelFlag) out = std::move(staged);
	outError.clear();
	return true;
}

inline bool isTrimWhitespaceByte(unsigned char byte) noexcept {
	return byte == static_cast<unsigned char>(' ') || byte == static_cast<unsigned char>('\t') || byte == static_cast<unsigned char>('\v') || byte == static_cast<unsigned char>('\f');
}

std::size_t trimmedTrailingWhitespaceLengthScalar(std::string_view text) noexcept {
	std::size_t length = text.size();
	while (length > 0 && isTrimWhitespaceByte(static_cast<unsigned char>(text[length - 1])))
		--length;
	return length;
}

#if (defined(__x86_64__) || defined(__i386__)) && (defined(__clang__) || defined(__GNUC__))
__attribute__((target("avx2")))
std::size_t trimmedTrailingWhitespaceLengthAvx2(std::string_view text) noexcept {
	const __m256i wsSpace = _mm256_set1_epi8(' ');
	const __m256i wsTab = _mm256_set1_epi8('\t');
	const __m256i wsVTab = _mm256_set1_epi8('\v');
	const __m256i wsFormFeed = _mm256_set1_epi8('\f');
	std::size_t length = text.size();

	while (length >= 32) {
		const char *block = text.data() + length - 32;
		const __m256i bytes = _mm256_loadu_si256(reinterpret_cast<const __m256i *>(block));
		const __m256i isSpace = _mm256_cmpeq_epi8(bytes, wsSpace);
		const __m256i isTab = _mm256_cmpeq_epi8(bytes, wsTab);
		const __m256i isVTab = _mm256_cmpeq_epi8(bytes, wsVTab);
		const __m256i isFormFeed = _mm256_cmpeq_epi8(bytes, wsFormFeed);
		const __m256i isWs = _mm256_or_si256(_mm256_or_si256(isSpace, isTab), _mm256_or_si256(isVTab, isFormFeed));
		const std::uint32_t mask = static_cast<std::uint32_t>(_mm256_movemask_epi8(isWs));

		if (mask == 0xFFFFFFFFu) {
			length -= 32;
			continue;
		}
		const std::uint32_t nonWsMask = ~mask;
		const int highestBit = 31 - __builtin_clz(nonWsMask);
		return length - 32 + static_cast<std::size_t>(highestBit + 1);
	}
	return trimmedTrailingWhitespaceLengthScalar(text.substr(0, length));
}
#endif

#if defined(__SSE2__) && (defined(__x86_64__) || defined(__i386__))
std::size_t trimmedTrailingWhitespaceLengthSse2(std::string_view text) noexcept {
	const __m128i wsSpace = _mm_set1_epi8(' ');
	const __m128i wsTab = _mm_set1_epi8('\t');
	const __m128i wsVTab = _mm_set1_epi8('\v');
	const __m128i wsFormFeed = _mm_set1_epi8('\f');
	std::size_t length = text.size();

	while (length >= 16) {
		const char *block = text.data() + length - 16;
		const __m128i bytes = _mm_loadu_si128(reinterpret_cast<const __m128i *>(block));
		const __m128i isSpace = _mm_cmpeq_epi8(bytes, wsSpace);
		const __m128i isTab = _mm_cmpeq_epi8(bytes, wsTab);
		const __m128i isVTab = _mm_cmpeq_epi8(bytes, wsVTab);
		const __m128i isFormFeed = _mm_cmpeq_epi8(bytes, wsFormFeed);
		const __m128i isWs = _mm_or_si128(_mm_or_si128(isSpace, isTab), _mm_or_si128(isVTab, isFormFeed));
		const std::uint32_t mask = static_cast<std::uint32_t>(_mm_movemask_epi8(isWs));

		if (mask == 0xFFFFu) {
			length -= 16;
			continue;
		}
		const std::uint32_t nonWsMask = (~mask) & 0xFFFFu;
		const int highestBit = 31 - __builtin_clz(nonWsMask);
		return length - 16 + static_cast<std::size_t>(highestBit + 1);
	}
	return trimmedTrailingWhitespaceLengthScalar(text.substr(0, length));
}
#endif

std::size_t trimmedTrailingWhitespaceLength(std::string_view text) noexcept {
#if (defined(__x86_64__) || defined(__i386__)) && (defined(__clang__) || defined(__GNUC__))
	if (__builtin_cpu_supports("avx2")) return trimmedTrailingWhitespaceLengthAvx2(text);
#endif
#if defined(__SSE2__) && (defined(__x86_64__) || defined(__i386__))
	return trimmedTrailingWhitespaceLengthSse2(text);
#else
	return trimmedTrailingWhitespaceLengthScalar(text);
#endif
}

void appendLineBody(std::string_view text, bool complete, const MRTextSaveOptions &options, MRTextSaveStreamState &state, std::string &output) {
	std::string_view trailing;
	if (options.truncateTrailingWhitespace && !text.empty() && isTrimWhitespaceByte(static_cast<unsigned char>(text.back()))) {
		const std::size_t keep = trimmedTrailingWhitespaceLength(text);
		if (!complete) trailing = text.substr(keep);
		text = text.substr(0, keep);
	}

	auto append = [&](std::string_view bytes) {
		if (!options.useTabs) {
			const std::size_t width = static_cast<std::size_t>(std::max(1, options.tabSize));
			for (std::size_t tab = bytes.find('\t'); tab != std::string_view::npos; tab = bytes.find('\t')) {
				output.append(bytes.data(), tab);
				state.column += tab;
				const std::size_t spaces = width - state.column % width;
				output.append(spaces, ' ');
				state.column += spaces;
				bytes.remove_prefix(tab + 1);
			}
		}
		output.append(bytes);
		state.column += bytes.size();
	};
	if (!text.empty()) {
		if (!state.pendingWhitespace.empty()) {
			append(state.pendingWhitespace);
			state.pendingWhitespace.clear();
		}
		append(text);
	}
	if (complete) {
		state.pendingWhitespace.clear();
		state.column = 0;
	} else if (!trailing.empty()) state.pendingWhitespace.append(trailing);
}

} // namespace

int createCloseOnExecPipe(int descriptors[2]) {
#if defined(__APPLE__)
	char directory[] = "/tmp/mr-pipe.XXXXXX";
	char path[sizeof(directory) + sizeof("/pipe") - 1];
	if (::mkdtemp(directory) == nullptr) return -1;
	std::snprintf(path, sizeof(path), "%s/pipe", directory);
	if (::mkfifo(path, 0600) != 0) {
		const int error = errno;
		::rmdir(directory);
		errno = error;
		return -1;
	}

	// Open both ends with close-on-exec set atomically before exposing their descriptors.
	const int readEnd = ::open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	const int writeEnd = readEnd < 0 ? -1 : ::open(path, O_WRONLY | O_CLOEXEC);
	int error = writeEnd < 0 ? errno : 0;
	if (::unlink(path) != 0 && error == 0) error = errno;
	if (::rmdir(directory) != 0 && error == 0) error = errno;
	if (error == 0 && ::fcntl(readEnd, F_SETFL, 0) != 0) error = errno;
	if (error != 0) {
		if (readEnd >= 0) ::close(readEnd);
		if (writeEnd >= 0) ::close(writeEnd);
		errno = error;
		return -1;
	}
	descriptors[0] = readEnd;
	descriptors[1] = writeEnd;
	return 0;
#else
	return ::pipe2(descriptors, O_CLOEXEC);
#endif
}

#if defined(__APPLE__)
std::string currentExecutablePath() {
	std::uint32_t size = 0;
	_NSGetExecutablePath(nullptr, &size);
	if (size == 0) return {};
	std::string path(size, '\0');
	if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
	char resolved[PATH_MAX];
	return ::realpath(path.c_str(), resolved) != nullptr ? std::string(resolved) : std::string();
}
#endif

bool readTextFile(const std::string &path, std::string &out) {
	std::string error;
	return readTextFile(path, out, error);
}

bool readTextFile(const std::string &path, std::string &out, std::string &outError) {
	bool cancelled = false;
	return readFileBytes(path, out, outError, nullptr, cancelled);
}

bool readTextFileCancellable(const std::string &path, std::string &out, std::string &outError, const std::atomic_bool &cancelFlag, bool &cancelled) {
	return readFileBytes(path, out, outError, &cancelFlag, cancelled);
}

bool writeTextFile(std::string_view path, std::string_view content) {
	std::ofstream file(std::string(path), std::ios::out | std::ios::trunc | std::ios::binary);
	if (!file.is_open()) return false;
	file << content;
	return file.good();
}

bool writeTextFile(const std::string &path, const std::string &content) {
	return writeTextFile(std::string_view(path), std::string_view(content));
}

bool fileContainsNulInBoundarySamples(const std::string &path) noexcept {
	std::array<char, kBinaryFileProbeSampleSize> buffer{};
	struct stat st {};
	int fd = -1;
	bool detected = false;

	if (path.empty()) return false;
	fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0) {
		std::string ignoredError;
		fd = mrPrivilegedFileBrokerOpenReadOnly(path, ignoredError);
	}
	if (fd < 0) return false;
	if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
		const std::size_t headLength = static_cast<std::size_t>(std::min<off_t>(st.st_size, static_cast<off_t>(kBinaryFileProbeSampleSize)));

		detected = boundarySampleContainsNul(fd, 0, headLength, buffer);
		if (!detected && st.st_size > static_cast<off_t>(kBinaryFileProbeSampleSize)) {
			const off_t tailOffset = std::max<off_t>(static_cast<off_t>(kBinaryFileProbeSampleSize), st.st_size - static_cast<off_t>(kBinaryFileProbeSampleSize));
			const std::size_t tailLength = static_cast<std::size_t>(st.st_size - tailOffset);

			detected = boundarySampleContainsNul(fd, tailOffset, tailLength, buffer);
		}
	}
	::close(fd);
	return detected;
}

MRTextSaveOptions textSaveOptionsFromEditSettings(const MREditSetupSettings &settings) {
	MRTextSaveOptions options;
	const std::string fileType = upperAscii(settings.fileType);

	options.binaryMode = fileType == "BINARY";
	options.legacyLineEndings = fileType == "LEGACY_TEXT";
	options.eofCtrlZ = !options.binaryMode && settings.eofCtrlZ;
	options.eofCrLf = !options.binaryMode && settings.eofCrLf;
	options.useTabs = settings.tabExpand;
	options.truncateTrailingWhitespace = settings.truncateSpaces;
	options.tabSize = std::max(1, settings.tabSize);
	return options;
}

MRTextSaveOptions effectiveTextSaveOptionsForPath(std::string_view path, std::size_t *outOptionsHash) {
	MREditSetupSettings settings = configuredEditSetupSettings();
	MREditSetupSettings effective;
	MRTextSaveOptions options;
	std::string normalizedPath = trimAscii(path);

	if (!normalizedPath.empty() && effectiveEditSetupSettingsForPath(normalizedPath, effective, nullptr)) settings = effective;
	options = textSaveOptionsFromEditSettings(settings);
	if (outOptionsHash != nullptr) *outOptionsHash = hashTextSaveOptions(options);
	return options;
}

std::size_t hashTextSaveOptions(const MRTextSaveOptions &options) {
	std::uint64_t hash = 1469598103934665603ull;
	auto appendByte = [&](std::uint8_t value) {
		hash ^= static_cast<std::uint64_t>(value);
		hash *= 1099511628211ull;
	};
	auto appendInt = [&](int value) {
		for (int shift = 0; shift < 32; shift += 8)
			appendByte(static_cast<std::uint8_t>((static_cast<std::uint32_t>(value) >> shift) & 0xFFu));
	};

	appendByte(static_cast<std::uint8_t>(options.binaryMode ? 1 : 0));
	appendByte(static_cast<std::uint8_t>(options.legacyLineEndings ? 1 : 0));
	appendByte(static_cast<std::uint8_t>(options.eofCtrlZ ? 1 : 0));
	appendByte(static_cast<std::uint8_t>(options.eofCrLf ? 1 : 0));
	appendByte(static_cast<std::uint8_t>(options.useTabs ? 1 : 0));
	appendByte(static_cast<std::uint8_t>(options.truncateTrailingWhitespace ? 1 : 0));
	appendInt(options.tabSize);
	return static_cast<std::size_t>(hash);
}

void appendNormalizedTextSaveChunk(std::string_view chunk, const MRTextSaveOptions &options, MRTextSaveStreamState &state, std::string &output) {
	if (chunk.empty()) return;
	if (options.binaryMode) {
		output.append(chunk);
		return;
	}

	// A CR already ended a line. Only its immediately following LF is redundant.
	if (state.pendingCarriageReturn) {
		if (!state.deferredCtrlZ && chunk.front() == '\n') chunk.remove_prefix(1);
		state.pendingCarriageReturn = false;
		if (chunk.empty()) return;
	}
	const bool literalCtrlZ = state.deferredCtrlZ;
	state.deferredCtrlZ = static_cast<unsigned char>(chunk.back()) == kCtrlZ;
	if (state.deferredCtrlZ) chunk.remove_suffix(1);
	if (!literalCtrlZ && chunk.empty()) return;

	const std::string_view ending = options.legacyLineEndings ? "\r\n" : "\n";
	if (state.pendingLineEnding) {
		output.append(ending);
		state.pendingLineEnding = false;
	}
	if (literalCtrlZ) appendLineBody("\x1a", false, options, state, output);

	// Keep runs of unchanged lines together. Only a noncanonical line or a
	// piece boundary needs the tab, whitespace and end-of-stream state.
	std::size_t start = 0;
	std::size_t run = 0;
	std::size_t cr = chunk.find('\r');
	while (start < chunk.size()) {
		const std::size_t limit = cr == std::string_view::npos ? chunk.size() : cr;
		const void *lf = std::memchr(chunk.data() + start, '\n', limit - start);
		const std::size_t end = lf == nullptr ? limit : static_cast<const char *>(lf) - chunk.data();
		if (end == chunk.size()) break;
		const bool pair = end == cr && end + 1 < chunk.size() && chunk[end + 1] == '\n';
		const std::size_t next = end + (pair ? 2 : 1);
		if (end == cr) cr = chunk.find('\r', next);
		const std::string_view line = chunk.substr(start, end - start);
		if (next < chunk.size() && (options.legacyLineEndings ? pair : lf != nullptr) &&
		    state.column == 0 && state.pendingWhitespace.empty() &&
		    (!options.truncateTrailingWhitespace || line.empty() || !isTrimWhitespaceByte(static_cast<unsigned char>(line.back()))) &&
		    (options.useTabs || line.find('\t') == std::string_view::npos)) {
			start = next;
			continue;
		}
		if (run < start) output.append(chunk.data() + run, start - run);
		appendLineBody(line, true, options, state, output);
		if (next == chunk.size()) {
			state.pendingLineEnding = true;
			state.pendingCarriageReturn = !pair && lf == nullptr;
		} else output.append(ending);
		start = run = next;
	}
	if (run < start) output.append(chunk.data() + run, start - run);
	if (start < chunk.size()) appendLineBody(chunk.substr(start), false, options, state, output);
}

void finalizeNormalizedTextSaveStream(const MRTextSaveOptions &options, MRTextSaveStreamState &state, std::string &output) {
	if (options.binaryMode) return;
	state.pendingWhitespace.clear();
	state.column = 0;
	state.pendingLineEnding = state.pendingCarriageReturn = state.deferredCtrlZ = false;
	if (options.eofCrLf || options.legacyLineEndings) output.push_back('\r');
	output.push_back('\n');
	if (options.eofCtrlZ) output.push_back(static_cast<char>(kCtrlZ));
}

std::string normalizeTextForSave(std::string_view content, const MRTextSaveOptions &options) {
	if (options.binaryMode) return std::string(content);

	std::string output;
	MRTextSaveStreamState state;
	output.reserve(content.size() + 8);
	appendNormalizedTextSaveChunk(content, options, state, output);
	finalizeNormalizedTextSaveStream(options, state, output);
	return output;
}
