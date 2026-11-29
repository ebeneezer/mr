#define Uses_TButton
#define Uses_TDeskTop
#define Uses_TDialog
#define Uses_TDrawBuffer
#define Uses_TInputLine
#define Uses_TKeys
#define Uses_TProgram
#define Uses_TScreen
#define Uses_TScrollBar
#include <tvision/tv.h>

#include "MRUpdateInternal.hpp"

#include "MRCommandRouter.hpp"
#include "MRCommands.hpp"
#include "MRVersion.hpp"
#include "utils/MRFileIOUtils.hpp"
#include "../config/settings/MRSettingsRuntime.hpp"
#include "../ui/MRFileEditor/MRFileEditor.hpp"
#include "../ui/MRFrame.hpp"
#include "../ui/MRMessageLineController.hpp"

#include <openssl/crypto.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <limits>
#include <pthread.h>
#include <signal.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern TPoint shadowSize;

namespace mr {
namespace update_internal {

constexpr std::size_t kPasswordCapacity = 256;

class UpdateAuthorization final {
  public:
	enum class Mode : unsigned char {
		Root,
		ActiveSudo,
		PasswordSudo
	};

	explicit UpdateAuthorization(Mode value) noexcept : mode(value) {
	}

	~UpdateAuthorization() {
		clearPassword();
	}

	UpdateAuthorization(const UpdateAuthorization &) = delete;
	UpdateAuthorization &operator=(const UpdateAuthorization &) = delete;

	void storePassword(const char *value, std::size_t length) noexcept {
		clearPassword();
		passwordLength = std::min(length, password.size() - 1);
		if (value != nullptr && passwordLength != 0) std::memcpy(password.data(), value, passwordLength);
		password[passwordLength] = '\0';
	}

	void clearPassword() noexcept {
		OPENSSL_cleanse(password.data(), password.size());
		passwordLength = 0;
	}

	[[nodiscard]] bool passwordRequired() const noexcept {
		return mode == Mode::PasswordSudo;
	}

	[[nodiscard]] const char *passwordData() const noexcept {
		return password.data();
	}

	[[nodiscard]] std::size_t storedPasswordLength() const noexcept {
		return passwordLength;
	}

  private:
	Mode mode;
	std::array<char, kPasswordCapacity> password{};
	std::size_t passwordLength = 0;
};

namespace {

constexpr char kInstalledBinary[] = "/usr/local/bin/mr";
constexpr char kInstalledRealBinary[] = "/usr/local/bin/mr.real";
constexpr char kSudoExecutable[] = "/usr/bin/sudo";
constexpr char kProtocolMagic[] = "MRUPD01";
constexpr std::size_t kProcessDiagnosticLimit = 16 * 1024;

TFrame *initUpdateDialogFrame(TRect bounds) {
	return new MRFrame(bounds);
}

TRect centeredUpdateChangedBounds(const std::string &changedText) {
	constexpr int minimumWidth = 48;
	constexpr int minimumHeight = 10;
	const TRect desktop = TProgram::deskTop != nullptr ? TProgram::deskTop->getExtent() : TRect(0, 0, 80, 25);
	const int desktopWidth = std::max(1, desktop.b.x - desktop.a.x);
	const int desktopHeight = std::max(1, desktop.b.y - desktop.a.y);
	const int usableWidth = std::max(1, desktopWidth - std::max<short>(0, shadowSize.x));
	const int usableHeight = std::max(1, desktopHeight - std::max<short>(0, shadowSize.y));
	std::string line;
	int contentWidth = 1;
	int contentHeight = 1;

	for (const char ch : changedText) {
		if (ch == '\r') continue;
		if (ch == '\n') {
			contentWidth = std::max(contentWidth, strwidth(line.c_str()));
			line.clear();
			++contentHeight;
		} else
			line.push_back(ch);
	}
	contentWidth = std::max(contentWidth, strwidth(line.c_str()));
	const int width = std::clamp(contentWidth + 5, std::min(minimumWidth, usableWidth), usableWidth);
	const int height = std::clamp(contentHeight + 6, std::min(minimumHeight, usableHeight), usableHeight);
	const int x = desktop.a.x + (usableWidth - width) / 2;
	const int y = desktop.a.y + (usableHeight - height) / 2;

	return TRect(x, y, x + width, y + height);
}

class UpdatePasswordDialog final : public TDialog {
  public:
	UpdatePasswordDialog() : TWindowInit(initUpdateDialogFrame), TDialog(TRect(0, 0, 48, 7), "SUPERUSER PASSWORD") {
	}
};

class PasswordInputLine final : public TInputLine {
  public:
	PasswordInputLine(const TRect &bounds, int limit) noexcept : TInputLine(bounds, limit) {
	}

	~PasswordInputLine() {
		if (data != nullptr && maxLen >= 0) OPENSSL_cleanse(data, static_cast<std::size_t>(maxLen) + 1);
	}

	void draw() override {
		TDrawBuffer buffer;
		const TColorAttr color = getColor((state & sfFocused) != 0 ? 2 : 1);
		const int length = data != nullptr ? static_cast<int>(::strnlen(data, static_cast<std::size_t>(maxLen))) : 0;

		buffer.moveChar(0, ' ', color, size.x);
		if (size.x > 2) buffer.moveChar(1, '*', color, std::min(length, size.x - 2));
		writeLine(0, 0, size.x, size.y, buffer);
		setCursor(static_cast<short>(std::min(length + 1, std::max(1, size.x - 1))), 0);
	}

	void handleEvent(TEvent &event) override {
		if (event.what == evCommand && (event.message.command == cmCopy || event.message.command == cmCut)) {
			clearEvent(event);
			return;
		}
		TInputLine::handleEvent(event);
	}
};

class UpdateChangedEditor final : public MRFileEditor {
  public:
	UpdateChangedEditor(const TRect &bounds, TScrollBar *horizontal, TScrollBar *vertical, std::size_t ownerId)
	    : MRFileEditor(bounds, horizontal, vertical, nullptr, "", mr::coprocessor::ExecutionOwnerKind::Dialog, ownerId) {
	}

	TColorAttr mapColor(uchar index) override {
		if (owner != nullptr && index >= 1 && index <= 6) return owner->mapColor(index == 2 || index == 4 ? 20 : 6);
		return MRFileEditor::mapColor(index);
	}
};

class UpdateChangedDialog final : public TDialog {
  public:
	UpdateChangedDialog(const std::string &version, const std::string &changedText)
	    : TWindowInit(initUpdateDialogFrame), TDialog(centeredUpdateChangedBounds(changedText), ("UPDATE TO V" + version).c_str()) {
		constexpr short buttonWidth = 12;
		const short buttonLeft = std::max<short>(1, (size.x - buttonWidth) / 2);
		const short buttonTop = std::max<short>(5, size.y - 3);
		const short contentRight = std::max<short>(3, size.x - 2);
		const short contentBottom = std::max<short>(3, buttonTop - 1);
		const TRect contentBounds(2, 2, contentRight, contentBottom);

		flags = wfMove;
		horizontalScrollBar = new TScrollBar(TRect(contentBounds.a.x, contentBounds.b.y - 1, contentBounds.b.x, contentBounds.b.y));
		verticalScrollBar = new TScrollBar(TRect(contentBounds.b.x - 1, contentBounds.a.y, contentBounds.b.x, contentBounds.b.y));
		insert(horizontalScrollBar);
		insert(verticalScrollBar);
		changedEditor = new UpdateChangedEditor(contentBounds, horizontalScrollBar, verticalScrollBar, reinterpret_cast<std::size_t>(this));
		insert(changedEditor);
		changedEditor->setCommunicationViewerMode(true, false);
		changedEditor->setWordWrapSuppressed(true);
		changedEditor->setScrollBarsAlwaysVisible(true);
		static_cast<void>(changedEditor->replaceBufferText(changedText.c_str()));
		changedEditor->setReadOnly(true);
		layoutChangedText(contentBounds);
		insert(new TButton(TRect(buttonLeft, buttonTop, buttonLeft + buttonWidth, buttonTop + 2), "~R~estart", cmMrUpdateRestart, bfDefault));
	}

	void handleEvent(TEvent &event) override {
		if (event.what == evKeyDown && TKey(event.keyDown) == TKey(kbEsc)) {
			clearEvent(event);
			return;
		}
		if (event.what == evCommand && event.message.command == cmMrUpdateRestart) {
			endModal(cmMrUpdateRestart);
			clearEvent(event);
			return;
		}
		if (event.what == evCommand && (event.message.command == cmCancel || event.message.command == cmClose)) {
			clearEvent(event);
			return;
		}
		TDialog::handleEvent(event);
	}

  private:
	void layoutChangedText(const TRect &contentBounds) noexcept {
		const bool showWithoutRange = configuredScrollbarVisibility() == MRScrollbarVisibility::Always;
		bool reserveHorizontal = showWithoutRange;
		bool reserveVertical = showWithoutRange;

		if (!showWithoutRange) {
			changedEditor->changeBounds(contentBounds);
			changedEditor->updateMetrics();
			reserveHorizontal = horizontalScrollBar->maxVal > horizontalScrollBar->minVal;
			reserveVertical = verticalScrollBar->maxVal > verticalScrollBar->minVal;
		}
		for (int pass = 0; pass < 3; ++pass) {
			TRect editorBounds = contentBounds;
			TRect horizontalBounds;
			TRect verticalBounds;

			if (reserveVertical && editorBounds.b.x - editorBounds.a.x > 1) --editorBounds.b.x;
			if (reserveHorizontal && editorBounds.b.y - editorBounds.a.y > 1) --editorBounds.b.y;
			if (reserveHorizontal)
				horizontalBounds = TRect(contentBounds.a.x, editorBounds.b.y, editorBounds.b.x, contentBounds.b.y);
			else
				horizontalBounds = TRect(contentBounds.a.x, contentBounds.b.y, contentBounds.a.x, contentBounds.b.y);
			if (reserveVertical)
				verticalBounds = TRect(editorBounds.b.x, contentBounds.a.y, contentBounds.b.x, editorBounds.b.y);
			else
				verticalBounds = TRect(contentBounds.b.x, contentBounds.a.y, contentBounds.b.x, contentBounds.a.y);
			horizontalScrollBar->locate(horizontalBounds);
			verticalScrollBar->locate(verticalBounds);
			changedEditor->changeBounds(editorBounds);
			changedEditor->updateMetrics();
			if (showWithoutRange) break;
			const bool nextReserveHorizontal = horizontalScrollBar->maxVal > horizontalScrollBar->minVal;
			const bool nextReserveVertical = verticalScrollBar->maxVal > verticalScrollBar->minVal;

			if (nextReserveHorizontal == reserveHorizontal && nextReserveVertical == reserveVertical) break;
			reserveHorizontal = nextReserveHorizontal;
			reserveVertical = nextReserveVertical;
		}
		if (reserveHorizontal) horizontalScrollBar->show();
		else
			horizontalScrollBar->hide();
		if (reserveVertical) verticalScrollBar->show();
		else
			verticalScrollBar->hide();
	}

	MRFileEditor *changedEditor = nullptr;
	TScrollBar *horizontalScrollBar = nullptr;
	TScrollBar *verticalScrollBar = nullptr;
};

void secureClear(void *buffer, std::size_t size) noexcept {
	if (buffer != nullptr && size != 0) OPENSSL_cleanse(buffer, size);
}

bool writeAll(int fd, const void *buffer, std::size_t length) {
	const unsigned char *bytes = static_cast<const unsigned char *>(buffer);
	while (length != 0) {
		const ssize_t written = ::write(fd, bytes, length);
		if (written < 0 && errno == EINTR) continue;
		if (written <= 0) return false;
		bytes += written;
		length -= static_cast<std::size_t>(written);
	}
	return true;
}

bool blockSigpipe(sigset_t &previousMask, bool &alreadyPending) {
	sigset_t blocked;
	sigset_t pending;

	sigemptyset(&blocked);
	sigaddset(&blocked, SIGPIPE);
	alreadyPending = sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE) == 1;
	return pthread_sigmask(SIG_BLOCK, &blocked, &previousMask) == 0;
}

void restoreSigpipe(const sigset_t &previousMask, bool alreadyPending) {
	sigset_t pending;
	sigset_t blocked;

	if (!alreadyPending && sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE) == 1) {
		int received = 0;
		sigemptyset(&blocked);
		sigaddset(&blocked, SIGPIPE);
		static_cast<void>(sigwait(&blocked, &received));
	}
	static_cast<void>(pthread_sigmask(SIG_SETMASK, &previousMask, nullptr));
}

bool readAll(int fd, void *buffer, std::size_t length) {
	unsigned char *bytes = static_cast<unsigned char *>(buffer);
	while (length != 0) {
		const ssize_t received = ::read(fd, bytes, length);
		if (received < 0 && errno == EINTR) continue;
		if (received <= 0) return false;
		bytes += received;
		length -= static_cast<std::size_t>(received);
	}
	return true;
}

void encodeUint64(std::uint64_t value, unsigned char output[8]) {
	for (unsigned index = 0; index < 8; ++index) output[index] = static_cast<unsigned char>((value >> (index * 8)) & 0xffu);
}

std::uint64_t decodeUint64(const unsigned char input[8]) {
	std::uint64_t value = 0;
	for (unsigned index = 0; index < 8; ++index) value |= static_cast<std::uint64_t>(input[index]) << (index * 8);
	return value;
}

bool waitForSuccessfulExit(pid_t child) {
	int status = 0;
	while (::waitpid(child, &status, 0) < 0)
		if (errno != EINTR) return false;
	return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

void redirectToNull(int fd) {
	const int nullFd = ::open("/dev/null", fd == STDIN_FILENO ? O_RDONLY : O_WRONLY);
	if (nullFd >= 0) {
		::dup2(nullFd, fd);
		::close(nullFd);
	}
}

bool validateSudoWithoutPassword() {
	const pid_t child = ::fork();
	if (child < 0) return false;
	if (child == 0) {
		redirectToNull(STDIN_FILENO);
		redirectToNull(STDOUT_FILENO);
		redirectToNull(STDERR_FILENO);
		char *const args[] = {const_cast<char *>(kSudoExecutable), const_cast<char *>("-n"), const_cast<char *>("-v"), nullptr};
		::execv(kSudoExecutable, args);
		::_exit(127);
	}
	return waitForSuccessfulExit(child);
}

bool promptSudoPassword(char password[kPasswordCapacity], std::size_t &passwordLength) {
	passwordLength = 0;
	if (TProgram::deskTop == nullptr) return false;
	TDialog *dialog = new UpdatePasswordDialog();
	if (dialog == nullptr) return false;
	dialog->options |= ofCentered;
	dialog->flags = wfMove;
	PasswordInputLine *field = new PasswordInputLine(TRect(2, 2, 46, 3), static_cast<int>(kPasswordCapacity - 1));
	dialog->insert(field);
	dialog->insert(new TButton(TRect(18, 4, 30, 6), "~U~pdate", cmOK, bfDefault));
	field->select();
	const ushort command = TProgram::deskTop->execView(dialog);
	if (command == cmOK && field->data != nullptr) {
		passwordLength = ::strnlen(field->data, kPasswordCapacity - 1);
		if (passwordLength != 0) std::memcpy(password, field->data, passwordLength);
		password[passwordLength] = '\0';
	}
	TObject::destroy(dialog);
	TScreen::flushScreen();
	return command == cmOK && passwordLength != 0;
}

bool writeProtocol(int fd, const UpdatePackagePayload &package) {
	unsigned char length[8]{};

	if (!writeAll(fd, kProtocolMagic, sizeof(kProtocolMagic) - 1)) return false;
	encodeUint64(package.manifestBytes.size(), length);
	if (!writeAll(fd, length, sizeof(length))) return false;
	encodeUint64(package.signature.size(), length);
	if (!writeAll(fd, length, sizeof(length))) return false;
	for (const std::vector<unsigned char> &file : package.files) {
		encodeUint64(file.size(), length);
		if (!writeAll(fd, length, sizeof(length))) return false;
	}
	if (!writeAll(fd, package.manifestBytes.data(), package.manifestBytes.size())) return false;
	if (!writeAll(fd, package.signature.data(), package.signature.size())) return false;
	for (const std::vector<unsigned char> &file : package.files)
		if (!writeAll(fd, file.data(), file.size())) return false;
	return true;
}

bool writeProtocolFile(const UpdatePackagePayload &package, std::string &protocolPath, std::string &error) {
	std::array<char, 64> path{};
	std::strcpy(path.data(), "/tmp/mr-update-protocol-XXXXXX");
	const int fd = ::mkstemp(path.data());
	if (fd < 0) {
		error = "Unable to create the private update protocol file.";
		return false;
	}
	const bool written = ::fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && ::fchmod(fd, 0600) == 0 && writeProtocol(fd, package) && ::fsync(fd) == 0;
	::close(fd);
	if (!written) {
		::unlink(path.data());
		error = "Unable to write the private update protocol file.";
		return false;
	}
	protocolPath = path.data();
	return true;
}

bool installedBinaryIsTrusted(const char *path) {
	struct stat status {};

	if (::lstat(path, &status) != 0) return false;
	return S_ISREG(status.st_mode) && status.st_uid == 0 && (status.st_mode & 0022) == 0;
}

bool currentExecutableIsSystemBinary(bool &wrappedInstallation) {
	std::array<char, 4096> path{};
	const ssize_t count = ::readlink("/proc/self/exe", path.data(), path.size() - 1);

	if (count <= 0 || static_cast<std::size_t>(count) >= path.size()) return false;
	path[static_cast<std::size_t>(count)] = '\0';
	if (std::strcmp(path.data(), kInstalledRealBinary) == 0 && installedBinaryIsTrusted(kInstalledRealBinary) && installedBinaryIsTrusted(kInstalledBinary)) {
		wrappedInstallation = true;
		return true;
	}
	wrappedInstallation = false;
	return std::strcmp(path.data(), kInstalledBinary) == 0 && installedBinaryIsTrusted(kInstalledBinary);
}

bool applyPackageThroughSudo(const UpdatePackagePayload &package, const std::shared_ptr<UpdateAuthorization> &authorization, std::string &diagnostic, std::string &error) {
	int passwordPipe[2] = {-1, -1};
	int processOutputPipe[2] = {-1, -1};
	std::string protocolPath;
	if (authorization == nullptr) {
		error = "Missing update authorization.";
		return false;
	}
	if (!installedBinaryIsTrusted(kInstalledBinary)) {
		error = "Unable to find a trusted update helper at /usr/local/bin/mr. Owner must be root:root.";
		return false;
	}
	const int installedFd = ::open(kInstalledBinary, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	char installedMagic[4]{};
	const ssize_t magicSize = installedFd >= 0 ? ::pread(installedFd, installedMagic, sizeof(installedMagic), 0) : -1;
	if (installedFd >= 0) ::close(installedFd);
	const char *updateHelper = nullptr;
	if (magicSize == static_cast<ssize_t>(sizeof(installedMagic))) {
		if (std::memcmp(installedMagic, "\177ELF", sizeof(installedMagic)) == 0) updateHelper = kInstalledBinary;
		else if (installedMagic[0] == '#' && installedMagic[1] == '!' && installedBinaryIsTrusted(kInstalledRealBinary)) updateHelper = kInstalledRealBinary;
	}
	if (updateHelper == nullptr) {
		error = "Unable to identify a trusted mr update helper.";
		return false;
	}
	if (!writeProtocolFile(package, protocolPath, error)) return false;
	if (createCloseOnExecPipe(passwordPipe) != 0 || createCloseOnExecPipe(processOutputPipe) != 0) {
		if (passwordPipe[0] >= 0) {
			::close(passwordPipe[0]);
			::close(passwordPipe[1]);
		}
		::unlink(protocolPath.c_str());
		error = "Unable to create the update channel.";
		return false;
	}
	const pid_t child = ::fork();
	if (child < 0) {
		::close(passwordPipe[0]);
		::close(passwordPipe[1]);
		::close(processOutputPipe[0]);
		::close(processOutputPipe[1]);
		::unlink(protocolPath.c_str());
		error = "Unable to start the privileged update process.";
		return false;
	}
	if (child == 0) {
		if (authorization->passwordRequired() && ::setsid() < 0) ::_exit(127);
		::close(passwordPipe[1]);
		::close(processOutputPipe[0]);
		::dup2(passwordPipe[0], STDIN_FILENO);
		::dup2(processOutputPipe[1], STDERR_FILENO);
		::dup2(processOutputPipe[1], STDOUT_FILENO);
		::close(passwordPipe[0]);
		::close(processOutputPipe[1]);
		if (::geteuid() == 0) {
			char *const args[] = {const_cast<char *>(updateHelper), const_cast<char *>(kInternalApplyOption), const_cast<char *>(protocolPath.c_str()), nullptr};
			::execv(updateHelper, args);
		} else if (authorization->passwordRequired()) {
			char *const args[] = {const_cast<char *>(kSudoExecutable), const_cast<char *>("-S"), const_cast<char *>("-p"), const_cast<char *>(""), const_cast<char *>(updateHelper), const_cast<char *>(kInternalApplyOption), const_cast<char *>(protocolPath.c_str()), nullptr};
			::execv(kSudoExecutable, args);
		} else {
			char *const args[] = {const_cast<char *>(kSudoExecutable), const_cast<char *>("-n"), const_cast<char *>("-p"), const_cast<char *>(""), const_cast<char *>(updateHelper), const_cast<char *>(kInternalApplyOption), const_cast<char *>(protocolPath.c_str()), nullptr};
			::execv(kSudoExecutable, args);
		}
		::_exit(127);
	}
	::close(passwordPipe[0]);
	::close(processOutputPipe[1]);
	sigset_t previousMask;
	bool alreadyPending = false;
	const bool signalBlocked = blockSigpipe(previousMask, alreadyPending);
	const bool sent = !authorization->passwordRequired() || (signalBlocked && writeAll(passwordPipe[1], authorization->passwordData(), authorization->storedPasswordLength()) && writeAll(passwordPipe[1], "\n", 1));
	authorization->clearPassword();
	if (signalBlocked) restoreSigpipe(previousMask, alreadyPending);
	::close(passwordPipe[1]);
	std::array<char, 2048> processOutput{};
	diagnostic.clear();
	while (true) {
		const ssize_t count = ::read(processOutputPipe[0], processOutput.data(), processOutput.size());
		if (count < 0 && errno == EINTR) continue;
		if (count <= 0) break;
		const std::size_t available = kProcessDiagnosticLimit - diagnostic.size();
		if (available != 0) diagnostic.append(processOutput.data(), std::min(available, static_cast<std::size_t>(count)));
	}
	::close(processOutputPipe[0]);
	while (!diagnostic.empty() && (diagnostic.back() == '\n' || diagnostic.back() == '\r')) diagnostic.pop_back();
	const bool exited = waitForSuccessfulExit(child);
	::unlink(protocolPath.c_str());
	if (!sent || !exited) {
		error = !diagnostic.empty() ? diagnostic : "Privileged update installation failed.";
		while (!error.empty() && (error.back() == '\n' || error.back() == '\r')) error.pop_back();
		if ((authorization->passwordRequired() && error.find("mr:") == std::string::npos) || error.rfind("sudo:", 0) == 0) error = "sudo authorization failed during update installation.";
		return false;
	}
	return true;
}

bool atomicWriteUserMacro(const std::filesystem::path &target, const std::vector<unsigned char> &data, std::string &error) {
	std::error_code ec;
	std::filesystem::create_directories(target.parent_path(), ec);
	if (ec) {
		error = "Unable to create the user macro directory.";
		return false;
	}
	if (std::filesystem::exists(target, ec)) return !ec;
	const std::filesystem::path temporary = target.string() + ".mr-update-" + std::to_string(static_cast<long long>(::getpid()));
	const int fd = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0644);
	if (fd < 0) {
		error = "Unable to create a user macro update file.";
		return false;
	}
	const bool written = writeAll(fd, data.data(), data.size()) && ::fsync(fd) == 0;
	::close(fd);
	if (!written || ::rename(temporary.c_str(), target.c_str()) != 0) {
		::unlink(temporary.c_str());
		error = "Unable to install a user macro update file.";
		return false;
	}
	return true;
}

std::string installUserMacros(const std::vector<UpdateMacroFile> &macros) {
	const char *xdg = std::getenv("XDG_CONFIG_HOME");
	const char *home = std::getenv("HOME");
	std::filesystem::path base;
	std::string error;

	if (xdg != nullptr && xdg[0] == '/') base = std::filesystem::path(xdg) / "mr/macros";
	else if (home != nullptr && home[0] == '/')
		base = std::filesystem::path(home) / ".config/mr/macros";
	else
		return "System files were updated, but the user macro directory could not be resolved.";
	for (const UpdateMacroFile &macro : macros)
		if (!atomicWriteUserMacro(base / macro.relativePath, macro.data, error)) return "System files were updated, but " + error;
	return std::string();
}

bool readProtocolVector(int fd, std::uint64_t length, std::size_t limit, std::vector<unsigned char> &bytes) {
	if (length == 0 || length > limit) return false;
	bytes.resize(static_cast<std::size_t>(length));
	return readAll(fd, bytes.data(), bytes.size());
}

bool readUpdateProtocol(int fd, UpdatePackagePayload &package, std::string &error) {
	char magic[sizeof(kProtocolMagic) - 1]{};
	std::array<std::uint64_t, 2 + kUpdateFileCount> lengths{};
	unsigned char encoded[8]{};
	if (!readAll(fd, magic, sizeof(magic)) || std::memcmp(magic, kProtocolMagic, sizeof(magic)) != 0) {
		error = "Invalid update protocol header.";
		return false;
	}
	for (std::uint64_t &length : lengths) {
		if (!readAll(fd, encoded, sizeof(encoded))) {
			error = "Incomplete update protocol header.";
			return false;
		}
		length = decodeUint64(encoded);
	}
	if (!readProtocolVector(fd, lengths[0], kManifestLimit, package.manifestBytes) || !readProtocolVector(fd, lengths[1], kSignatureLimit, package.signature)) {
		error = "Invalid update protocol metadata.";
		return false;
	}
	for (std::size_t index = 0; index < package.files.size(); ++index)
		if (!readProtocolVector(fd, lengths[index + 2], kUpdateTargets[index].sizeLimit, package.files[index])) {
			error = "Invalid update protocol file.";
			return false;
		}
	char trailing = 0;
	ssize_t trailingCount = 0;
	do {
		trailingCount = ::read(fd, &trailing, 1);
	} while (trailingCount < 0 && errno == EINTR);
	if (trailingCount != 0) {
		error = "Unexpected trailing update protocol data.";
		return false;
	}
	return true;
}

bool splitDirectoryPath(int rootFd, const char *path, int &directoryFd, std::string &error) {
	directoryFd = ::dup(rootFd);
	if (directoryFd < 0) return false;
	std::string_view remaining(path != nullptr ? path : "");
	while (!remaining.empty()) {
		const std::size_t slash = remaining.find('/');
		const std::string component(remaining.substr(0, slash));
		if (component.empty() || component == "." || component == "..") {
			error = "Invalid hardcoded update directory.";
			::close(directoryFd);
			return false;
		}
		if (::mkdirat(directoryFd, component.c_str(), 0755) != 0 && errno != EEXIST) {
			error = "Unable to create update directory.";
			::close(directoryFd);
			return false;
		}
		const int nextFd = ::openat(directoryFd, component.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		::close(directoryFd);
		if (nextFd < 0) {
			error = "Unsafe update directory path.";
			return false;
		}
		struct stat status {};
		if (::fstat(nextFd, &status) != 0 || status.st_uid != 0 || (status.st_mode & 0022) != 0) {
			error = "Update directory is not exclusively controlled by root.";
			::close(nextFd);
			return false;
		}
		directoryFd = nextFd;
		remaining = slash == std::string_view::npos ? std::string_view() : remaining.substr(slash + 1);
	}
	return true;
}

struct StagedTarget {
	int directoryFd = -1;
	std::string temporaryName;
};

void cleanupStaged(std::array<StagedTarget, kUpdateFileCount> &staged) {
	for (StagedTarget &target : staged) {
		if (target.directoryFd >= 0 && !target.temporaryName.empty()) ::unlinkat(target.directoryFd, target.temporaryName.c_str(), 0);
		if (target.directoryFd >= 0) ::close(target.directoryFd);
		target.directoryFd = -1;
	}
}

bool stageTargetFile(int rootFd, std::size_t index, const std::vector<unsigned char> &data, StagedTarget &staged, std::string &error) {
	const UpdateTarget &target = kUpdateTargets[index];
	int firstFd = -1;
	int secondFd = -1;
	if (!splitDirectoryPath(rootFd, target.directoryA, firstFd, error)) return false;
	if (!splitDirectoryPath(firstFd, target.directoryB, secondFd, error)) {
		::close(firstFd);
		return false;
	}
	::close(firstFd);
	if (!splitDirectoryPath(secondFd, target.directoryC, staged.directoryFd, error)) {
		::close(secondFd);
		return false;
	}
	::close(secondFd);
	staged.temporaryName = ".mr-update-" + std::to_string(static_cast<long long>(::getpid())) + "-" + std::to_string(index);
	const int fileFd = ::openat(staged.directoryFd, staged.temporaryName.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fileFd < 0) {
		error = "Unable to stage update file.";
		return false;
	}
	const bool written = writeAll(fileFd, data.data(), data.size()) && ::fchmod(fileFd, target.mode) == 0 && ::fchown(fileFd, 0, 0) == 0 && ::fsync(fileFd) == 0;
	::close(fileFd);
	if (!written) {
		error = "Unable to write staged update file.";
		return false;
	}
	return true;
}

bool installStagedTargets(std::array<StagedTarget, kUpdateFileCount> &staged, bool wrappedInstallation, std::string &error) {
	const std::array<std::size_t, kUpdateFileCount> order = {1, 2, 3, 4, 5, 0};
	for (const std::size_t index : order) {
		StagedTarget &target = staged[index];
		const char *fileName = index == 0 && wrappedInstallation ? "mr.real" : kUpdateTargets[index].fileName;
		if (::renameat(target.directoryFd, target.temporaryName.c_str(), target.directoryFd, fileName) != 0 || ::fsync(target.directoryFd) != 0) {
			error = "Unable to atomically install update file.";
			return false;
		}
		target.temporaryName.clear();
	}
	return true;
}

} // namespace

const std::array<UpdateTarget, kUpdateFileCount> kUpdateTargets = {{
	{"bin/mr", "bin_mr_sha256", "usr", "local", "bin", "mr", 0755, 256 * 1024 * 1024},
	{"bin/mr.hlp", "help_sha256", "usr", "local", "bin", "mr.hlp", 0644, 64 * 1024 * 1024},
	{"share/doc/mr/mr-users-manual.pdf", "users_manual_sha256", "usr", "local/share", "doc/mr", "mr-users-manual.pdf", 0644, 256 * 1024 * 1024},
	{"share/doc/mr/mr-macro-reference.pdf", "macro_reference_sha256", "usr", "local/share", "doc/mr", "mr-macro-reference.pdf", 0644, 256 * 1024 * 1024},
	{"share/doc/mr/mr-technical-manual.pdf", "technical_manual_sha256", "usr", "local/share", "doc/mr", "mr-technical-manual.pdf", 0644, 256 * 1024 * 1024},
	{"share/licenses/mr/TVISION-COPYRIGHT", "license_sha256", "usr", "local/share", "licenses/mr", "TVISION-COPYRIGHT", 0644, 4 * 1024 * 1024},
}};

std::shared_ptr<UpdateAuthorization> ensureUpdatePrivileges() {
	char password[kPasswordCapacity]{};
	std::size_t passwordLength = 0;

	if (::geteuid() == 0) return std::make_shared<UpdateAuthorization>(UpdateAuthorization::Mode::Root);
	if (::access(kSudoExecutable, X_OK) != 0) {
		mr::messageline::postAutoTimed(mr::messageline::Owner::ApplicationUpdate, "sudo is required for the system update.", mr::messageline::Kind::Error, mr::messageline::kPriorityHigh);
		return nullptr;
	}
	if (validateSudoWithoutPassword()) return std::make_shared<UpdateAuthorization>(UpdateAuthorization::Mode::ActiveSudo);
	std::shared_ptr<UpdateAuthorization> authorization = std::make_shared<UpdateAuthorization>(UpdateAuthorization::Mode::PasswordSudo);
	if (!promptSudoPassword(password, passwordLength)) {
		secureClear(password, sizeof(password));
		mr::messageline::postAutoTimed(mr::messageline::Owner::ApplicationUpdate, "Update cancelled.", mr::messageline::Kind::Warning, mr::messageline::kPriorityHigh);
		return nullptr;
	}
	authorization->storePassword(password, passwordLength);
	secureClear(password, sizeof(password));
	return authorization;
}

mr::coprocessor::Result applyUpdatePackage(const mr::coprocessor::TaskInfo &task, std::shared_ptr<const UpdatePackagePayload> package, std::shared_ptr<UpdateAuthorization> authorization) {
	mr::coprocessor::Result result;
	std::string diagnostic;
	std::string error;
	if (task.cancelRequested()) {
		result.status = mr::coprocessor::TaskStatus::Cancelled;
		return result;
	}
	if (package == nullptr || !applyPackageThroughSudo(*package, authorization, diagnostic, error)) {
		result.status = mr::coprocessor::TaskStatus::Failed;
		result.error = error.empty() ? "Unable to install update." : error;
		result.payload = std::make_shared<UpdateInstallPayload>("", "", "", std::move(diagnostic));
		return result;
	}
	const std::string macroWarning = installUserMacros(package->macros);
	result.status = mr::coprocessor::TaskStatus::Completed;
	result.payload = std::make_shared<UpdateInstallPayload>(package->manifest.version, package->manifest.changedText, macroWarning, std::move(diagnostic));
	return result;
}

bool showChangedAndRestart(const UpdateInstallPayload &payload) {
	if (TProgram::deskTop == nullptr) return false;
	UpdateChangedDialog *dialog = new UpdateChangedDialog(payload.version, payload.changedText);
	if (dialog == nullptr) return false;
	const ushort result = TProgram::deskTop->execView(dialog);
	TObject::destroy(dialog);
	if (result != cmMrUpdateRestart) return false;
	return requestMRRestartWithDirtyGating();
}

bool runInternalUpdateApply(const char *protocolPath, std::string &error) {
	UpdatePackagePayload package;
	std::array<StagedTarget, kUpdateFileCount> staged;
	int protocolFd = -1;
	bool wrappedInstallation = false;
	if (::geteuid() != 0) {
		error = "Internal update mode requires root privileges.";
		return false;
	}
	if (!currentExecutableIsSystemBinary(wrappedInstallation)) {
		error = "Internal update mode must run from a trusted mr installation.";
		return false;
	}
	if (protocolPath == nullptr || protocolPath[0] != '/') {
		error = "Internal update protocol path must be absolute.";
		return false;
	}
	protocolFd = ::open(protocolPath, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (protocolFd < 0) {
		error = "Unable to open the private update protocol file.";
		return false;
	}
	struct stat protocolStatus {};
	bool protocolOwnerAccepted = false;
	if (::fstat(protocolFd, &protocolStatus) == 0 && S_ISREG(protocolStatus.st_mode) && protocolStatus.st_nlink == 1 && (protocolStatus.st_mode & 0077) == 0) {
		protocolOwnerAccepted = protocolStatus.st_uid == 0;
		const char *sudoUidText = std::getenv("SUDO_UID");
		if (!protocolOwnerAccepted && sudoUidText != nullptr && *sudoUidText != '\0') {
			char *end = nullptr;
			errno = 0;
			const unsigned long long sudoUid = std::strtoull(sudoUidText, &end, 10);
			protocolOwnerAccepted = errno == 0 && end != sudoUidText && *end == '\0' && sudoUid <= std::numeric_limits<uid_t>::max() && protocolStatus.st_uid == static_cast<uid_t>(sudoUid);
		}
	}
	if (!protocolOwnerAccepted) {
		::close(protocolFd);
		error = "Unsafe private update protocol file.";
		return false;
	}
	const bool protocolRead = readUpdateProtocol(protocolFd, package, error);
	::close(protocolFd);
	if (!protocolRead || !verifyManifestSignature(package.manifestBytes, package.signature, error) || !parseManifest(package.manifestBytes, package.manifest, error)) return false;
	if (versionIsNewer(mrDisplayVersion(), package.manifest.version)) {
		error = "The signed update is older than the installed version.";
		return false;
	}
	for (std::size_t index = 0; index < package.files.size(); ++index)
		if (sha256Hex(package.files[index]) != package.manifest.fileHashes[index]) {
			error = "Privileged update file verification failed.";
			return false;
		}
	const int rootFd = ::open("/", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (rootFd < 0) {
		error = "Unable to open the installation root.";
		return false;
	}
	bool success = true;
	for (std::size_t index = 0; index < package.files.size(); ++index)
		if (!stageTargetFile(rootFd, index, package.files[index], staged[index], error)) {
			success = false;
			break;
		}
	::close(rootFd);
	if (success) success = installStagedTargets(staged, wrappedInstallation, error);
	cleanupStaged(staged);
	return success;
}

} // namespace update_internal
} // namespace mr
