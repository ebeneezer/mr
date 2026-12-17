# Makefile for the main editor (mr) with integrated RAM compilation (Debug mode)
# Minimal, conservative fix:
# - keep the original flat MR build
# - build TVision in ./tvision/build
# - link explicitly against ./tvision/build/libtvision.a
# - no variant/object-dir refactor

PKG_CONFIG ?= pkg-config
CXX = clang++
CC = clang
CMAKE ?= cmake
GIT ?= git
PATCH ?= patch
USE_CCACHE ?= auto
CCACHE ?= ccache
CCACHE_AVAILABLE := $(shell command -v $(CCACHE) 2>/dev/null)
ifeq ($(USE_CCACHE),auto)
export MR_USE_CCACHE := $(if $(CCACHE_AVAILABLE),1,0)
else ifeq ($(USE_CCACHE),1)
export MR_USE_CCACHE := 1
else ifeq ($(USE_CCACHE),yes)
export MR_USE_CCACHE := 1
else
export MR_USE_CCACHE := 0
endif
export MR_CCACHE := $(CCACHE)
NPROC ?= $(shell getconf _NPROCESSORS_ONLN 2>/dev/null || echo 1)
MAKEFLAGS += -j$(NPROC)
CLANG_TIDY ?= clang-tidy
BEAR ?= bear
LINT_FILE ?= mrmac/MRVM.cpp
BOLT_WORKFLOW ?= ./mr-bolt-workflow.sh
BOLT_BUILD_DIR ?= build/bolt
BOLT_CXX ?= clang++
BOLT_RUN_ARGS ?=
LLVM_BOLT ?= llvm-bolt
PERF2BOLT ?= perf2bolt
MERGE_FDATA ?= merge-fdata
PERF ?= perf
STRIP ?= strip
BSDTAR ?= bsdtar
INSTALL ?= install
SHA256SUM ?= sha256sum
READELF ?= readelf
MR_BUILD_EPOCH := $(shell date +%s)
TMP_BASE_DIR ?= $(if $(TMPDIR),$(TMPDIR),/tmp)
TMP_COMPILER_LAUNCHER := $(abspath ./mr-compiler-temp.sh)
TMP_RUN = $(TMP_COMPILER_LAUNCHER)
MR_HOST_OS := $(shell uname -s)

TVISION_SOURCE_DIR = ./tvision
TVISION_PATCH_DIR ?= ./patches
TVISION_PATCHES := $(sort $(wildcard $(TVISION_PATCH_DIR)/*.patch))
TVISION_LOCAL_PATCH_STAMP ?= $(TVISION_SOURCE_DIR)/.mr-patches-applied
TVISION_UPSTREAM_URL ?= https://github.com/magiblot/tvision.git
TVISION_UPSTREAM_REF ?= master
TVISION_ACTIVE_SOURCE_DIR := $(TVISION_SOURCE_DIR)
ifeq ($(MR_HOST_OS),Darwin)
MACOSX_DEPLOYMENT_TARGET ?= 15.0
MR_PLATFORM_FLAGS = -arch arm64 -mmacosx-version-min=$(MACOSX_DEPLOYMENT_TARGET)
TVISION_PLATFORM_FLAGS = -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$(MACOSX_DEPLOYMENT_TARGET)
PCRE2_CFLAGS := $(shell $(PKG_CONFIG) --cflags libpcre2-8 2>/dev/null)
PCRE2_LIB ?= $(shell $(PKG_CONFIG) --libs libpcre2-8 2>/dev/null)
else
PCRE2_LIB ?= $(shell if [ -e /usr/lib/libpcre2-8.so ]; then echo /usr/lib/libpcre2-8.so; else echo /usr/lib/x86_64-linux-gnu/libpcre2-8.so; fi)
PCRE2_HEADER ?= /usr/include/pcre2.h
MR_BUILD_FAILURE_SIGNAL = || { paplay --volume=25000 /usr/share/sounds/ocean/stereo/battery-caution.oga; exit 1; }
endif

PDF_EXPORT_CFLAGS := $(shell $(PKG_CONFIG) --cflags pangocairo cairo 2>/dev/null)
PDF_EXPORT_LIBS := $(shell $(PKG_CONFIG) --libs pangocairo cairo 2>/dev/null)
UPDATE_CFLAGS := $(shell $(PKG_CONFIG) --cflags libcurl libarchive openssl 2>/dev/null)
UPDATE_LIBS := $(shell $(PKG_CONFIG) --libs libcurl libarchive openssl 2>/dev/null)

# Include paths
INCLUDES = -I$(TVISION_ACTIVE_SOURCE_DIR)/include -I./mrmac -I./piecetable -I./ui -I./coprocessor -I./diff -I./app -I./app/commands -I./dialogs -I./config -I./keymap $(PDF_EXPORT_CFLAGS) $(UPDATE_CFLAGS) $(PCRE2_CFLAGS)

# Language/runtime configuration.
CXXSTD ?= gnu++20
PTHREAD_FLAGS ?= -pthread
ARCH_FLAGS ?=
ARCH_LDFLAGS ?=
MR_LINK_START_FILES ?=
MR_LINK_END_FILES ?=

# Optimized normal-build flags
CXXFLAGS = -Wall -O3 $(ARCH_FLAGS) $(MR_PLATFORM_FLAGS) -std=$(CXXSTD) $(PTHREAD_FLAGS) $(INCLUDES)
CFLAGS = -Wall -O3 $(ARCH_FLAGS) $(MR_PLATFORM_FLAGS) $(INCLUDES)

TVISION_BUILD_DIR ?= $(TVISION_SOURCE_DIR)/build
TVISION_LIB = $(TVISION_BUILD_DIR)/libtvision.a
TVISION_TOOLCHAIN_STAMP = $(TVISION_BUILD_DIR)/.mr-toolchain
TVISION_C_COMPILER := $(shell command -v $(CC) 2>/dev/null || echo $(CC))
TVISION_CXX_COMPILER := $(shell command -v $(CXX) 2>/dev/null || echo $(CXX))
TVISION_TOOLCHAIN_SIGNATURE := $(TVISION_C_COMPILER)|$(TVISION_CXX_COMPILER)|$(TMP_COMPILER_LAUNCHER)|$(ARCH_FLAGS)$(TVISION_PLATFORM_FLAGS)
TVISION_CMAKE_FLAGS = \
	-DCMAKE_BUILD_TYPE=Debug \
	-DCMAKE_C_FLAGS_DEBUG="-g -O3 $(ARCH_FLAGS)" \
	-DCMAKE_CXX_FLAGS_DEBUG="-g -O3 $(ARCH_FLAGS)" \
	-DCMAKE_C_COMPILER=$(TVISION_C_COMPILER) \
	-DCMAKE_CXX_COMPILER=$(TVISION_CXX_COMPILER) \
	-DCMAKE_C_COMPILER_LAUNCHER=$(TMP_COMPILER_LAUNCHER) \
	-DCMAKE_CXX_COMPILER_LAUNCHER=$(TMP_COMPILER_LAUNCHER) \
	-DCMAKE_CXX_STANDARD=20 \
	-DCMAKE_CXX_STANDARD_REQUIRED=ON \
	-DCMAKE_CXX_EXTENSIONS=ON \
	-DTV_BUILD_EXAMPLES=ON \
	-DTV_BUILD_TESTS=OFF \
	-DTV_BUILD_AVSCOLOR=OFF \
	-DTV_OPTIMIZE_BUILD=OFF \
	$(TVISION_PLATFORM_FLAGS)

# Linker paths and libraries
ifeq ($(MR_HOST_OS),Darwin)
NCURSESW_LIB ?= -lncurses
LDFLAGS = $(PTHREAD_FLAGS) $(TVISION_LIB) $(PCRE2_LIB) $(NCURSESW_LIB) $(PDF_EXPORT_LIBS) $(UPDATE_LIBS) $(MR_PLATFORM_FLAGS) $(ARCH_LDFLAGS)
else
NCURSESW_LIB ?= $(shell if [ -e /lib/x86_64-linux-gnu/libncursesw.so.6 ]; then echo -l:libncursesw.so.6; else echo -lncursesw; fi)
GPM_LIB ?= $(shell if [ -e /lib/x86_64-linux-gnu/libgpm.so.2 ]; then echo -l:libgpm.so.2; else echo -lgpm; fi)
TINFO_LIB ?= $(shell if [ -e /lib/x86_64-linux-gnu/libtinfo.so.6 ]; then echo -l:libtinfo.so.6; else echo -ltinfo; fi)
LDFLAGS = $(PTHREAD_FLAGS) $(TVISION_LIB) $(PCRE2_LIB) $(NCURSESW_LIB) $(GPM_LIB) $(TINFO_LIB) $(PDF_EXPORT_LIBS) $(UPDATE_LIBS) -ldl -Wl,--strip-debug $(ARCH_LDFLAGS)
endif

TARGET = mr
MRFOLDTRAINER_TARGET = trainers/foldtrainer/mrfoldtrainer
MRFOLDTRAINER_SOURCE = trainers/foldtrainer/mrfoldtrainer.cpp
MRFOLDTRAINER_OBJECT = trainers/foldtrainer/mrfoldtrainer.o
MRINDENTTRAINER_TARGET = trainers/indenttrainer/mrindenttrainer
MRINDENTTRAINER_SOURCE = trainers/indenttrainer/mrindenttrainer.cpp
MRINDENTTRAINER_OBJECT = trainers/indenttrainer/mrindenttrainer.o
MROUTLINETRAINER_TARGET = trainers/outlinetrainer/mroutlinetrainer
MROUTLINETRAINER_SOURCE = trainers/outlinetrainer/mroutlinetrainer.cpp
MROUTLINETRAINER_OBJECT = trainers/outlinetrainer/mroutlinetrainer.o
STAGE_PROFILE_PROBE_TARGET = regression/mr_stage_profile_probe
STAGE_PROFILE_PROBE_SOURCE = regression/mr_stage_profile_probe.cpp
STAGE_PROFILE_PROBE_OBJECT = regression/mr_stage_profile_probe.o
BASIC_LANGUAGE_PROBE_TARGET = regression/mr_basic_language_probe
BASIC_LANGUAGE_PROBE_SOURCE = regression/MRBasicLanguageProbe.cpp
BASIC_LANGUAGE_PROBE_OBJECT = regression/MRBasicLanguageProbe.o
PHASE1_REPRO_PROBE_TARGET = misc/mr_phase1_repro_probe
PHASE1_REPRO_PROBE_SOURCE = misc/mr_phase1_repro_probe.cpp
PHASE1_REPRO_PROBE_OBJECT = misc/mr_phase1_repro_probe.o
MR_WORKSPACE_SERVICE_CONTEXT_PROBE_TARGET = regression/mr_workspace_service_context_probe
MR_WORKSPACE_SERVICE_CONTEXT_PROBE_SOURCE = regression/mr_workspace_service_context_probe.cpp
MR_WORKSPACE_SERVICE_CONTEXT_PROBE_OBJECT = regression/mr_workspace_service_context_probe.o
MRMAC_V1_SUITE_SCRIPT = ./run_mrmac_v1_suite.sh
ABOUT_QUOTES_GENERATOR = ./generate_about_quotes.sh
ABOUT_QUOTES_GENERATED = app/MRAboutQuotes.generated.hpp
HELP_MARKDOWN_GENERATOR = ./generate_help_markdown.sh
HELP_MARKDOWN_SOURCE = app/mrhelp.md
HELP_MARKDOWN_GENERATED = app/MRHelp.generated.hpp
HELP_HYPERTEXT_GENERATOR = ./generate_tvision_help.sh
HELP_HYPERTEXT_SOURCE = documentation/help/mrhelp.txt
HELP_HYPERTEXT_COMPILED = mr.hlp
HELP_TOPICS_GENERATED = app/MRHelpTopics.generated.hpp
TVHC_TOOL = $(TVISION_BUILD_DIR)/tvhc
TVHC_BUILD_STAMP = $(TVISION_BUILD_DIR)/.mr-tvhc
HELP_CONTEXT_OBJECTS = \
	app/MRCommandRouter.o \
	app/MREditorApp.o \
	app/MREditorAppMacroRecording.o \
	app/MRMenuFactory.o \
	app/commands/MRLogViewer.o \
	app/router/MRCommandRouterSearch.o \
	app/router/MRCommandRouterSearchMultiFileDialog.o \
	app/router/MRCommandRouterText.o \
	dialogs/MRAbout.o \
	dialogs/MRAcquireDialog.o \
	dialogs/MRColorSetup.o \
	dialogs/MRCompilerProfiles.o \
	dialogs/MRDirtyGating.o \
	dialogs/MRFileInformation.o \
	dialogs/MRKeymapManager.o \
	dialogs/MRMacroFile.o \
	dialogs/MRPdfExportDialog.o \
	dialogs/MRWindowList.o \
	dialogs/extensions/MRFileExtensionProfiles.o \
	dialogs/setup/MRSetupBackups.o \
	dialogs/setup/MRSetupLiveLogs.o \
	dialogs/setup/MRSetupPaths.o \
	dialogs/setup/MRSetupSections.o \
	dialogs/setup/MRSetupUserInterface.o \
	mrmac/ui/conventional/MRVMMacroDialogRuntime.o \
	ui/MRHelpSystem.o \
	ui/MRMenuBar.o \
	ui/MRSidekickEditor.o \
	ui/MRWindowSupport.o \
	ui/widgets/MRScopedHistoryUI.o
MANUAL_DIRECTORY = documentation/manuals
PDFLATEX ?= pdflatex
MAKEINDEX ?= makeindex
RSVG_CONVERT ?= rsvg-convert
MANUAL_SVG_ASSETS = \
	$(MANUAL_DIRECTORY)/assets/mr-bento-dirty-projection.svg \
	$(MANUAL_DIRECTORY)/assets/mr-block-mutation-pipeline.svg \
	$(MANUAL_DIRECTORY)/assets/mr-coprocessor-lanes.svg \
	$(MANUAL_DIRECTORY)/assets/mr-deferred-scan-windows.svg \
	$(MANUAL_DIRECTORY)/assets/mr-external-source-lifecycle.svg \
	$(MANUAL_DIRECTORY)/assets/mr-file-compare-pipeline.svg \
	$(MANUAL_DIRECTORY)/assets/mr-minimap-function-flow.svg \
	$(MANUAL_DIRECTORY)/assets/mr-piece-table-snapshots.svg \
	$(MANUAL_DIRECTORY)/assets/mr-settings-bootstrap-flow.svg \
	$(MANUAL_DIRECTORY)/assets/mrmac-compiler-value-flow.svg \
	$(MANUAL_DIRECTORY)/assets/mrmac-debugger-execution.svg \
	$(MANUAL_DIRECTORY)/assets/mrmac-debugger-state.svg \
	$(MANUAL_DIRECTORY)/assets/mrmac-exec-session-scheduler-routes.svg \
	$(MANUAL_DIRECTORY)/assets/mrmac-mmp-runtime.svg \
	$(MANUAL_DIRECTORY)/assets/mrmac-vm-execution-flow.svg
MANUAL_PDF_ASSETS = $(wildcard $(MANUAL_DIRECTORY)/assets/*.pdf) $(MANUAL_SVG_ASSETS:.svg=.pdf)
MANUAL_AUXILIARIES = \
	$(MANUAL_DIRECTORY)/mr-macro-reference.aux \
	$(MANUAL_DIRECTORY)/mr-macro-reference.cb \
	$(MANUAL_DIRECTORY)/mr-macro-reference.cb2 \
	$(MANUAL_DIRECTORY)/mr-macro-reference.idx \
	$(MANUAL_DIRECTORY)/mr-macro-reference.ilg \
	$(MANUAL_DIRECTORY)/mr-macro-reference.ind \
	$(MANUAL_DIRECTORY)/mr-macro-reference.log \
	$(MANUAL_DIRECTORY)/mr-macro-reference.out \
	$(MANUAL_DIRECTORY)/mr-macro-reference.toc \
	$(MANUAL_DIRECTORY)/mr-technical-manual.aux \
	$(MANUAL_DIRECTORY)/mr-technical-manual.log \
	$(MANUAL_DIRECTORY)/mr-technical-manual.out \
	$(MANUAL_DIRECTORY)/mr-technical-manual.toc \
	$(MANUAL_DIRECTORY)/mr-users-manual.aux \
	$(MANUAL_DIRECTORY)/mr-users-manual.idx \
	$(MANUAL_DIRECTORY)/mr-users-manual.ilg \
	$(MANUAL_DIRECTORY)/mr-users-manual.ind \
	$(MANUAL_DIRECTORY)/mr-users-manual.log \
	$(MANUAL_DIRECTORY)/mr-users-manual.out \
	$(MANUAL_DIRECTORY)/mr-users-manual.toc
MANUAL_BUILD_ARTIFACTS = $(MANUAL_AUXILIARIES) $(MANUAL_PDF_ASSETS)

MR_RELEASE_VERSION ?= 0.63.1
MR_RELEASE_EPOCH ?= $(MR_BUILD_EPOCH)
MR_RELEASE_PLATFORM ?= linux-x86_64-baseline
MR_RELEASE_ARCH_FLAGS ?= -march=x86-64 -mtune=generic
MR_RELEASE_REQUIRED_ISA ?= x86-64-baseline
MR_RELEASE_MAX_GLIBC ?= 2.36
MR_RELEASE_MAX_GLIBCXX ?= 3.4.30
MR_RELEASE_COMPAT_HEADER ?= $(abspath compat/MRGlibc236.h)
MR_RELEASE_COMPAT_FLAGS ?= -include $(MR_RELEASE_COMPAT_HEADER)
MR_RELEASE_COMPAT_LDFLAGS ?= -static-libstdc++ -static-libgcc
MR_RELEASE_GCC12_BASE_URL ?= https://deb.debian.org/debian/pool/main/g/gcc-12
MR_RELEASE_GCC12_STDCXX_PACKAGE ?= libstdc++-12-dev_12.2.0-14+deb12u1_amd64.deb
MR_RELEASE_GCC12_STDCXX_SHA256 ?= d28def6c23630432b57cb38a4c2fd67a79d4e0484027386ca6e8d6005c3d7a73
MR_RELEASE_GCC12_LIBGCC_PACKAGE ?= libgcc-12-dev_12.2.0-14+deb12u1_amd64.deb
MR_RELEASE_GCC12_LIBGCC_SHA256 ?= d720259380a84f2ffc6fe516eff5cbe9c8a005138e8d6a5748747ba4b3404a82
MR_RELEASE_GLIBC_BASE_URL ?= https://deb.debian.org/debian/pool/main/g/glibc
MR_RELEASE_GLIBC_DEV_PACKAGE ?= libc6-dev_2.36-9+deb12u14_amd64.deb
MR_RELEASE_GLIBC_DEV_SHA256 ?= 0218fc2befcd784c1b0c6292c0a137ce89fad054efaa579ad083bee0f2c01aae
MR_RELEASE_PCRE2_BASE_URL ?= https://deb.debian.org/debian/pool/main/p/pcre2
MR_RELEASE_PCRE2_RUNTIME_PACKAGE ?= libpcre2-8-0_10.42-1_amd64.deb
MR_RELEASE_PCRE2_RUNTIME_SHA256 ?= 030db54f4d76cdfe2bf0e8eb5f9efea0233ab3c7aa942d672c7b63b52dbaf935
MR_RELEASE_PCRE2_DEV_PACKAGE ?= libpcre2-dev_10.42-1_amd64.deb
MR_RELEASE_PCRE2_DEV_SHA256 ?= f0ff485a26daae8f742a1566426f0d98f06cdaf19ee0cc24764e09eff1c99257
MR_RELEASE_OUTPUT_DIR ?= $(TMP_BASE_DIR)/mr-release
MR_RELEASE_INSTALLER = install.sh
PYTHON3 ?= python3
MR_RELEASE_CHANGED ?=
MR_RELEASE_SIGNING_KEY ?=
OPENSSL ?= openssl
CURL ?= curl
MR_RELEASE_MANUALS = \
	$(MANUAL_DIRECTORY)/mr-users-manual.pdf \
	$(MANUAL_DIRECTORY)/mr-macro-reference.pdf \
	$(MANUAL_DIRECTORY)/mr-technical-manual.pdf
MR_RELEASE_MACROS = \
	mrmac/macros/snippets/CSnippets.mrmac \
	mrmac/macros/snippets/CPPSnippets.mrmac \
	mrmac/macros/snippets/PythonSnippets.mrmac \
	mrmac/macros/snippets/MRMACSnippets.mrmac \
	mrmac/macros/snippets/BashSnippets.mrmac \
	mrmac/macros/MRComfortExtensions.mrmac \
	mrmac/macros/compilersupport/MRCompilerMiddleware.mrmac \
	mrmac/macros/keymaps/MRDefaultKeymaps.mrmac \
	mrmac/macros/keymaps/emacs.mrmac \
	mrmac/macros/keymaps/nano.mrmac \
	mrmac/macros/keymaps/wordstar-extensions.mrmac \
	mrmac/macros/keymaps/wordstar.mrmac \
	mrmac/macros/utils/analogclocktick.mrmac \
	mrmac/macros/utils/desktoputils.mrmac

# C++ source files (Editor and VM)
CXX_SOURCES = \
	app/utils/MRStringUtils.cpp \
	app/utils/MRFileIOUtils.cpp \
	app/export/MRPdfTextExporter.cpp \
	app/MRPrivilegedFileBroker.cpp \
	app/MRUpdate.cpp \
	app/MRUpdateInstall.cpp \
	mr.cpp \
	app/MRAppState.cpp \
	app/MRCommandRouter.cpp \
	app/MRLibraryReference.cpp \
	app/router/MRCommandRouterGit.cpp \
	app/router/MRCommandRouterPdf.cpp \
	app/router/MRCommandRouterSearch.cpp \
	app/router/MRCommandRouterSearchState.cpp \
	app/router/MRCommandRouterSearchDialogs.cpp \
	app/router/MRCommandRouterSearchCore.cpp \
	app/router/MRCommandRouterSearchMultiFile.cpp \
	app/router/MRCommandRouterSearchMultiFileCollect.cpp \
	app/router/MRCommandRouterSearchMultiFileDialog.cpp \
	app/router/MRCommandRouterSearchMultiFileReplaceAllDialog.cpp \
	app/router/MRCommandRouterSearchMultiFileSession.cpp \
	app/router/MRCommandRouterText.cpp \
	app/MRFunctionKeyBindings.cpp \
	app/MRMenuFactory.cpp \
	app/MRMacroDebuggerCommandRoute.cpp \
	app/MRDebuggerCommandRoute.cpp \
	app/MRVersion.cpp \
	app/MRRuntimeScheduler.cpp \
	app/MRRuntimeTimerSource.cpp \
	app/MREditorApp.cpp \
	app/MREditorAppMacroRecording.cpp \
	app/MREditorAppPresentation.cpp \
	app/MREditorAppStartup.cpp \
	app/services/MRWorkspaceServiceContext.cpp \
	app/services/MRGdbMi.cpp \
	app/services/MRGdbSession.cpp \
	keymap/MRKeymapActionCatalog.cpp \
	keymap/MRKeymapContext.cpp \
	keymap/MRKeymapProfile.cpp \
	keymap/MRKeymapResolver.cpp \
	keymap/MRKeymapToken.cpp \
	keymap/MRKeymapTrie.cpp \
	keymap/MRKeymapSequence.cpp \
	dialogs/MRAbout.cpp \
	dialogs/MRColorSetup.cpp \
	dialogs/MRDirtyGating.cpp \
	dialogs/MRFileInformation.cpp \
	dialogs/MRKeymapManager.cpp \
	dialogs/MRMacroFile.cpp \
	dialogs/MRAcquireDialog.cpp \
	dialogs/MRPdfExportDialog.cpp \
	dialogs/MRCompilerProfiles.cpp \
	dialogs/extensions/MRFileExtensionProfiles.cpp \
	dialogs/extensions/MRFileExtensionEditorSettings.cpp \
	dialogs/extensions/MRFileExtensionProfileDrafts.cpp \
	dialogs/extensions/MRFileExtensionProfileSelection.cpp \
	dialogs/setup/MRSetupCommon.cpp \
	dialogs/setup/MRSetup.cpp \
	dialogs/setup/MRSetupBackups.cpp \
	dialogs/setup/MRSetupLiveLogs.cpp \
	dialogs/setup/MRSetupPaths.cpp \
	dialogs/setup/MRSetupSections.cpp \
	dialogs/setup/MRSetupUserInterface.cpp \
	dialogs/MRWindowList.cpp \
	mrmac/ui/modeless/MRMacroModelessUi.cpp \
	mrmac/ui/modeless/MRMacroModelessCanvas.cpp \
	mrmac/ui/modeless/MRMacroModelessControls.cpp \
	mrmac/ui/modeless/MRMacroUiCollections.cpp \
	mrmac/MRMacroExecutionSession.cpp \
	mrmac/MRMacroRunner.cpp \
	app/commands/MRBentoWorkspaceCodec.cpp \
	app/commands/MRBuildCommands.cpp \
	app/commands/MRVirtualDesktopCommands.cpp \
	app/commands/MRWindowCommands.cpp \
	app/commands/MRWindowFileOperations.cpp \
	app/commands/MRWindowRuntimeState.cpp \
	app/commands/MRWorkspaceCommands.cpp \
	app/commands/MRWorkspaceRuntime.cpp \
	config/settings/MRSettingsAssignmentParsing.cpp \
	config/settings/MRSettingsAutoexec.cpp \
	config/settings/MRSettingsEditFormat.cpp \
	config/settings/MRSettingsEditProfiles.cpp \
	config/settings/MRSettingsKeymapProfiles.cpp \
	config/settings/MRSettingsPaths.cpp \
	config/settings/MRSettingsHeroMessages.cpp \
	config/settings/MRSettingsRuntimeState.cpp \
	config/settings/MRSettingsSnapshotAssignments.cpp \
	config/settings/MRSettingsStructuredStorage.cpp \
	config/settings/MRSettingsThemeFiles.cpp \
	config/settings/MRSettingsWindowColorParsing.cpp \
	config/settings/MRSettingsHistory.cpp \
	config/settings/MRSettingsThemesProfiles.cpp \
	config/settings/MRSettingsCompilerProfiles.cpp \
	config/settings/MRSettingsEditSetup.cpp \
	config/settings/MRSettingsAssignments.cpp \
	config/settings/MRSettingsSnapshotIO.cpp \
	config/settings/MRSettingsSourceModel.cpp \
	config/settings/MRSettingsNormalize.cpp \
	config/settings/MRSettingsRuntime.cpp \
	config/settings/MRSettingsStorage.cpp \
	app/commands/MRExternalCommand.cpp \
	app/commands/MRLogViewer.cpp \
	derivedstate/MRFoldingDerivedState.cpp \
	derivedstate/MRMiniMapDerivedState.cpp \
	derivedstate/MRSyntaxDerivedState.cpp \
	diff/MRMyersDiff.cpp \
	outline/MROutlineFoldProducer.cpp \
	coprocessor/MRPerformance.cpp \
	coprocessor/MRCoprocessorDeferredPlayback.cpp \
	coprocessor/MRCoprocessorDispatch.cpp \
	coprocessor/MRCoprocessorBentoDispatch.cpp \
	mrmac/MRVM.cpp \
	mrmac/vm/MRVMDebugExecution.cpp \
	mrmac/vm/procedures/MRVMConfigurationProcedures.cpp \
	mrmac/vm/procedures/MRVMEditorProcedures.cpp \
	mrmac/vm/procedures/MRVMProcedureExecution.cpp \
	mrmac/vm/procedures/MRVMMacroProcedures.cpp \
	mrmac/vm/procedures/MRVMRuntimeProcedures.cpp \
	mrmac/MRVMDebugSession.cpp \
	mrmac/MRVMDebugValues.cpp \
	mrmac/vm/MRVMProfile.cpp \
	mrmac/ui/conventional/MRVMDeferredUi.cpp \
	mrmac/ui/conventional/MRVMEditorOperations.cpp \
	mrmac/ui/conventional/MRVMEditor.cpp \
	mrmac/ui/conventional/MRVMEditorState.cpp \
	mrmac/vm/MRVMBytecodeExecution.cpp \
	mrmac/vm/MRVMExecutionRuntime.cpp \
	mrmac/vm/MRVMDelayRuntime.cpp \
	mrmac/vm/MRVMExecSessions.cpp \
	mrmac/vm/MRVMHash.cpp \
	mrmac/vm/MRVMIntrinsics.cpp \
	mrmac/vm/MRVMKeymapRuntime.cpp \
	mrmac/ui/conventional/MRVMMacroDialogRuntime.cpp \
	mrmac/vm/MRVMMacroLoading.cpp \
	mrmac/vm/MRVMMacroRuntime.cpp \
	mrmac/vm/MRVMSnippet.cpp \
	mrmac/ui/modeless/MRVMMacroModelessProcedures.cpp \
	mrmac/vm/MRVMMacroSpecRuntime.cpp \
	mrmac/ui/modeless/MRVMModelessUiStorage.cpp \
	mrmac/ui/modeless/MRVMModelessUiRuntime.cpp \
	mrmac/ui/modeless/MRVMModelessWindowRuntime.cpp \
	mrmac/vm/MRVMProcessRuntime.cpp \
	mrmac/vm/MRVMProcedureCatalog.cpp \
	mrmac/vm/MRVMRuntimeCatalog.cpp \
	mrmac/vm/MRVMRuntimeDebugger.cpp \
	mrmac/vm/MRVMRuntimeGlobals.cpp \
	mrmac/vm/MRVMRuntimeKv.cpp \
	mrmac/vm/MRVMRuntimeState.cpp \
	mrmac/ui/conventional/MRVMUiStateRuntime.cpp \
	mrmac/vm/MRVMSystemVariables.cpp \
	mrmac/vm/MRVMSystemVariableCatalog.cpp \
	mrmac/vm/MRVMValue.cpp \
	mrmac/vm/MRVMSettings.cpp \
	mrmac/ui/conventional/MRVMScreen.cpp \
	mrmac/ui/conventional/MRVMScreenState.cpp \
	ui/MRFrame.cpp \
	ui/MRBentoBox/MRBentoBox.cpp \
	ui/MRBentoBox/MRBentoBoxDerivedProjection.cpp \
	ui/MRBentoBox/MRBentoBoxDiagnostics.cpp \
	ui/MRBentoBox/MRBentoBoxDebugger.cpp \
	ui/MRBentoBox/MRBentoBoxDebuggerValues.cpp \
	ui/MRBentoBox/MRBentoBoxDebuggerStatus.cpp \
	ui/MRBentoBox/MRBentoBoxGdbDebugger.cpp \
	ui/MRBentoBox/MRBentoBoxFileCompare.cpp \
	ui/MRBentoBox/MRBentoBoxFileCompareProjection.cpp \
	ui/MRBentoBox/MRBentoBoxFileCompareView.cpp \
	ui/MRBentoBox/MRBentoBoxOutline.cpp \
	ui/MRBentoBox/MRBentoPaneFrameView.cpp \
	ui/MRBentoBox/MRBentoBoxPaneWindow.cpp \
	ui/MRBentoBox/MRBentoBoxEvents.cpp \
	ui/MRBentoBox/MRBentoBoxLayout.cpp \
	ui/MRBentoBox/MRBentoBoxChrome.cpp \
	ui/MRBentoBox/MRBentoBoxProjection.cpp \
	ui/MRBentoBox/MRBentoBoxRoleSupport.cpp \
	ui/MRBentoBox/MRGdbTerminalPane.cpp \
	ui/MRBentoHexEditor/MRBentoHexEditor.cpp \
	ui/MRBentoHexEditor/MRHexInspector.cpp \
	ui/MRBentoHexEditor/MRHexStrings.cpp \
	ui/MRBentoHexEditor/MRHexUtf8.cpp \
	ui/MRBentoHexEditor/panes/MRHexPaneWindow.cpp \
	ui/MRBentoHexEditor/panes/MRHexPaneProjection.cpp \
	ui/MRBentoHexEditor/panes/MRHexPaneView.cpp \
	ui/widgets/MRColumnListView.cpp \
	ui/widgets/MRDropList.cpp \
	ui/MRFileEditor/MRFileEditor.cpp \
	ui/MRFileEditor/MRFileEditorClipboard.cpp \
	ui/MRFileEditor/MRFileEditorCommitSync.cpp \
	ui/MRFileEditor/MRFileEditorSave.cpp \
	ui/MRFileEditor/MRFileEditorMarkers.cpp \
	ui/MRFileEditor/MRFileEditorFoldAnalysis.cpp \
	ui/MRFileEditor/MRFileEditorFoldSelection.cpp \
	ui/MRFileEditor/MRFileEditorFoldCodeRules.cpp \
	ui/MRFileEditor/MRFileEditorFoldStructuralRules.cpp \
	ui/MRFileEditor/MRFileEditorFoldWarmup.cpp \
	ui/MRFileEditor/MRFileEditorFoldCanonicalContext.cpp \
	ui/MRFileEditor/MRFileEditorFoldResultAdoption.cpp \
	ui/MRFileEditor/MRFileEditorFoldLevelOperation.cpp \
	ui/MRFileEditor/MRFileEditorFoldWorker.cpp \
	ui/MRFileEditor/MRFileEditorLineWarmup.cpp \
	ui/MRFileEditor/MRFileEditorNavigation.cpp \
	ui/MRFileEditor/MRFileEditorFormatting.cpp \
	ui/MRFileEditor/MRFileEditorTextEditing.cpp \
	ui/MRFileEditor/MRFileEditorEvents.cpp \
	ui/MRFileEditor/MRFileEditorMouse.cpp \
	ui/MRFileEditor/MRFileEditorBlockDrag.cpp \
	ui/MREditWindowBlock.cpp \
	ui/MRFileEditor/MRFileEditorViewState.cpp \
	ui/MRFileEditor/MRFEBlockOps.cpp \
	ui/MRFileEditor/MRFEBlockIndent.cpp \
	ui/MRFileEditor/MRFileEditorIndent.cpp \
	ui/MRFileEditor/MRFileEditorSyntaxDrawing.cpp \
	ui/MRFileEditor/MRFileEditorSyntaxWarmup.cpp \
	ui/MRFileEditor/MRFileEditorWarmup.cpp \
	ui/MRFileEditor/MRFileEditorWidthWarmup.cpp \
	ui/MRFileEditor/MRFileEditorViewport.cpp \
	ui/MRFileEditor/MRMiniMap.cpp \
	ui/MRFileEditor/MRMiniMapOverlay.cpp \
	ui/MRFileEditor/MRTextFormatting.cpp \
	ui/MRFileEditor/MRTextViewport.cpp \
	ui/MRMenuBar.cpp \
	ui/MRMenuBarDrawing.cpp \
	ui/MRMessageLineController.cpp \
	ui/MRPerformancePanel.cpp \
	ui/MRSnippet.cpp \
	ui/MRSidekickEditor.cpp \
	ui/MRSidekickEditing.cpp \
	ui/MRSidekickLayout.cpp \
	ui/MRHelpSystem.cpp \
	ui/widgets/MRScopedHistoryUI.cpp \
	ui/MRWindowLayout.cpp \
	ui/widgets/MRNumericSlider.cpp \
	ui/widgets/MRSpinner.cpp \
	ui/MRWindowSupport.cpp \
	ui/MRSyntax.cpp \
	ui/MRSyntaxBasic.cpp \
	ui/MRSyntaxBasicBlocks.cpp \
	ui/syntax/MRSyntaxClassification.cpp \
	ui/syntax/MRSyntaxTokenRuns.cpp \
	ui/syntax/MRSyntaxXmlNucleus.cpp \
	ui/syntax/MRSyntaxMetadata.cpp \
	coprocessor/MRCoprocessor.cpp \
	coprocessor/MRCoprocessorWorkerLifecycle.cpp \
	coprocessor/MRCoprocessorTelemetry.cpp \
	piecetable/MRTextDocument.cpp \
	piecetable/MRTextDocumentDirectLineIndex.cpp \
	piecetable/MRTextDocumentLineIndex.cpp

CXX_OBJECTS = $(CXX_SOURCES:.cpp=.o)
CORE_CXX_OBJECTS = $(filter-out mr.o,$(CXX_OBJECTS))

# C source files (In-Memory Macro Compiler)
C_SOURCES = \
	mrmac/mrmac.c

C_OBJECTS = $(C_SOURCES:.c=.o)

.PHONY: all clean clean-tvision rebuild-tvision tvision-build \
	tvision-upstream-init tvision-upstream-fetch tvision-subtree-pull tvision-apply-patches \
	tvision-sync-safe tvision-status \
	pcre2-check update-deps-check \
	mrfoldtrainer mrindenttrainer mroutlinetrainer stage-profile-probe basic-language-probe mrmac-v1-check phase1-repro-probe workspace-service-context-probe \
	bolt-seed bolt-seed-gcc bolt-seed-clang bolt-record bolt-optimize bolt-clean \
	compile-manuals \
	release-zip release-zip-macos \
	FORCE \
	compile-commands lint-file context-tar tar-archives

ifneq ($(filter clean,$(MAKECMDGOALS)),)
ifneq ($(filter all,$(MAKECMDGOALS)),)
all: clean
$(CXX_OBJECTS) $(C_OBJECTS) tvision-build: clean
endif
endif

all: $(TARGET)
mrfoldtrainer: $(MRFOLDTRAINER_TARGET)
mrindenttrainer: $(MRINDENTTRAINER_TARGET)
mroutlinetrainer: $(MROUTLINETRAINER_TARGET)
stage-profile-probe: $(STAGE_PROFILE_PROBE_TARGET)
basic-language-probe: $(BASIC_LANGUAGE_PROBE_TARGET)
phase1-repro-probe: $(PHASE1_REPRO_PROBE_TARGET)
workspace-service-context-probe: $(MR_WORKSPACE_SERVICE_CONTEXT_PROBE_TARGET)
bolt-seed:
	@MR_BOLT_BUILD_DIR="$(BOLT_BUILD_DIR)" MR_BOLT_CXX="$(BOLT_CXX)" $(BOLT_WORKFLOW) seed
bolt-seed-gcc:
	@MR_BOLT_BUILD_DIR="$(BOLT_BUILD_DIR)" MR_BOLT_CXX="g++" $(BOLT_WORKFLOW) seed
bolt-seed-clang:
	@MR_BOLT_BUILD_DIR="$(BOLT_BUILD_DIR)" MR_BOLT_CXX="clang++" $(BOLT_WORKFLOW) seed
bolt-record:
	@MR_BOLT_BUILD_DIR="$(BOLT_BUILD_DIR)" MR_BOLT_PERF="$(PERF)" $(BOLT_WORKFLOW) record -- $(BOLT_RUN_ARGS)
bolt-optimize:
	@MR_BOLT_BUILD_DIR="$(BOLT_BUILD_DIR)" MR_BOLT_PERF2BOLT="$(PERF2BOLT)" MR_BOLT_MERGE_FDATA="$(MERGE_FDATA)" MR_BOLT_LLVM_BOLT="$(LLVM_BOLT)" MR_BOLT_STRIP="$(STRIP)" $(BOLT_WORKFLOW) optimize
bolt-clean:
	@MR_BOLT_BUILD_DIR="$(BOLT_BUILD_DIR)" $(BOLT_WORKFLOW) clean
mrmac-v1-check: $(TARGET) $(STAGE_PROFILE_PROBE_TARGET)
	$(MRMAC_V1_SUITE_SCRIPT)

compile-manuals:
	@set -e; \
	cleanup() { rm -f $(MANUAL_BUILD_ARTIFACTS); }; \
	trap cleanup EXIT INT TERM HUP; \
	for svg in $(MANUAL_SVG_ASSETS); do \
		pdf=$${svg%.svg}.pdf; \
		$(RSVG_CONVERT) -f pdf -o "$$pdf" "$$svg"; \
	done; \
	(cd $(MANUAL_DIRECTORY) && $(PDFLATEX) -halt-on-error -interaction=nonstopmode mr-macro-reference.tex); \
	(cd $(MANUAL_DIRECTORY) && $(MAKEINDEX) mr-macro-reference); \
	(cd $(MANUAL_DIRECTORY) && $(PDFLATEX) -halt-on-error -interaction=nonstopmode mr-macro-reference.tex); \
	(cd $(MANUAL_DIRECTORY) && $(PDFLATEX) -halt-on-error -interaction=nonstopmode mr-macro-reference.tex); \
	(cd $(MANUAL_DIRECTORY) && $(PDFLATEX) -halt-on-error -shell-escape -interaction=nonstopmode mr-technical-manual.tex); \
	(cd $(MANUAL_DIRECTORY) && $(PDFLATEX) -halt-on-error -shell-escape -interaction=nonstopmode mr-technical-manual.tex); \
	(cd $(MANUAL_DIRECTORY) && $(PDFLATEX) -halt-on-error -interaction=nonstopmode mr-users-manual.tex); \
	(cd $(MANUAL_DIRECTORY) && $(MAKEINDEX) mr-users-manual); \
	(cd $(MANUAL_DIRECTORY) && $(PDFLATEX) -halt-on-error -interaction=nonstopmode mr-users-manual.tex); \
	(cd $(MANUAL_DIRECTORY) && $(PDFLATEX) -halt-on-error -interaction=nonstopmode mr-users-manual.tex)

release-zip-macos:
	@test "$(MR_HOST_OS)" = Darwin && test "$$(uname -m)" = arm64 || { echo "release-zip-macos requires macOS arm64." >&2; exit 1; }
	+$(MAKE) all MR_BUILD_EPOCH="$(MR_RELEASE_EPOCH)"
	$(PYTHON3) ./package-macos.py "$(MR_RELEASE_VERSION)" "$(MR_RELEASE_EPOCH)" "$(MACOSX_DEPLOYMENT_TARGET)" \
		"$(MR_RELEASE_OUTPUT_DIR)" "$(TARGET)" "$(HELP_HYPERTEXT_COMPILED)" \
		--manuals $(MR_RELEASE_MANUALS) --macros $(MR_RELEASE_MACROS)

release-zip:
	@set -eu; \
	toolchain_directory=""; \
	staging_directory=""; \
	cleanup_release() { \
		if [ -n "$$staging_directory" ]; then rm -rf -- "$$staging_directory"; fi; \
		if [ -n "$$toolchain_directory" ]; then rm -rf -- "$$toolchain_directory"; fi; \
	}; \
	trap cleanup_release EXIT INT TERM HUP; \
	epoch="$(MR_RELEASE_EPOCH)"; \
	case "$$epoch" in \
		''|*[!0-9]*) echo "MR_RELEASE_EPOCH must contain decimal digits only." >&2; exit 2 ;; \
	esac; \
	command -v $(BSDTAR) >/dev/null 2>&1; \
	command -v $(INSTALL) >/dev/null 2>&1; \
	command -v $(SHA256SUM) >/dev/null 2>&1; \
	command -v $(READELF) >/dev/null 2>&1; \
	command -v $(OPENSSL) >/dev/null 2>&1; \
	command -v $(CURL) >/dev/null 2>&1; \
	test -n "$(MR_RELEASE_CHANGED)" || { echo "MR_RELEASE_CHANGED must name the external release-notes file." >&2; exit 2; }; \
	test -f "$(MR_RELEASE_CHANGED)" || { echo "MR_RELEASE_CHANGED must name a regular release-notes file." >&2; exit 2; }; \
	test -s "$(MR_RELEASE_CHANGED)" || { echo "MR_RELEASE_CHANGED must name a non-empty release-notes file." >&2; exit 2; }; \
	test -n "$(MR_RELEASE_SIGNING_KEY)"; \
	test -f "$(MR_RELEASE_SIGNING_KEY)"; \
	toolchain_directory=$$(mktemp -d "$(TMP_BASE_DIR)/mr-release-gcc12.XXXXXX"); \
	$(CURL) --fail --location --silent --show-error -o "$$toolchain_directory/$(MR_RELEASE_GCC12_STDCXX_PACKAGE)" "$(MR_RELEASE_GCC12_BASE_URL)/$(MR_RELEASE_GCC12_STDCXX_PACKAGE)"; \
	$(CURL) --fail --location --silent --show-error -o "$$toolchain_directory/$(MR_RELEASE_GCC12_LIBGCC_PACKAGE)" "$(MR_RELEASE_GCC12_BASE_URL)/$(MR_RELEASE_GCC12_LIBGCC_PACKAGE)"; \
	$(CURL) --fail --location --silent --show-error -o "$$toolchain_directory/$(MR_RELEASE_GLIBC_DEV_PACKAGE)" "$(MR_RELEASE_GLIBC_BASE_URL)/$(MR_RELEASE_GLIBC_DEV_PACKAGE)"; \
	$(CURL) --fail --location --silent --show-error -o "$$toolchain_directory/$(MR_RELEASE_PCRE2_RUNTIME_PACKAGE)" "$(MR_RELEASE_PCRE2_BASE_URL)/$(MR_RELEASE_PCRE2_RUNTIME_PACKAGE)"; \
	$(CURL) --fail --location --silent --show-error -o "$$toolchain_directory/$(MR_RELEASE_PCRE2_DEV_PACKAGE)" "$(MR_RELEASE_PCRE2_BASE_URL)/$(MR_RELEASE_PCRE2_DEV_PACKAGE)"; \
	printf '%s  %s\n' \
		"$(MR_RELEASE_GCC12_STDCXX_SHA256)" "$$toolchain_directory/$(MR_RELEASE_GCC12_STDCXX_PACKAGE)" \
		"$(MR_RELEASE_GCC12_LIBGCC_SHA256)" "$$toolchain_directory/$(MR_RELEASE_GCC12_LIBGCC_PACKAGE)" \
		"$(MR_RELEASE_GLIBC_DEV_SHA256)" "$$toolchain_directory/$(MR_RELEASE_GLIBC_DEV_PACKAGE)" \
		"$(MR_RELEASE_PCRE2_RUNTIME_SHA256)" "$$toolchain_directory/$(MR_RELEASE_PCRE2_RUNTIME_PACKAGE)" \
		"$(MR_RELEASE_PCRE2_DEV_SHA256)" "$$toolchain_directory/$(MR_RELEASE_PCRE2_DEV_PACKAGE)" | $(SHA256SUM) -c -; \
	mkdir "$$toolchain_directory/root"; \
	$(BSDTAR) -xOf "$$toolchain_directory/$(MR_RELEASE_GCC12_STDCXX_PACKAGE)" data.tar.xz | $(BSDTAR) -xJf - -C "$$toolchain_directory/root"; \
	$(BSDTAR) -xOf "$$toolchain_directory/$(MR_RELEASE_GCC12_LIBGCC_PACKAGE)" data.tar.xz | $(BSDTAR) -xJf - -C "$$toolchain_directory/root"; \
	$(BSDTAR) -xOf "$$toolchain_directory/$(MR_RELEASE_GLIBC_DEV_PACKAGE)" data.tar.xz | $(BSDTAR) -xJf - -C "$$toolchain_directory/root"; \
	$(BSDTAR) -xOf "$$toolchain_directory/$(MR_RELEASE_PCRE2_RUNTIME_PACKAGE)" data.tar.xz | $(BSDTAR) -xJf - -C "$$toolchain_directory/root"; \
	$(BSDTAR) -xOf "$$toolchain_directory/$(MR_RELEASE_PCRE2_DEV_PACKAGE)" data.tar.xz | $(BSDTAR) -xJf - -C "$$toolchain_directory/root"; \
	compat_toolchain="$$toolchain_directory/root/usr"; \
	compat_lib_directory="$$compat_toolchain/lib/x86_64-linux-gnu"; \
	compat_gcc_directory="$$compat_toolchain/lib/gcc/x86_64-linux-gnu/12"; \
	compat_pcre2_library="$$compat_lib_directory/libpcre2-8.so"; \
	test -f "$$compat_lib_directory/Scrt1.o"; \
	test -f "$$compat_lib_directory/crti.o"; \
	test -f "$$compat_lib_directory/crtn.o"; \
	test -f "$$compat_gcc_directory/crtbeginS.o"; \
	test -f "$$compat_gcc_directory/crtendS.o"; \
	test -f "$$compat_pcre2_library"; \
	$(MAKE) clean-tvision CXX=clang++ CC=clang; \
	$(MAKE) clean all CXX=clang++ CC=clang MR_BUILD_EPOCH="$$epoch" ARCH_FLAGS="$(MR_RELEASE_ARCH_FLAGS) $(MR_RELEASE_COMPAT_FLAGS) --gcc-toolchain=$$compat_toolchain" ARCH_LDFLAGS="--gcc-toolchain=$$compat_toolchain -nostartfiles -Wl,--allow-shlib-undefined $(MR_RELEASE_COMPAT_LDFLAGS)" MR_LINK_START_FILES="$$compat_lib_directory/Scrt1.o $$compat_lib_directory/crti.o $$compat_gcc_directory/crtbeginS.o" MR_LINK_END_FILES="$$compat_gcc_directory/crtendS.o $$compat_lib_directory/crtn.o" PCRE2_LIB="$$compat_pcre2_library" PCRE2_HEADER="$$compat_toolchain/include/pcre2.h"; \
	isa_properties=$$($(READELF) -n "$(TARGET)" 2>/dev/null | sed -n 's/.*Properties: x86 ISA needed: //p'); \
	case "$$isa_properties" in \
		*$(MR_RELEASE_REQUIRED_ISA)*) ;; \
		*) echo "Release binary does not declare required ISA $(MR_RELEASE_REQUIRED_ISA): $$isa_properties" >&2; exit 1 ;; \
	esac; \
	case "$$isa_properties" in \
		*x86-64-v2*|*x86-64-v3*|*x86-64-v4*) echo "Release binary exceeds required ISA $(MR_RELEASE_REQUIRED_ISA): $$isa_properties" >&2; exit 1 ;; \
	esac; \
	required_glibc=$$($(READELF) --version-info "$(TARGET)" 2>/dev/null | sed -n 's/.*Name: GLIBC_\([0-9][0-9.]*\).*/\1/p' | sort -Vu | tail -n 1); \
	if [ -z "$$required_glibc" ] || [ "$$(printf '%s\n' "$(MR_RELEASE_MAX_GLIBC)" "$$required_glibc" | sort -Vu | tail -n 1)" != "$(MR_RELEASE_MAX_GLIBC)" ]; then \
		echo "Release binary requires GLIBC_$$required_glibc; maximum is GLIBC_$(MR_RELEASE_MAX_GLIBC)." >&2; exit 1; \
	fi; \
	required_glibcxx=$$($(READELF) --version-info "$(TARGET)" 2>/dev/null | sed -n 's/.*Name: GLIBCXX_\([0-9][0-9.]*\).*/\1/p' | sort -Vu | tail -n 1); \
	dynamic_libstdcxx=$$($(READELF) -d "$(TARGET)" 2>/dev/null | sed -n 's/.*Shared library: \[\(libstdc++\.so\.6\)\].*/\1/p'); \
	if [ -z "$$required_glibcxx" ] && [ -n "$$dynamic_libstdcxx" ]; then \
		echo "Release binary dynamically links libstdc++.so.6 without a detectable GLIBCXX version ceiling." >&2; exit 1; \
	fi; \
	if [ -n "$$required_glibcxx" ] && [ "$$(printf '%s\n' "$(MR_RELEASE_MAX_GLIBCXX)" "$$required_glibcxx" | sort -Vu | tail -n 1)" != "$(MR_RELEASE_MAX_GLIBCXX)" ]; then \
		echo "Release binary requires GLIBCXX_$$required_glibcxx; maximum is GLIBCXX_$(MR_RELEASE_MAX_GLIBCXX)." >&2; exit 1; \
	fi; \
	name="mr-$(MR_RELEASE_VERSION)-build-$$epoch-$(MR_RELEASE_PLATFORM)"; \
	mkdir -p "$(MR_RELEASE_OUTPUT_DIR)"; \
	output_directory=$$(cd "$(MR_RELEASE_OUTPUT_DIR)" && pwd); \
	staging_directory=$$(mktemp -d "$(MR_RELEASE_OUTPUT_DIR)/.mr-release.XXXXXX"); \
	release_root="$$staging_directory/$$name"; \
	$(INSTALL) -d -m 0755 \
		"$$release_root/bin" \
		"$$release_root/share/doc/mr" \
		"$$release_root/share/licenses/mr" \
		"$$release_root/share/mr/macros"; \
	$(INSTALL) -m 0755 "$(TARGET)" "$$release_root/bin/mr"; \
	$(INSTALL) -m 0644 "$(HELP_HYPERTEXT_COMPILED)" "$$release_root/bin/mr.hlp"; \
	for manual_file in $(MR_RELEASE_MANUALS); do \
		$(INSTALL) -m 0644 "$$manual_file" "$$release_root/share/doc/mr/"; \
	done; \
	$(INSTALL) -m 0644 tvision/COPYRIGHT "$$release_root/share/licenses/mr/TVISION-COPYRIGHT"; \
	for macro_file in $(MR_RELEASE_MACROS); do \
		relative_path=$${macro_file#mrmac/macros/}; \
		$(INSTALL) -d -m 0755 "$$release_root/share/mr/macros/$$(dirname "$$relative_path")"; \
		$(INSTALL) -m 0644 "$$macro_file" "$$release_root/share/mr/macros/$$relative_path"; \
	done; \
	sed -e "s/@MR_RELEASE_EPOCH@/$$epoch/g" -e 's/^release_version=.*/release_version="$(MR_RELEASE_VERSION)"/' "$(MR_RELEASE_INSTALLER)" > "$$release_root/install.sh"; \
	chmod 0755 "$$release_root/install.sh"; \
	rm -f "$$output_directory/$$name.zip" "$$output_directory/$$name.zip.sha256" "$$output_directory/mr-$(MR_RELEASE_PLATFORM).update" "$$output_directory/mr-$(MR_RELEASE_PLATFORM).update.sig"; \
	$(BSDTAR) -a -cf "$$output_directory/$$name.zip" --options 'zip:compression=deflate,compression-level=9' -C "$$staging_directory" "$$name"; \
	(cd "$$output_directory" && $(SHA256SUM) "$$name.zip" > "$$name.zip.sha256"); \
	manifest="$$output_directory/mr-$(MR_RELEASE_PLATFORM).update"; \
	{ \
		echo "MR-UPDATE-MANIFEST 1"; \
		echo "version=$(MR_RELEASE_VERSION)"; \
		echo "build=$$epoch"; \
		echo "platform=$(MR_RELEASE_PLATFORM)"; \
		echo "archive=$$name.zip"; \
		echo "archive_sha256=$$($(SHA256SUM) "$$output_directory/$$name.zip" | cut -d ' ' -f 1)"; \
		echo "bin_mr_sha256=$$($(SHA256SUM) "$$release_root/bin/mr" | cut -d ' ' -f 1)"; \
		echo "help_sha256=$$($(SHA256SUM) "$$release_root/bin/mr.hlp" | cut -d ' ' -f 1)"; \
		echo "users_manual_sha256=$$($(SHA256SUM) "$$release_root/share/doc/mr/mr-users-manual.pdf" | cut -d ' ' -f 1)"; \
		echo "macro_reference_sha256=$$($(SHA256SUM) "$$release_root/share/doc/mr/mr-macro-reference.pdf" | cut -d ' ' -f 1)"; \
		echo "technical_manual_sha256=$$($(SHA256SUM) "$$release_root/share/doc/mr/mr-technical-manual.pdf" | cut -d ' ' -f 1)"; \
		echo "license_sha256=$$($(SHA256SUM) "$$release_root/share/licenses/mr/TVISION-COPYRIGHT" | cut -d ' ' -f 1)"; \
		echo; \
		cat "$(MR_RELEASE_CHANGED)"; \
	} > "$$manifest"; \
	$(OPENSSL) pkeyutl -sign -rawin -inkey "$(MR_RELEASE_SIGNING_KEY)" -in "$$manifest" -out "$$manifest.sig"; \
	echo "Wrote $$output_directory/$$name.zip"; \
	echo "Wrote $$output_directory/$$name.zip.sha256"; \
	echo "Wrote $$manifest"; \
	echo "Wrote $$manifest.sig"

CONTEXT_ARCHIVE ?= codebase-context.tar.bzip2
CONTEXT_GIT_INFO_NAME ?= CONTEXT_GIT_INFO.txt
CONTEXT_ARCHIVE_ITEMS = \
	.clang-format \
	.clang-tidy \
	.gitignore \
	mr.code-workspace \
	.vscode \
	Makefile \
	README.md \
	generate_about_quotes.sh \
	generate_tvision_help.sh \
	mr-bolt-workflow.sh \
	mr-compiler-temp.sh \
	run_mrmac_v1_suite.sh \
	mr.cpp \
	mr.hlp \
	app \
	config \
	coprocessor \
	dialogs \
	documentation \
	mrmac \
	patches \
	piecetable \
	keymap \
	regression \
	ui \
	tvision

context-tar tar-archives:
	@set -e; \
	rm -f $(CONTEXT_ARCHIVE); \
	tmpdir=$$(mktemp -d "$(TMP_BASE_DIR)/mr-context-archive.XXXXXX"); \
	trap 'rm -rf "$$tmpdir"' EXIT INT TERM HUP; \
	git_info_file="$$tmpdir/$(CONTEXT_GIT_INFO_NAME)"; \
	{ \
		echo "MR / Multi-Edit Revisited Context Archive"; \
		echo; \
		if command -v $(GIT) >/dev/null 2>&1 && [ -d .git ]; then \
			echo "git branch: $$( $(GIT) rev-parse --abbrev-ref HEAD 2>/dev/null || echo unknown )"; \
			echo "git commit: $$( $(GIT) rev-parse HEAD 2>/dev/null || echo unknown )"; \
			echo "git describe: $$( $(GIT) describe --always --dirty --tags 2>/dev/null || echo unknown )"; \
			echo "git last commit: $$( $(GIT) log -1 --oneline 2>/dev/null || echo unknown )"; \
			echo; \
			echo "git status --short:"; \
			$(GIT) status --short 2>/dev/null || true; \
		else \
			echo "Git metadata unavailable in this working tree."; \
			echo "Expected source checkout with .git directory."; \
		fi; \
	} > "$$git_info_file"; \
	items=""; \
	for entry in $(CONTEXT_ARCHIVE_ITEMS); do \
		if [ -e "$$entry" ]; then \
			items="$$items $$entry"; \
		fi; \
	done; \
	if [ -z "$$items" ]; then \
		echo "No context archive inputs found." >&2; \
		exit 1; \
	fi; \
	tar -cjf $(CONTEXT_ARCHIVE) \
		--exclude-vcs \
		--exclude=.codex \
		--exclude=compile_commands.json \
		--exclude=mr \
		--exclude=misc \
		--exclude=tvision/build \
		--exclude='*.o' \
		--exclude='*.a' \
		--exclude='*.so' \
		--exclude='*.tar' \
		--exclude='*.tar.gz' \
		--exclude='*.tar.bzip2' \
		$$items \
		-C "$$tmpdir" $(CONTEXT_GIT_INFO_NAME); \
	echo "Wrote $(CONTEXT_ARCHIVE)"
compile-commands:
	rm -f compile_commands.json
	@if command -v $(BEAR) >/dev/null 2>&1; then \
		$(BEAR) --output compile_commands.json -- make -B -j$(NPROC); \
	else \
		intercept-build --cdb compile_commands.json make -B -j$(NPROC); \
	fi
lint-file:
	@if [ ! -f compile_commands.json ]; then \
		echo "compile_commands.json fehlt. Erst 'make compile-commands' ausführen."; \
		exit 2; \
	fi
	$(CLANG_TIDY) -p . $(LINT_FILE)

# TVision: local subtree source + patch queue.
$(TVISION_LOCAL_PATCH_STAMP): $(TVISION_PATCHES) Makefile
	@set -e; \
	mkdir -p $(dir $(TVISION_LOCAL_PATCH_STAMP)); \
	if [ -n "$(strip $(TVISION_PATCHES))" ]; then \
		for p in $(TVISION_PATCHES); do \
			if $(PATCH) -d $(TVISION_SOURCE_DIR) -p1 -l -R --dry-run < "$$p" >/dev/null 2>&1; then \
				echo "Patch already applied $$p"; \
			elif $(PATCH) -d $(TVISION_SOURCE_DIR) -p1 -l --dry-run < "$$p" >/dev/null 2>&1; then \
				echo "Applying $$p"; \
				$(PATCH) -d $(TVISION_SOURCE_DIR) -p1 -l --forward < "$$p"; \
			else \
				echo "Unable to apply $$p cleanly to $(TVISION_SOURCE_DIR)." >&2; \
				exit 1; \
			fi; \
		done; \
	fi; \
	touch $(TVISION_LOCAL_PATCH_STAMP)

tvision-build: $(TVISION_SOURCE_DIR)/CMakeLists.txt $(TVISION_SOURCE_DIR)/source/CMakeLists.txt $(TVISION_LOCAL_PATCH_STAMP) $(TMP_COMPILER_LAUNCHER)
	@mkdir -p $(TVISION_BUILD_DIR)
	@if [ ! -f $(TVISION_BUILD_DIR)/CMakeCache.txt ] || \
		[ Makefile -nt $(TVISION_BUILD_DIR)/CMakeCache.txt ] || \
		[ $(TVISION_SOURCE_DIR)/CMakeLists.txt -nt $(TVISION_BUILD_DIR)/CMakeCache.txt ] || \
		[ $(TVISION_SOURCE_DIR)/source/CMakeLists.txt -nt $(TVISION_BUILD_DIR)/CMakeCache.txt ] || \
		[ ! -f $(TVISION_TOOLCHAIN_STAMP) ] || \
		[ "$$(cat $(TVISION_TOOLCHAIN_STAMP) 2>/dev/null)" != "$(TVISION_TOOLCHAIN_SIGNATURE)" ]; then \
		$(CMAKE) -S $(TVISION_SOURCE_DIR) -B $(TVISION_BUILD_DIR) $(TVISION_CMAKE_FLAGS) && \
		printf '%s\n' "$(TVISION_TOOLCHAIN_SIGNATURE)" > $(TVISION_TOOLCHAIN_STAMP); \
	fi
	+$(CMAKE) --build $(TVISION_BUILD_DIR) --target tvision

$(TVISION_LIB): tvision-build
	@test -f $(TVISION_LIB)

$(TVHC_BUILD_STAMP): Makefile $(TVISION_SOURCE_DIR)/CMakeLists.txt $(TVISION_SOURCE_DIR)/source/CMakeLists.txt $(TVISION_LOCAL_PATCH_STAMP) $(TMP_COMPILER_LAUNCHER) | $(TVISION_LIB)
	+$(CMAKE) --build $(TVISION_BUILD_DIR) --target tvhc
	@test -x $(TVHC_TOOL)
	@touch $@

pcre2-check:
ifeq ($(MR_HOST_OS),Darwin)
	@$(PKG_CONFIG) --exists libpcre2-8 || { echo "Missing PCRE2 development package." >&2; exit 1; }
else
	@test -f $(PCRE2_LIB)
	@test -f $(PCRE2_HEADER)
	@echo "Using system PCRE2: $(PCRE2_LIB) / $(PCRE2_HEADER)"
endif

update-deps-check:
	@$(PKG_CONFIG) --exists libcurl libarchive openssl || { echo "Missing updater development packages: libcurl, libarchive, or OpenSSL." >&2; exit 1; }

tvision-upstream-init:
	@if ! $(GIT) remote | grep -qx 'tvision-upstream'; then \
		$(GIT) remote add tvision-upstream $(TVISION_UPSTREAM_URL); \
	fi

tvision-upstream-fetch: tvision-upstream-init
	$(GIT) fetch --prune tvision-upstream

tvision-subtree-pull: tvision-upstream-fetch
	$(GIT) subtree pull --prefix=tvision tvision-upstream $(TVISION_UPSTREAM_REF) --squash
	rm -f $(TVISION_LOCAL_PATCH_STAMP)

tvision-apply-patches: $(TVISION_LOCAL_PATCH_STAMP)

tvision-status:
	@echo "== TVision subtree status =="; \
	$(GIT) remote -v | grep tvision-upstream || true; \
	echo; \
	echo "Subtree HEAD:"; \
	$(GIT) log --oneline -n 1 -- tvision || true; \
	echo; \
	echo "Patch queue:"; \
	ls -1 $(TVISION_PATCH_DIR)/*.patch 2>/dev/null || echo "(none)"; \
	echo; \
	echo "Patch stamp:"; \
	if [ -f "$(TVISION_LOCAL_PATCH_STAMP)" ]; then echo "applied ($(TVISION_LOCAL_PATCH_STAMP))"; else echo "not applied"; fi

tvision-sync-safe: tvision-subtree-pull
	$(MAKE) tvision-apply-patches

clean-tvision:
	rm -rf $(TVISION_BUILD_DIR) $(TVISION_LOCAL_PATCH_STAMP)

rebuild-tvision: clean-tvision $(TVISION_LIB)

$(ABOUT_QUOTES_GENERATED): README.md $(ABOUT_QUOTES_GENERATOR)
	@mkdir -p $(dir $@)
	bash $(ABOUT_QUOTES_GENERATOR) README.md $@

$(HELP_MARKDOWN_GENERATED): $(HELP_MARKDOWN_SOURCE) $(HELP_MARKDOWN_GENERATOR)
	@mkdir -p $(dir $@)
	bash $(HELP_MARKDOWN_GENERATOR) $(HELP_MARKDOWN_SOURCE) $@

$(HELP_HYPERTEXT_COMPILED) $(HELP_TOPICS_GENERATED) &: $(HELP_HYPERTEXT_SOURCE) $(HELP_HYPERTEXT_GENERATOR) $(TVHC_BUILD_STAMP)
	bash $(HELP_HYPERTEXT_GENERATOR) $(TVHC_TOOL) $(HELP_HYPERTEXT_SOURCE) $(HELP_HYPERTEXT_COMPILED) $(HELP_TOPICS_GENERATED)

# 1. Dependencies for C compilation
mrmac/mrmac.o: mrmac/mrmac.c mrmac/mrmac.h

# 2. Dependencies for C++ compilation
$(CXX_OBJECTS): | $(ABOUT_QUOTES_GENERATED) $(HELP_MARKDOWN_GENERATED)
$(HELP_CONTEXT_OBJECTS): $(HELP_TOPICS_GENERATED)
# These Bento consumers compile inline edit-window and document accessors.
app/router/MRCommandRouterSearchMultiFileSession.o ui/MRBentoBox/MRBentoBoxEvents.o ui/MRBentoBox/MRGdbTerminalPane.o \
ui/MRBentoHexEditor/MRBentoHexEditor.o ui/MRBentoHexEditor/panes/MRHexPaneWindow.o: \
ui/MREditWindow.hpp ui/MRTextBuffer.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRTextBufferModel.hpp piecetable/MRTextDocument.hpp
app/MREditorApp.o app/MREditorAppMacroRecording.o app/MREditorAppPresentation.o app/MREditorAppStartup.o \
mrmac/ui/conventional/MRVMScreen.o mrmac/ui/conventional/MRVMScreenState.o: mrmac/ui/conventional/MRVMScreenState.hpp
app/MRUpdateInstall.o app/commands/MRExternalCommand.o app/commands/MRLogViewer.o app/services/MRGdbSession.o \
config/settings/MRSettingsCompilerProfiles.o config/settings/MRSettingsPaths.o mrmac/vm/MRVMProcessRuntime.o ui/MRHelpSystem.o: app/utils/MRFileIOUtils.hpp

mr.o: mr.cpp mrmac/MRVM.hpp app/MREditorApp.hpp app/MRPrivilegedFileBroker.hpp app/MRVersion.hpp $(HELP_MARKDOWN_GENERATED)
app/MRPrivilegedFileBroker.o: app/MRPrivilegedFileBroker.cpp app/MRPrivilegedFileBroker.hpp
app/MRUpdate.o: app/MRUpdate.cpp app/MRUpdate.hpp app/MRUpdateInternal.hpp app/MRVersion.hpp coprocessor/MRCoprocessor.hpp ui/MRMenuBar.hpp ui/MRMessageLineController.hpp dialogs/setup/MRSetupCommon.hpp
app/MRUpdateInstall.o: app/MRUpdateInstall.cpp app/MRUpdateInternal.hpp app/MRCommandRouter.hpp app/MRCommands.hpp app/MRVersion.hpp coprocessor/MRCoprocessor.hpp ui/MRMessageLineController.hpp ui/MRSidekickEditor.hpp
app/MRAppState.o: app/MRAppState.cpp app/MRAppState.hpp app/MRCommands.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp ui/MRBentoBox/MRBentoBox.hpp
app/MRCommandRouter.o: app/MRCommandRouter.cpp app/MRCommandRouter.hpp app/MRCommands.hpp app/router/MRCommandRouterGit.hpp app/router/MRCommandRouterPdf.hpp app/router/MRCommandRouterText.hpp dialogs/MRAbout.hpp dialogs/MRFileInformation.hpp dialogs/MRMacroFile.hpp dialogs/setup/MRSetup.hpp dialogs/MRWindowList.hpp mrmac/MRVM.hpp mrmac/mrmac.h mrmac/vm/MRVMHash.hpp mrmac/vm/MRVMRuntimeKv.hpp app/commands/MRExternalCommand.hpp app/commands/MRFileCommands.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRWindowSupport.hpp coprocessor/MRCoprocessor.hpp ui/MRBentoBox/MRBentoBox.hpp
app/MRFunctionKeyBindings.o: app/MRFunctionKeyBindings.cpp app/MRFunctionKeyBindings.hpp app/MRCommandRouter.hpp app/MRCommands.hpp ui/MRBentoBox/MRBentoBox.hpp ui/MREditWindow.hpp ui/MRStatusLine.hpp ui/MRWindowSupport.hpp
app/router/MRCommandRouterGit.o: app/router/MRCommandRouterGit.cpp app/router/MRCommandRouterGit.hpp app/commands/MRExternalCommand.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp ui/MRWindowSupport.hpp coprocessor/MRCoprocessor.hpp
app/router/MRCommandRouterPdf.o: app/router/MRCommandRouterPdf.cpp app/router/MRCommandRouterPdf.hpp app/export/MRPdfTextExporter.hpp app/utils/MRStringUtils.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsStorage.hpp dialogs/MRPdfExportDialog.hpp dialogs/setup/MRSetupCommon.hpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRMessageLineController.hpp ui/MRWindowSupport.hpp
app/router/MRCommandRouterText.o: app/router/MRCommandRouterText.cpp app/router/MRCommandRouterText.hpp app/commands/MRWindowCommands.hpp app/utils/MRStringUtils.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsStorage.hpp dialogs/setup/MRSetupCommon.hpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRFrame.hpp ui/MRMessageLineController.hpp ui/MRWindowSupport.hpp app/MREditorApp.hpp
app/MRMenuFactory.o: app/MRMenuFactory.cpp app/MRMenuFactory.hpp app/MRCommands.hpp ui/MRMenuBar.hpp
app/MRVersion.o: app/MRVersion.cpp app/MRVersion.hpp
app/MRVersion.o: CXXFLAGS += -DMR_BUILD_EPOCH=$(MR_BUILD_EPOCH)
app/MRVersion.o: FORCE
app/MRRuntimeScheduler.o: app/MRRuntimeScheduler.cpp app/MRRuntimeScheduler.hpp mrmac/MRMacroExecutionSession.hpp mrmac/MRMacroRunner.hpp mrmac/MRVM.hpp ui/MRWindowSupport.hpp
app/MRRuntimeTimerSource.o: app/MRRuntimeTimerSource.cpp app/MRRuntimeTimerSource.hpp app/MRRuntimeScheduler.hpp
app/MREditorApp.o: app/MREditorApp.cpp app/MREditorApp.hpp app/MRCommandRouter.hpp app/MRCommands.hpp app/MRFunctionKeyBindings.hpp app/MRDebuggerCommandRoute.hpp app/MRMenuFactory.hpp app/commands/MRFileCommands.hpp app/commands/MRWindowCommands.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsStorage.hpp coprocessor/MRCoprocessor.hpp dialogs/setup/MRSetupCommon.hpp mrmac/MRMacroRunner.hpp mrmac/MRVM.hpp ui/MRBentoBox/MRBentoBox.hpp ui/MRDeskTop.hpp ui/MREditWindow.hpp ui/MRFrame.hpp ui/MRMenuBar.hpp ui/MRMessageLineController.hpp ui/MRPerformancePanel.hpp ui/MRSidekickEditor.hpp ui/MRStatusLine.hpp ui/MRWindowLayout.hpp ui/MRWindowSupport.hpp
app/MREditorAppMacroRecording.o: app/MREditorAppMacroRecording.cpp app/MREditorApp.hpp app/MRCommandRouter.hpp app/MRCommands.hpp app/MRFunctionKeyBindings.hpp app/MRMacroDebuggerCommandRoute.hpp app/MRMenuFactory.hpp app/commands/MRFileCommands.hpp app/commands/MRWindowCommands.hpp app/utils/MRFileIOUtils.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsRuntimeState.hpp dialogs/MRDirtyGating.hpp dialogs/setup/MRSetupCommon.hpp mrmac/MRMacroRunner.hpp mrmac/MRVM.hpp ui/MRDeskTop.hpp ui/MREditWindow.hpp ui/MRFrame.hpp ui/MRHelpSystem.hpp ui/MRMessageLineController.hpp ui/MRSidekickEditor.hpp ui/MRStatusLine.hpp ui/MRWindowLayout.hpp ui/MRWindowSupport.hpp
app/MREditorAppPresentation.o: app/MREditorAppPresentation.cpp app/MREditorApp.hpp app/MRAppState.hpp app/MRCommandRouter.hpp app/MRFunctionKeyBindings.hpp app/MRMacroDebuggerCommandRoute.hpp app/MRMenuFactory.hpp app/MRRuntimeTimerSource.hpp app/commands/MRFileCommands.hpp app/commands/MRWindowCommands.hpp config/settings/MRSettingsRuntime.hpp coprocessor/MRCoprocessor.hpp coprocessor/MRCoprocessorDispatch.hpp dialogs/setup/MRSetupCommon.hpp mrmac/MRMacroRunner.hpp mrmac/MRVM.hpp ui/MRBentoBox/MRBentoBox.hpp ui/MRDeskTop.hpp ui/MREditWindow.hpp ui/MRFrame.hpp ui/MRMenuBar.hpp ui/MRMessageLineController.hpp ui/MRPerformancePanel.hpp ui/MRSidekickEditor.hpp ui/MRStatusLine.hpp ui/MRWindowLayout.hpp ui/MRWindowSupport.hpp
app/MREditorAppStartup.o: app/MREditorAppStartup.cpp app/MREditorApp.hpp app/MRAppState.hpp app/MRCommandRouter.hpp app/MRFunctionKeyBindings.hpp app/MRMenuFactory.hpp app/MRPrivilegedFileBroker.hpp app/MRRuntimeScheduler.hpp app/commands/MRFileCommands.hpp app/commands/MRWindowCommands.hpp app/utils/MRFileIOUtils.hpp config/settings/MRSettingsAssignments.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsRuntimeState.hpp config/settings/MRSettingsStorage.hpp coprocessor/MRCoprocessor.hpp coprocessor/MRCoprocessorDispatch.hpp dialogs/MRDirtyGating.hpp dialogs/setup/MRSetupCommon.hpp mrmac/MRMacroRunner.hpp mrmac/MRVM.hpp ui/MRBentoHexEditor/MRBentoHexEditor.hpp ui/MRDeskTop.hpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRFrame.hpp ui/MRMenuBar.hpp ui/MRMessageLineController.hpp ui/MRSidekickEditor.hpp ui/MRWindowLayout.hpp ui/MRWindowSupport.hpp ui/MRBentoBox/MRBentoBox.hpp
app/MRMacroDebuggerCommandRoute.o: app/MRMacroDebuggerCommandRoute.cpp app/MRMacroDebuggerCommandRoute.hpp app/MRCommands.hpp ui/MRBentoBox/MRBentoBox.hpp ui/MRWindowSupport.hpp
app/MRDebuggerCommandRoute.o: app/MRDebuggerCommandRoute.cpp app/MRDebuggerCommandRoute.hpp app/MRCommands.hpp app/commands/MRExternalCommand.hpp app/commands/MRWindowCommands.hpp app/router/MRCommandRouterSearchMultiFileSession.hpp app/utils/MRStringUtils.hpp config/settings/MRSettingsRuntime.hpp ui/MRBentoBox/MRBentoBox.hpp ui/MREditWindow.hpp ui/MRWindowSupport.hpp
app/services/MRGdbMi.o: app/services/MRGdbMi.cpp app/services/MRGdbMi.hpp
app/services/MRGdbSession.o: app/services/MRGdbSession.cpp app/services/MRGdbSession.hpp app/services/MRGdbMi.hpp coprocessor/MRCoprocessor.hpp
dialogs/MRAbout.o: dialogs/MRAbout.cpp dialogs/MRAbout.hpp app/MRVersion.hpp $(ABOUT_QUOTES_GENERATED)
dialogs/MRDirtyGating.o: dialogs/MRDirtyGating.cpp dialogs/MRDirtyGating.hpp dialogs/setup/MRSetupCommon.hpp
dialogs/MRColorSetup.o: dialogs/MRColorSetup.cpp dialogs/setup/MRSetup.hpp dialogs/setup/MRSetupCommon.hpp app/MRCommands.hpp
dialogs/MRFileInformation.o: dialogs/MRFileInformation.cpp dialogs/MRFileInformation.hpp app/MRCommands.hpp coprocessor/MRPerformance.hpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRTextBuffer.hpp ui/MRWindowSupport.hpp coprocessor/MRCoprocessor.hpp
dialogs/MRMacroFile.o: dialogs/MRMacroFile.cpp dialogs/MRMacroFile.hpp mrmac/MRMacroRunner.hpp
dialogs/MRAcquireDialog.o: dialogs/MRAcquireDialog.cpp dialogs/MRAcquireDialog.hpp app/commands/MRFileCommands.hpp app/commands/MRWindowCommands.hpp config/settings/MRSettingsRuntime.hpp dialogs/setup/MRSetupCommon.hpp ui/widgets/MRDropList.hpp
dialogs/extensions/MRFileExtensionEditorSettings.o: dialogs/extensions/MRFileExtensionEditorSettings.cpp dialogs/extensions/MRFileExtensionEditorSettingsInternal.hpp ui/widgets/MRNumericSlider.hpp dialogs/setup/MRSetupCommon.hpp
dialogs/extensions/MRFileExtensionProfileDrafts.o: dialogs/extensions/MRFileExtensionProfileDrafts.cpp dialogs/extensions/MRFileExtensionProfileDrafts.hpp dialogs/extensions/MRFileExtensionEditorSettingsInternal.hpp dialogs/setup/MRSetup.hpp config/settings/MRSettingsRuntime.hpp app/MREditorApp.hpp
dialogs/extensions/MRFileExtensionProfileSelection.o: dialogs/extensions/MRFileExtensionProfileSelection.cpp dialogs/extensions/MRFileExtensionProfileDrafts.hpp app/commands/MRWindowCommands.hpp app/utils/MRStringUtils.hpp ui/MREditWindow.hpp
dialogs/setup/MRSetupCommon.o: dialogs/setup/MRSetupCommon.cpp dialogs/setup/MRSetupCommon.hpp config/settings/MRSettingsRuntime.hpp ui/widgets/MRScopedHistoryUI.hpp ui/MRWindowSupport.hpp ui/MRFrame.hpp keymap/MRKeymapContext.hpp
dialogs/setup/MRSetup.o: dialogs/setup/MRSetup.cpp dialogs/setup/MRSetup.hpp dialogs/setup/MRSetupCommon.hpp app/MRCommands.hpp app/MREditorApp.hpp config/settings/MRSettingsRuntime.hpp ui/widgets/MRScopedHistoryUI.hpp ui/MRWindowSupport.hpp
dialogs/setup/MRSetupBackups.o: dialogs/setup/MRSetupBackups.cpp dialogs/setup/MRSetupSections.hpp dialogs/setup/MRSetupCommon.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsStorage.hpp ui/widgets/MRNumericSlider.hpp ui/MRMessageLineController.hpp
dialogs/setup/MRSetupLiveLogs.o: dialogs/setup/MRSetupLiveLogs.cpp dialogs/setup/MRSetupSections.hpp dialogs/setup/MRSetupCommon.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsStorage.hpp ui/MREditWindow.hpp ui/MRMessageLineController.hpp
dialogs/setup/MRSetupPaths.o: dialogs/setup/MRSetupPaths.cpp dialogs/setup/MRSetupSections.hpp dialogs/setup/MRSetupCommon.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsStorage.hpp ui/widgets/MRNumericSlider.hpp ui/MRMessageLineController.hpp
dialogs/setup/MRSetupSections.o: dialogs/setup/MRSetupSections.cpp dialogs/setup/MRSetupSections.hpp dialogs/setup/MRSetupCommon.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsStorage.hpp ui/MRMessageLineController.hpp
dialogs/setup/MRSetupUserInterface.o: dialogs/setup/MRSetupUserInterface.cpp dialogs/setup/MRSetupSections.hpp dialogs/setup/MRSetupCommon.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsStorage.hpp ui/widgets/MRNumericSlider.hpp ui/widgets/MRSpinner.hpp ui/MRMessageLineController.hpp
dialogs/MRWindowList.o: dialogs/MRWindowList.cpp dialogs/MRWindowList.hpp app/commands/MRWindowCommands.hpp ui/MRDesktopWindow.hpp ui/MREditWindow.hpp ui/MRWindowSupport.hpp
ui/MRWindowLayout.o: ui/MRWindowLayout.cpp ui/MRWindowLayout.hpp ui/MRDesktopWindow.hpp ui/MREditWindow.hpp app/commands/MRWindowCommands.hpp
ui/MRFileEditor/MRFileEditor.o: ui/MRFileEditor/MRFileEditor.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MRFileEditor/MRFEBlockOps.hpp ui/MRFileEditor/MRMiniMap.hpp ui/MRFileEditor/MRTextFormatting.hpp ui/MRFileEditor/MRTextViewport.hpp outline/MROutlineFoldProducer.hpp
ui/MRFileEditor/MRFileEditorClipboard.o: ui/MRFileEditor/MRFileEditorClipboard.cpp ui/MRFileEditor/MRFileEditor.hpp
app/utils/MRFileIOUtils.o ui/MRFileEditor/MRFileEditorSave.o: app/utils/MRFileIOUtils.hpp
ui/MRFileEditor/MRFileEditorSave.o: ui/MRFileEditor/MRFileEditorSave.cpp piecetable/MRTextDocument.hpp ui/MRFileEditor/MRFileEditor.hpp app/MRPrivilegedFileBroker.hpp config/settings/MRSettingsStorage.hpp
ui/MRFileEditor/MRFileEditorMarkers.o: ui/MRFileEditor/MRFileEditorMarkers.cpp ui/MRFileEditor/MRFileEditor.hpp
ui/MRFileEditor/MRFileEditorFoldAnalysis.o: ui/MRFileEditor/MRFileEditorFoldAnalysis.cpp ui/MRFileEditor/MRFileEditorFoldAnalysis.hpp ui/MRFileEditor/MRFoldWarmupPayload.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRSyntaxBasic.hpp
ui/MRFileEditor/MRFileEditorFoldSelection.o: ui/MRFileEditor/MRFileEditorFoldSelection.cpp ui/MRFileEditor/MRFileEditorFoldAnalysis.hpp ui/MRFileEditor/MRFoldWarmupPayload.hpp ui/MRSyntaxBasic.hpp
ui/MRFileEditor/MRFileEditorFoldCodeRules.o: ui/MRFileEditor/MRFileEditorFoldCodeRules.cpp ui/MRFileEditor/MRFileEditorFoldAnalysis.hpp ui/MRFileEditor/MRFoldWarmupPayload.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRSyntaxBasic.hpp
ui/MRFileEditor/MRFileEditorFoldStructuralRules.o: ui/MRFileEditor/MRFileEditorFoldStructuralRules.cpp ui/MRFileEditor/MRFileEditorFoldAnalysis.hpp ui/MRFileEditor/MRFoldWarmupPayload.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRSyntaxBasic.hpp
ui/MRFileEditor/MRFileEditorFoldWarmup.o: ui/MRFileEditor/MRFileEditorFoldWarmup.cpp ui/MRFileEditor/MRFileEditorFoldAnalysis.hpp ui/MRFileEditor/MRFoldWarmupPayload.hpp ui/MRFileEditor/MRFileEditor.hpp outline/MROutlineFoldProducer.hpp
ui/MRFileEditor/MRFileEditorFoldCanonicalContext.o: ui/MRFileEditor/MRFileEditorFoldCanonicalContext.cpp ui/MRFileEditor/MRFoldWarmupPayload.hpp ui/MRFileEditor/MRFileEditor.hpp
ui/MRFileEditor/MRFileEditorFoldResultAdoption.o: ui/MRFileEditor/MRFileEditorFoldResultAdoption.cpp ui/MRFileEditor/MRFoldWarmupPayload.hpp ui/MRFileEditor/MRFileEditor.hpp
ui/MRFileEditor/MRFileEditorFoldLevelOperation.o: ui/MRFileEditor/MRFileEditorFoldLevelOperation.cpp ui/MRFileEditor/MRFileEditor.hpp
ui/MRFileEditor/MRFileEditorFoldWorker.o: ui/MRFileEditor/MRFileEditorFoldWorker.cpp ui/MRFileEditor/MRFileEditor.hpp
ui/MRFileEditor/MRFileEditorLineWarmup.o: ui/MRFileEditor/MRFileEditorLineWarmup.cpp ui/MRFileEditor/MRFileEditor.hpp coprocessor/MRCoprocessor.hpp piecetable/MRTextDocument.hpp
ui/MRFileEditor/MRFileEditorNavigation.o: ui/MRFileEditor/MRFileEditorNavigation.cpp ui/MRFileEditor/MRFileEditor.hpp
ui/MRFileEditor/MRFileEditorFormatting.o: ui/MRFileEditor/MRFileEditorFormatting.cpp ui/MRFileEditor/MRFileEditor.hpp config/settings/MRSettingsStorage.hpp
ui/MRFileEditor/MRFileEditorTextEditing.o: ui/MRFileEditor/MRFileEditorTextEditing.cpp ui/MRFileEditor/MRFileEditor.hpp
ui/MRFileEditor/MRFileEditorEvents.o: ui/MRFileEditor/MRFileEditorEvents.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MREditWindow.hpp app/MREditorApp.hpp
ui/MRFileEditor/MRFileEditorMouse.o: ui/MRFileEditor/MRFileEditorMouse.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MREditWindow.hpp app/MREditorApp.hpp
ui/MRFileEditor/MRFileEditorBlockDrag.o: ui/MRFileEditor/MRFileEditorBlockDrag.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MREditWindow.hpp app/MREditorApp.hpp
ui/MREditWindowBlock.o: ui/MREditWindowBlock.cpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRFileEditor/MRFEBlockOps.hpp
ui/MRFileEditor/MRFileEditorViewState.o: ui/MRFileEditor/MRFileEditorViewState.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MREditWindow.hpp
ui/MRFileEditor/MRFEBlockOps.o: ui/MRFileEditor/MRFEBlockOps.cpp ui/MRFileEditor/MRFEBlockOps.hpp ui/MRFileEditor/MRFileEditor.hpp piecetable/MRTextDocument.hpp piecetable/MRTextDocumentLineIndex.hpp
ui/MRFileEditor/MRFEBlockIndent.o: ui/MRFileEditor/MRFEBlockIndent.cpp ui/MRFileEditor/MRFEBlockOps.hpp ui/MRFileEditor/MRFileEditor.hpp
ui/MRFileEditor/MRFileEditorIndent.o: ui/MRFileEditor/MRFileEditorIndent.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MRFileEditor/MRMiniMap.hpp ui/MRFileEditor/MRTextFormatting.hpp ui/MRFileEditor/MRTextViewport.hpp ui/MRSyntaxBasic.hpp
ui/MRFileEditor/MRFileEditorSyntaxDrawing.o: ui/MRFileEditor/MRFileEditorSyntaxDrawing.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MREditWindow.hpp
ui/MRFileEditor/MRFileEditorCommitSync.o: ui/MRFileEditor/MRFileEditorCommitSync.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MRFileEditor/MRMiniMap.hpp app/MRCommands.hpp
ui/MRFileEditor/MRFileEditorSyntaxWarmup.o: ui/MRFileEditor/MRFileEditorSyntaxWarmup.cpp ui/MRFileEditor/MRFileEditor.hpp coprocessor/MRCoprocessor.hpp derivedstate/MRSyntaxDerivedState.hpp piecetable/MRTextDocument.hpp
ui/MRFileEditor/MRFileEditorWarmup.o: ui/MRFileEditor/MRFileEditorWarmup.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MRFileEditor/MRMiniMap.hpp ui/MRFileEditor/MRTextFormatting.hpp ui/MRFileEditor/MRTextViewport.hpp
ui/MRFileEditor/MRFileEditorWidthWarmup.o: ui/MRFileEditor/MRFileEditorWidthWarmup.cpp ui/MRFileEditor/MRFileEditor.hpp coprocessor/MRCoprocessor.hpp piecetable/MRTextDocument.hpp config/settings/MRSettingsRuntime.hpp
ui/MRFileEditor/MRFileEditorViewport.o: ui/MRFileEditor/MRFileEditorViewport.cpp ui/MRFileEditor/MRFileEditor.hpp ui/MRFileEditor/MRMiniMap.hpp ui/MRFileEditor/MRTextFormatting.hpp ui/MRFileEditor/MRTextViewport.hpp
ui/MRFileEditor/MRMiniMap.o: ui/MRFileEditor/MRMiniMap.cpp ui/MRFileEditor/MRMiniMap.hpp piecetable/MRTextDocument.hpp config/settings/MRSettingsRuntime.hpp coprocessor/MRCoprocessor.hpp
ui/MRFileEditor/MRMiniMapOverlay.o: ui/MRFileEditor/MRMiniMapOverlay.cpp ui/MRFileEditor/MRMiniMap.hpp piecetable/MRTextDocument.hpp config/settings/MRSettingsRuntime.hpp coprocessor/MRCoprocessor.hpp
ui/MRFileEditor/MRTextFormatting.o: ui/MRFileEditor/MRTextFormatting.cpp ui/MRFileEditor/MRTextFormatting.hpp config/settings/MRSettingsRuntime.hpp
ui/MRFileEditor/MRTextViewport.o: ui/MRFileEditor/MRTextViewport.cpp ui/MRFileEditor/MRTextViewport.hpp config/settings/MRSettingsRuntime.hpp
ui/MRMenuBar.o: ui/MRMenuBar.cpp ui/MRMenuBar.hpp ui/MRMenuBarDrawingInternal.hpp ui/MRMessageLineController.hpp ui/MRBentoBox/MRBentoBox.hpp
ui/MRMenuBarDrawing.o: ui/MRMenuBarDrawing.cpp ui/MRMenuBar.hpp ui/MRMenuBarDrawingInternal.hpp ui/MRMessageLineController.hpp ui/widgets/MRNumericSlider.hpp
ui/MRMessageLineController.o: ui/MRMessageLineController.cpp ui/MRMessageLineController.hpp ui/MRMenuBar.hpp ui/MRStatusLine.hpp config/settings/MRSettingsRuntime.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMValue.hpp
ui/widgets/MRScopedHistoryUI.o: ui/widgets/MRScopedHistoryUI.cpp ui/widgets/MRScopedHistoryUI.hpp dialogs/MRAcquireDialog.hpp config/settings/MRSettingsRuntime.hpp ui/MRFrame.hpp ui/widgets/MRDropList.hpp
ui/widgets/MRNumericSlider.o: ui/widgets/MRNumericSlider.cpp ui/widgets/MRNumericSlider.hpp config/settings/MRSettingsRuntime.hpp
ui/widgets/MRSpinner.o: ui/widgets/MRSpinner.cpp ui/widgets/MRSpinner.hpp config/settings/MRSettingsRuntime.hpp
mrmac/ui/modeless/MRMacroModelessUi.o: mrmac/ui/modeless/MRMacroModelessUi.cpp mrmac/ui/modeless/MRMacroModelessUi.hpp mrmac/ui/modeless/MRMacroModelessCanvas.hpp mrmac/MRVM.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp dialogs/MRWindowList.hpp dialogs/setup/MRSetupCommon.hpp ui/MRDesktopWindow.hpp
mrmac/ui/modeless/MRMacroModelessCanvas.o: mrmac/ui/modeless/MRMacroModelessCanvas.cpp mrmac/ui/modeless/MRMacroModelessCanvas.hpp mrmac/ui/modeless/MRMacroModelessUi.hpp mrmac/MRVM.hpp
mrmac/MRMacroExecutionSession.o: mrmac/MRMacroExecutionSession.cpp mrmac/MRMacroExecutionSession.hpp ui/MRWindowSupport.hpp
mrmac/MRMacroRunner.o: mrmac/MRMacroRunner.cpp mrmac/MRMacroRunner.hpp mrmac/MRMacroExecutionSession.hpp mrmac/mrmac.h mrmac/MRVM.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp ui/MRWindowSupport.hpp coprocessor/MRCoprocessor.hpp
app/commands/MRBentoWorkspaceCodec.o: app/commands/MRBentoWorkspaceCodec.cpp app/commands/MRBentoWorkspaceCodec.hpp ui/MRBentoBox/MRBentoBox.hpp ui/MRBentoBox/MRBentoBoxRoleSupport.hpp
app/commands/MRWindowCommands.o: app/commands/MRWindowCommands.cpp app/commands/MRWindowCommands.hpp app/commands/MRBentoWorkspaceCodec.hpp app/commands/MRFileCommands.hpp config/settings/MRSettingsRuntime.hpp coprocessor/MRPerformance.hpp ui/MRDesktopWindow.hpp ui/MREditWindow.hpp ui/MRWindowSupport.hpp ui/MRMessageLineController.hpp ui/MRBentoBox/MRBentoBox.hpp
config/settings/MRSettingsRuntimeState.o: config/settings/MRSettingsRuntimeState.cpp config/settings/MRSettingsRuntimeState.hpp config/settings/MRSettingsHistory.hpp config/settings/MRSettingsRuntime.hpp
config/settings/MRSettingsHeroMessages.o: config/settings/MRSettingsHeroMessages.cpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsRuntimeState.hpp ui/MRMessageLineController.hpp
config/settings/MRSettingsStructuredStorage.o: config/settings/MRSettingsStructuredStorage.cpp config/settings/MRSettingsRuntimeState.hpp config/settings/MRSettingsEditSetup.hpp config/settings/MRSettingsRuntime.hpp keymap/MRKeymapProfile.hpp
config/settings/MRSettingsHistory.o: config/settings/MRSettingsHistory.cpp config/settings/MRSettingsHistory.hpp config/settings/MRSettingsRuntimeState.hpp config/settings/MRSettingsRuntime.hpp
config/settings/MRSettingsThemesProfiles.o: config/settings/MRSettingsThemesProfiles.cpp config/settings/MRSettingsThemesProfiles.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsRuntimeState.hpp config/settings/MRSettingsHistory.hpp
config/settings/MRSettingsEditSetup.o: config/settings/MRSettingsEditSetup.cpp config/settings/MRSettingsEditSetup.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsRuntimeState.hpp config/settings/MRSettingsThemesProfiles.hpp
config/settings/MRSettingsAssignments.o: config/settings/MRSettingsAssignments.cpp config/settings/MRSettingsAssignments.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsRuntimeState.hpp config/settings/MRSettingsHistory.hpp config/settings/MRSettingsEditSetup.hpp config/settings/MRSettingsSnapshotIO.hpp config/settings/MRSettingsThemesProfiles.hpp
config/settings/MRSettingsEditFormat.o config/settings/MRSettingsEditProfiles.o: config/settings/MRSettingsEditSetup.hpp
config/settings/MRSettingsAssignmentParsing.o config/settings/MRSettingsSnapshotAssignments.o: config/settings/MRSettingsAssignments.hpp config/settings/MRSettingsEditSetup.hpp config/settings/MRSettingsSnapshotIO.hpp
config/settings/MRSettingsSnapshotIO.o: config/settings/MRSettingsSnapshotIO.cpp config/settings/MRSettingsSnapshotIO.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsRuntimeState.hpp config/settings/MRSettingsHistory.hpp config/settings/MRSettingsThemesProfiles.hpp config/settings/MRSettingsEditSetup.hpp config/settings/MRSettingsStorage.hpp config/settings/MRSettingsSourceModel.hpp
config/settings/MRSettingsSourceModel.o: config/settings/MRSettingsSourceModel.cpp config/settings/MRSettingsSourceModel.hpp config/settings/MRSettingsRuntime.hpp
config/settings/MRSettingsNormalize.o: config/settings/MRSettingsNormalize.cpp config/settings/MRSettingsNormalize.hpp config/settings/MRSettingsAssignments.hpp config/settings/MRSettingsStorage.hpp config/settings/MRSettingsSnapshotIO.hpp config/settings/MRSettingsSourceModel.hpp
config/settings/MRSettingsRuntime.o: config/settings/MRSettingsRuntime.cpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsRuntimeState.hpp config/settings/MRSettingsHistory.hpp config/settings/MRSettingsStorage.hpp config/settings/MRSettingsThemesProfiles.hpp config/settings/MRSettingsEditSetup.hpp config/settings/MRSettingsSnapshotIO.hpp config/settings/MRSettingsSourceModel.hpp config/settings/MRSettingsAssignments.hpp
config/settings/MRSettingsStorage.o: config/settings/MRSettingsStorage.cpp config/settings/MRSettingsStorage.hpp config/settings/MRSettingsRuntime.hpp
app/commands/MRExternalCommand.o: app/commands/MRExternalCommand.cpp app/commands/MRExternalCommand.hpp config/settings/MRSettingsRuntime.hpp coprocessor/MRCoprocessor.hpp
app/commands/MRBuildCommands.o: app/commands/MRBuildCommands.cpp app/commands/MRBuildCommands.hpp app/MRDebuggerCommandRoute.hpp ui/MREditWindow.hpp ui/MRWindowSupport.hpp coprocessor/MRCoprocessor.hpp
coprocessor/MRPerformance.o: coprocessor/MRPerformance.cpp coprocessor/MRPerformance.hpp coprocessor/MRCoprocessor.hpp
coprocessor/MRCoprocessorDispatch.o: coprocessor/MRCoprocessorDispatch.cpp coprocessor/MRCoprocessorDispatch.hpp coprocessor/MRCoprocessorBentoDispatch.hpp coprocessor/MRPerformance.hpp app/commands/MRWindowCommands.hpp app/router/MRCommandRouterGit.hpp app/services/MRGdbSession.hpp app/services/MRGdbMi.hpp ui/MREditWindow.hpp ui/MRBentoBox/MRBentoBox.hpp ui/MRBentoHexEditor/panes/MRHexPaneWindow.hpp ui/MRIndicator.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRWindowSupport.hpp coprocessor/MRCoprocessor.hpp mrmac/MRMacroExecutionSession.hpp
coprocessor/MRCoprocessorBentoDispatch.o: coprocessor/MRCoprocessorBentoDispatch.cpp coprocessor/MRCoprocessorBentoDispatch.hpp coprocessor/MRCoprocessor.hpp coprocessor/MRPerformance.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp ui/MRBentoBox/MRBentoBox.hpp ui/MRWindowSupport.hpp
mrmac/MRVM.o: mrmac/MRVM.cpp mrmac/MRVM.hpp mrmac/MRVMDebugSession.hpp mrmac/vm/MRVMExecSessions.hpp mrmac/ui/conventional/MRVMDeferredUi.hpp mrmac/ui/conventional/MRVMEditor.hpp mrmac/vm/MRVMHash.hpp mrmac/ui/conventional/MRVMMacroDialogRuntime.hpp mrmac/ui/modeless/MRVMMacroModelessProcedures.hpp mrmac/vm/MRVMMacroSpecRuntime.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp mrmac/vm/MRVMRuntimeCatalog.hpp mrmac/vm/MRVMRuntimeGlobals.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMSettings.hpp mrmac/ui/conventional/MRVMScreen.hpp mrmac/mrmac.h dialogs/MRWindowList.hpp ui/MRWindowSupport.hpp ui/MREditWindow.hpp ui/MRTextBuffer.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRTextBufferModel.hpp ui/MRSyntax.hpp piecetable/MRTextDocument.hpp
mrmac/vm/MRVMDebugExecution.o: mrmac/vm/MRVMDebugExecution.cpp mrmac/MRVM.hpp mrmac/MRVMDebugSession.hpp mrmac/vm/MRVMDebugExecution.hpp mrmac/vm/MRVMExecSessions.hpp mrmac/vm/MRVMMacroSpecRuntime.hpp mrmac/vm/MRVMRuntimeCatalog.hpp mrmac/vm/MRVMRuntimeDebugger.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp mrmac/mrmac.h
mrmac/vm/MRVMRuntimeState.o: mrmac/vm/MRVMRuntimeState.cpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMValue.hpp mrmac/mrmac.h
mrmac/vm/procedures/MRVMConfigurationProcedures.o: mrmac/vm/procedures/MRVMConfigurationProcedures.cpp mrmac/MRVM.hpp mrmac/vm/MRVMProcedureExecution.hpp mrmac/vm/MRVMExecSessions.hpp mrmac/ui/conventional/MRVMDeferredUi.hpp mrmac/ui/conventional/MRVMEditor.hpp mrmac/ui/conventional/MRVMMacroDialogRuntime.hpp mrmac/ui/modeless/MRVMMacroModelessProcedures.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp mrmac/vm/MRVMProcedureCatalog.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMSettings.hpp mrmac/vm/MRVMValue.hpp mrmac/mrmac.h
mrmac/vm/procedures/MRVMEditorProcedures.o: mrmac/vm/procedures/MRVMEditorProcedures.cpp mrmac/MRVM.hpp mrmac/vm/MRVMProcedureExecution.hpp mrmac/ui/conventional/MRVMDeferredUi.hpp mrmac/ui/conventional/MRVMEditor.hpp mrmac/vm/MRVMProcedureCatalog.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMValue.hpp mrmac/mrmac.h
mrmac/vm/procedures/MRVMProcedureExecution.o: mrmac/vm/procedures/MRVMProcedureExecution.cpp mrmac/MRVM.hpp mrmac/vm/MRVMBytecodeExecution.hpp mrmac/vm/MRVMProcedureCatalog.hpp mrmac/vm/MRVMProcedureExecution.hpp
mrmac/vm/procedures/MRVMMacroProcedures.o: mrmac/vm/procedures/MRVMMacroProcedures.cpp mrmac/MRVM.hpp mrmac/vm/MRVMBytecodeExecution.hpp mrmac/vm/MRVMDebugExecution.hpp mrmac/vm/MRVMProcedureExecution.hpp mrmac/vm/MRVMMacroSpecRuntime.hpp mrmac/vm/MRVMProcedureCatalog.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp mrmac/mrmac.h
mrmac/vm/procedures/MRVMRuntimeProcedures.o: mrmac/vm/procedures/MRVMRuntimeProcedures.cpp mrmac/MRVM.hpp mrmac/vm/MRVMDelayRuntime.hpp mrmac/vm/MRVMProcedureExecution.hpp mrmac/vm/MRVMKeymapRuntime.hpp mrmac/vm/MRVMProcedureCatalog.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp mrmac/mrmac.h
mrmac/vm/MRVMDelayRuntime.o: mrmac/vm/MRVMDelayRuntime.cpp mrmac/vm/MRVMDelayRuntime.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/MRVM.hpp mrmac/vm/MRVMRuntimeState.hpp
mrmac/MRVMDebugSession.o: mrmac/MRVMDebugSession.cpp mrmac/MRVMDebugSession.hpp mrmac/MRVM.hpp mrmac/MRMacroExecutionSession.hpp mrmac/vm/MRVMDebugExecution.hpp mrmac/vm/MRVMRuntimeCatalog.hpp mrmac/vm/MRVMRuntimeDebugger.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp
mrmac/vm/MRVMProfile.o: mrmac/vm/MRVMProfile.cpp mrmac/vm/MRVMProfile.hpp mrmac/mrmac.h
mrmac/ui/conventional/MRVMDeferredUi.o: mrmac/ui/conventional/MRVMDeferredUi.cpp mrmac/ui/conventional/MRVMDeferredUi.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp
mrmac/ui/conventional/MRVMEditorOperations.o: mrmac/ui/conventional/MRVMEditorOperations.cpp mrmac/ui/conventional/MRVMEditor.hpp mrmac/ui/conventional/MRVMScreen.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp app/commands/MRWindowCommands.hpp config/settings/MRSettingsRuntime.hpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRWindowSupport.hpp
mrmac/ui/conventional/MRVMEditor.o: mrmac/ui/conventional/MRVMEditor.cpp mrmac/ui/conventional/MRVMEditor.hpp mrmac/ui/conventional/MRVMScreen.hpp mrmac/vm/MRVMProcessRuntime.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/MRVM.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp
mrmac/ui/conventional/MRVMEditorState.o: mrmac/ui/conventional/MRVMEditorState.cpp mrmac/ui/conventional/MRVMEditor.hpp mrmac/ui/conventional/MRVMScreen.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp app/commands/MRWindowCommands.hpp config/settings/MRSettingsRuntime.hpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRWindowSupport.hpp
mrmac/vm/MRVMBytecodeExecution.o: mrmac/vm/MRVMBytecodeExecution.cpp mrmac/vm/MRVMBytecodeExecution.hpp mrmac/vm/MRVMDelayRuntime.hpp mrmac/vm/MRVMExecSessions.hpp mrmac/vm/MRVMHash.hpp mrmac/vm/MRVMIntrinsics.hpp mrmac/vm/MRVMProcedureCatalog.hpp mrmac/vm/MRVMProcedureExecution.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMSystemVariables.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp mrmac/mrmac.h app/utils/MRConstants.hpp
mrmac/vm/MRVMExecutionRuntime.o: mrmac/vm/MRVMExecutionRuntime.cpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp mrmac/mrmac.h
mrmac/vm/MRVMExecSessions.o: mrmac/vm/MRVMExecSessions.cpp mrmac/vm/MRVMExecSessions.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMHash.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp mrmac/MRMacroExecutionSession.hpp mrmac/mrmac.h
mrmac/vm/MRVMHash.o: mrmac/vm/MRVMHash.cpp mrmac/vm/MRVMHash.hpp mrmac/MRVM.hpp
mrmac/vm/MRVMIntrinsics.o: mrmac/vm/MRVMIntrinsics.cpp mrmac/vm/MRVMIntrinsics.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMRuntimeCatalog.hpp mrmac/vm/MRVMHash.hpp mrmac/vm/MRVMProcessRuntime.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp mrmac/ui/conventional/MRVMMacroDialogRuntime.hpp mrmac/ui/modeless/MRVMMacroModelessProcedures.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp ui/MREditWindow.hpp ui/MRWindowSupport.hpp
mrmac/vm/MRVMKeymapRuntime.o: mrmac/vm/MRVMKeymapRuntime.cpp mrmac/vm/MRVMKeymapRuntime.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp mrmac/mrmac.h
mrmac/ui/conventional/MRVMMacroDialogRuntime.o: mrmac/ui/conventional/MRVMMacroDialogRuntime.cpp mrmac/ui/conventional/MRVMMacroDialogRuntime.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp mrmac/ui/conventional/MRVMScreen.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp dialogs/setup/MRSetupCommon.hpp ui/MRWindowSupport.hpp
mrmac/vm/MRVMMacroLoading.o: mrmac/vm/MRVMMacroLoading.cpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMExecSessions.hpp mrmac/vm/MRVMKeymapRuntime.hpp mrmac/vm/MRVMProfile.hpp mrmac/vm/MRVMRuntimeDebugger.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/MRVM.hpp mrmac/mrmac.h app/MRRuntimeScheduler.hpp app/utils/MRFileIOUtils.hpp
mrmac/vm/MRVMMacroRuntime.o: mrmac/vm/MRVMMacroRuntime.cpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMExecSessions.hpp mrmac/vm/MRVMHash.hpp mrmac/vm/MRVMKeymapRuntime.hpp mrmac/vm/MRVMMacroSpecRuntime.hpp mrmac/vm/MRVMProcessRuntime.hpp mrmac/vm/MRVMRuntimeCatalog.hpp mrmac/vm/MRVMRuntimeGlobals.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp mrmac/MRMacroRunner.hpp mrmac/ui/modeless/MRMacroModelessUi.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp app/MRCommandRouter.hpp app/MRRuntimeScheduler.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp ui/MRWindowSupport.hpp
mrmac/ui/modeless/MRVMMacroModelessProcedures.o: mrmac/ui/modeless/MRVMMacroModelessProcedures.cpp mrmac/ui/modeless/MRVMMacroModelessProcedures.hpp mrmac/ui/conventional/MRVMMacroDialogRuntime.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp mrmac/vm/MRVMValue.hpp mrmac/ui/modeless/MRMacroModelessUi.hpp mrmac/MRVM.hpp
mrmac/vm/MRVMMacroSpecRuntime.o: mrmac/vm/MRVMMacroSpecRuntime.cpp mrmac/vm/MRVMMacroSpecRuntime.hpp mrmac/vm/MRVMValue.hpp app/utils/MRStringUtils.hpp
mrmac/ui/modeless/MRVMModelessUiStorage.o: mrmac/ui/modeless/MRVMModelessUiStorage.cpp mrmac/ui/modeless/MRVMModelessUiStorage.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMHash.hpp mrmac/MRVM.hpp mrmac/ui/modeless/MRMacroModelessUi.hpp mrmac/mrmac.h
mrmac/ui/modeless/MRVMModelessUiRuntime.o: mrmac/ui/modeless/MRVMModelessUiRuntime.cpp mrmac/ui/modeless/MRVMModelessUiStorage.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp mrmac/MRVM.hpp
mrmac/ui/modeless/MRVMModelessWindowRuntime.o: mrmac/ui/modeless/MRVMModelessWindowRuntime.cpp mrmac/ui/modeless/MRVMModelessUiStorage.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp mrmac/MRVM.hpp
mrmac/ui/modeless/MRMacroModelessControls.o: mrmac/ui/modeless/MRMacroModelessControls.cpp mrmac/ui/modeless/MRMacroModelessControls.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp ui/widgets/MRNumericSlider.hpp
mrmac/ui/modeless/MRMacroUiCollections.o: mrmac/ui/modeless/MRMacroUiCollections.cpp mrmac/ui/modeless/MRMacroModelessControls.hpp mrmac/ui/modeless/MRVMModelessUiRuntime.hpp
mrmac/vm/MRVMProcessRuntime.o: mrmac/vm/MRVMProcessRuntime.cpp mrmac/vm/MRVMProcessRuntime.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp app/utils/MRStringUtils.hpp
mrmac/vm/MRVMProcedureCatalog.o: mrmac/vm/MRVMProcedureCatalog.cpp mrmac/vm/MRVMProcedureCatalog.hpp
mrmac/vm/MRVMRuntimeCatalog.o: mrmac/vm/MRVMRuntimeCatalog.cpp mrmac/vm/MRVMRuntimeCatalog.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMHash.hpp mrmac/vm/MRVMProfile.hpp mrmac/MRVM.hpp app/MRRuntimeScheduler.hpp mrmac/mrmac.h
mrmac/vm/MRVMRuntimeGlobals.o: mrmac/vm/MRVMRuntimeGlobals.cpp mrmac/vm/MRVMRuntimeGlobals.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMHash.hpp mrmac/MRVM.hpp mrmac/mrmac.h
mrmac/vm/MRVMRuntimeKv.o: mrmac/vm/MRVMRuntimeKv.cpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMHash.hpp mrmac/MRVM.hpp mrmac/mrmac.h
mrmac/ui/conventional/MRVMUiStateRuntime.o: mrmac/ui/conventional/MRVMUiStateRuntime.cpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMRuntimeGlobals.hpp mrmac/vm/MRVMRuntimeCatalog.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp mrmac/mrmac.h
mrmac/vm/MRVMSystemVariables.o: mrmac/vm/MRVMSystemVariables.cpp mrmac/vm/MRVMSystemVariables.hpp mrmac/vm/MRVMRuntimeInternal.hpp mrmac/vm/MRVMRuntimeCatalog.hpp mrmac/vm/MRVMRuntimeState.hpp mrmac/vm/MRVMValue.hpp mrmac/MRVM.hpp config/settings/MRSettingsRuntime.hpp ui/MREditWindow.hpp ui/MRWindowSupport.hpp
mrmac/vm/MRVMSettings.o: mrmac/vm/MRVMSettings.cpp mrmac/vm/MRVMSettings.hpp mrmac/MRVM.hpp config/settings/MRSettingsRuntime.hpp config/settings/MRSettingsStorage.hpp keymap/MRKeymapProfile.hpp
mrmac/ui/conventional/MRVMScreen.o: mrmac/ui/conventional/MRVMScreen.cpp mrmac/ui/conventional/MRVMScreen.hpp mrmac/MRVM.hpp ui/MRMenuBar.hpp ui/MRMessageLineController.hpp ui/MRWindowSupport.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp
ui/MRFrame.o: ui/MRFrame.cpp ui/MRBentoBox/MRBentoBox.hpp
ui/MRBentoBox/MRBentoBoxEvents.o: ui/MRBentoBox/MRBentoBoxEvents.cpp ui/MRBentoBox/MRBentoBox.hpp
ui/MRBentoBox/MRBentoBoxFileCompare.o: ui/MRBentoBox/MRBentoBoxFileCompare.cpp ui/MRBentoBox/MRBentoBox.hpp
app/router/MRCommandRouterSearchMultiFileSession.o: app/router/MRCommandRouterSearchMultiFileSession.cpp app/router/MRCommandRouterSearchMultiFileSession.hpp ui/MRBentoBox/MRBentoBox.hpp
ui/MRBentoBox/MRBentoBoxFileCompareView.o: ui/MRBentoBox/MRBentoBoxFileCompareView.cpp ui/MRBentoBox/MRBentoBox.hpp
app/commands/MRWorkspaceCommands.o: app/commands/MRWorkspaceCommands.cpp ui/MRBentoBox/MRBentoBox.hpp
app/commands/MRWindowFileOperations.o: app/commands/MRWindowFileOperations.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MREditWindow.hpp
ui/MRBentoBox/MRBentoBox.o: ui/MRBentoBox/MRBentoBox.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MRBentoBox/MRGdbTerminalPane.hpp app/services/MRGdbSession.hpp app/services/MRGdbMi.hpp ui/MREditWindow.hpp ui/widgets/MRDropList.hpp
ui/MRBentoBox/MRBentoBoxDerivedProjection.o: ui/MRBentoBox/MRBentoBoxDerivedProjection.cpp ui/MRBentoBox/MRBentoBoxDerivedProjection.hpp coprocessor/MRCoprocessor.hpp outline/MROutlineModel.hpp ui/MRTextBufferModel.hpp ui/MRBentoBox/MRBentoBox.hpp
ui/MRBentoBox/MRBentoBoxDiagnostics.o: ui/MRBentoBox/MRBentoBoxDiagnostics.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MREditWindow.hpp ui/MRSidekickEditor.hpp config/settings/MRSettingsRuntime.hpp
ui/MRBentoBox/MRBentoBoxDebugger.o: ui/MRBentoBox/MRBentoBoxDebugger.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MRBentoBox/MRBentoBoxDebuggerStatus.hpp ui/MREditWindow.hpp ui/MRFrame.hpp mrmac/MRVM.hpp mrmac/mrmac.h mrmac/vm/MRVMRuntimeDebugger.hpp app/commands/MRWindowCommands.hpp
ui/MRBentoBox/MRBentoBoxDebuggerValues.o: ui/MRBentoBox/MRBentoBoxDebuggerValues.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MRBentoBox/MRBentoBoxDebuggerStatus.hpp ui/MREditWindow.hpp ui/MRFrame.hpp mrmac/MRVM.hpp mrmac/mrmac.h mrmac/vm/MRVMRuntimeDebugger.hpp app/commands/MRWindowCommands.hpp app/services/MRGdbSession.hpp app/services/MRGdbMi.hpp
ui/MRBentoBox/MRBentoBoxDebuggerStatus.o: ui/MRBentoBox/MRBentoBoxDebuggerStatus.cpp ui/MRBentoBox/MRBentoBoxDebuggerStatus.hpp mrmac/MRVM.hpp mrmac/vm/MRVMRuntimeDebugger.hpp
ui/MRBentoBox/MRBentoBoxGdbDebugger.o: ui/MRBentoBox/MRBentoBoxGdbDebugger.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MRBentoBox/MRGdbTerminalPane.hpp app/services/MRGdbSession.hpp app/services/MRGdbMi.hpp config/settings/MRSettingsRuntime.hpp mrmac/vm/MRVMRuntimeKv.hpp mrmac/vm/MRVMValue.hpp
ui/MRBentoBox/MRBentoBoxOutline.o: ui/MRBentoBox/MRBentoBoxOutline.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MREditWindow.hpp outline/MROutlineFoldProducer.hpp
ui/MRBentoBox/MRBentoBoxPaneWindow.o: ui/MRBentoBox/MRBentoBoxPaneWindow.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MREditWindow.hpp ui/MRFrame.hpp config/settings/MRSettingsRuntime.hpp
ui/MRBentoBox/MRBentoBoxProjection.o: ui/MRBentoBox/MRBentoBoxProjection.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MRBentoBox/MRGdbTerminalPane.hpp ui/MREditWindow.hpp ui/MRFrame.hpp ui/MRSidekickEditor.hpp ui/MRWindowSupport.hpp config/settings/MRSettingsRuntime.hpp ui/widgets/MRDropList.hpp
ui/MRBentoBox/MRBentoBoxLayout.o: ui/MRBentoBox/MRBentoBoxLayout.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MRBentoBox/MRBentoPaneFrameView.hpp
ui/MRBentoBox/MRBentoBoxChrome.o: ui/MRBentoBox/MRBentoBoxChrome.cpp ui/MRBentoBox/MRBentoBox.hpp ui/MRBentoBox/MRBentoBoxRoleSupport.hpp ui/MRBentoBox/MRBentoPaneFrameView.hpp app/services/MRGdbSession.hpp app/services/MRGdbMi.hpp
ui/MRBentoBox/MRGdbTerminalPane.o: ui/MRBentoBox/MRGdbTerminalPane.cpp ui/MRBentoBox/MRGdbTerminalPane.hpp ui/MRBentoBox/MRBentoBox.hpp
ui/MRBentoHexEditor/MRBentoHexEditor.o: ui/MRBentoHexEditor/MRBentoHexEditor.cpp ui/MRBentoHexEditor/MRBentoHexEditor.hpp ui/MRBentoHexEditor/panes/MRHexPaneWindow.hpp ui/MRBentoHexEditor/panes/MRHexPaneProjection.hpp ui/MRBentoBox/MRBentoBox.hpp app/MRCommands.hpp
ui/MRBentoHexEditor/MRHexStrings.o: ui/MRBentoHexEditor/MRHexStrings.cpp ui/MRBentoHexEditor/MRHexStrings.hpp ui/MRBentoHexEditor/MRHexUtf8.hpp
ui/MRBentoHexEditor/panes/MRHexPaneWindow.o: ui/MRBentoHexEditor/panes/MRHexPaneWindow.cpp ui/MRBentoHexEditor/panes/MRHexPaneWindow.hpp ui/MRBentoHexEditor/panes/MRHexPaneView.hpp app/MRCommands.hpp ui/MRBentoBox/MRBentoBox.hpp
ui/MRBentoHexEditor/panes/MRHexPaneProjection.o: ui/MRBentoHexEditor/panes/MRHexPaneProjection.cpp ui/MRBentoHexEditor/panes/MRHexPaneProjection.hpp ui/MRBentoHexEditor/MRHexInspector.hpp ui/MRBentoHexEditor/MRHexStrings.hpp coprocessor/MRCoprocessor.hpp
ui/MRBentoHexEditor/panes/MRHexPaneView.o: ui/MRBentoHexEditor/panes/MRHexPaneView.cpp ui/MRBentoHexEditor/panes/MRHexPaneView.hpp ui/MRBentoHexEditor/panes/MRHexPaneProjection.hpp ui/MRBentoHexEditor/MRBentoHexEditor.hpp ui/MRBentoBox/MRBentoBox.hpp
ui/widgets/MRColumnListView.o: ui/widgets/MRColumnListView.cpp ui/widgets/MRColumnListView.hpp config/settings/MRSettingsRuntime.hpp
ui/widgets/MRDropList.o: ui/widgets/MRDropList.cpp ui/widgets/MRDropList.hpp ui/widgets/MRColumnListView.hpp dialogs/setup/MRSetupCommon.hpp
outline/MROutlineFoldProducer.o: outline/MROutlineFoldProducer.cpp piecetable/MRTextDocumentLineIndex.hpp outline/MROutlineFoldProducer.hpp outline/MROutlineModel.hpp derivedstate/MRFoldingDerivedState.hpp ui/MRSyntax.hpp ui/MRSyntaxBasic.hpp ui/MRTextBufferModel.hpp app/utils/MRStringUtils.hpp
ui/MRWindowSupport.o: ui/MRWindowSupport.cpp ui/MRWindowSupport.hpp app/MRPrivilegedFileBroker.hpp config/settings/MRSettingsRuntime.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp
ui/MRSyntax.o: ui/MRSyntax.cpp ui/MRSyntax.hpp
ui/syntax/MRSyntaxTokenRuns.o: ui/syntax/MRSyntaxTokenRuns.cpp ui/MRSyntax.hpp
ui/MRSyntaxBasic.o: ui/MRSyntaxBasic.cpp ui/MRSyntax.hpp
ui/MRSyntaxBasicBlocks.o: ui/MRSyntaxBasicBlocks.cpp ui/MRSyntaxBasic.hpp
ui/MRSidekickEditor.o: ui/MRSidekickEditor.cpp ui/MRSidekickEditor.hpp ui/MREditWindow.hpp ui/MRFileEditor/MRFileEditor.hpp
coprocessor/MRCoprocessor.o: coprocessor/MRCoprocessor.cpp coprocessor/MRCoprocessor.hpp piecetable/MRTextDocument.hpp diff/MRDiff.hpp
coprocessor/MRCoprocessorWorkerLifecycle.o: coprocessor/MRCoprocessorWorkerLifecycle.cpp coprocessor/MRCoprocessor.hpp piecetable/MRTextDocument.hpp diff/MRDiff.hpp
coprocessor/MRCoprocessorTelemetry.o: coprocessor/MRCoprocessorTelemetry.cpp coprocessor/MRCoprocessor.hpp piecetable/MRTextDocument.hpp diff/MRDiff.hpp
diff/MRMyersDiff.o: diff/MRMyersDiff.cpp diff/MRDiff.hpp
piecetable/MRTextDocument.o: piecetable/MRTextDocument.cpp piecetable/MRTextDocument.hpp piecetable/MRTextDocumentLineIndex.hpp
piecetable/MRTextDocumentLineIndex.o: piecetable/MRTextDocumentLineIndex.cpp piecetable/MRTextDocumentLineIndex.hpp piecetable/MRTextDocument.hpp
piecetable/MRTextDocumentDirectLineIndex.o: piecetable/MRTextDocumentDirectLineIndex.cpp piecetable/MRTextDocumentLineIndex.hpp piecetable/MRTextDocument.hpp
$(MRFOLDTRAINER_OBJECT): $(MRFOLDTRAINER_SOURCE) ui/MRFileEditor/MRFileEditor.hpp ui/MRSyntax.hpp
$(MRINDENTTRAINER_OBJECT): $(MRINDENTTRAINER_SOURCE) config/settings/MRSettingsRuntime.hpp ui/MRFileEditor/MRFileEditor.hpp ui/MRSyntax.hpp ui/MRSyntaxBasic.hpp
$(MROUTLINETRAINER_OBJECT): $(MROUTLINETRAINER_SOURCE) ui/MRFileEditor/MRFileEditor.hpp ui/MRSyntax.hpp
$(BASIC_LANGUAGE_PROBE_OBJECT): $(BASIC_LANGUAGE_PROBE_SOURCE) app/commands/MRExternalCommand.hpp config/settings/MRSettingsCompilerProfiles.hpp config/settings/MRSettingsRuntime.hpp ui/MRSyntax.hpp ui/MRSyntaxBasic.hpp
app/services/MRWorkspaceServiceContext.o: app/services/MRWorkspaceServiceContext.cpp app/services/MRWorkspaceServiceContext.hpp app/commands/MRWindowCommands.hpp ui/MREditWindow.hpp
$(MR_WORKSPACE_SERVICE_CONTEXT_PROBE_OBJECT): $(MR_WORKSPACE_SERVICE_CONTEXT_PROBE_SOURCE) app/services/MRWorkspaceServiceContext.hpp
# 3. Linker call
$(TARGET): $(TVISION_LIB) $(CXX_OBJECTS) $(C_OBJECTS) | pcre2-check update-deps-check $(HELP_HYPERTEXT_COMPILED)
	$(TMP_RUN) $(CXX) -o $@ $(MR_LINK_START_FILES) $^ $(LDFLAGS) $(MR_LINK_END_FILES) $(MR_BUILD_FAILURE_SIGNAL)
ifneq ($(MR_HOST_OS),Darwin)
	killall mr 2> /dev/null || true
	paplay --volume=25000 /usr/share/sounds/freedesktop/stereo/service-login.oga || true
endif

$(MRFOLDTRAINER_TARGET): $(TVISION_LIB) $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(MRFOLDTRAINER_OBJECT) | pcre2-check update-deps-check
	$(TMP_RUN) $(CXX) -o $@ $^ $(LDFLAGS)

$(MRINDENTTRAINER_TARGET): $(TVISION_LIB) $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(MRINDENTTRAINER_OBJECT) | pcre2-check update-deps-check
	$(TMP_RUN) $(CXX) -o $@ $^ $(LDFLAGS)

$(MROUTLINETRAINER_TARGET): $(TVISION_LIB) $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(MROUTLINETRAINER_OBJECT) | pcre2-check update-deps-check
	$(TMP_RUN) $(CXX) -o $@ $^ $(LDFLAGS)

$(STAGE_PROFILE_PROBE_TARGET): $(TVISION_LIB) $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(STAGE_PROFILE_PROBE_OBJECT) | pcre2-check update-deps-check
	$(TMP_RUN) $(CXX) -o $@ $^ $(LDFLAGS)

$(BASIC_LANGUAGE_PROBE_TARGET): $(TVISION_LIB) $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(BASIC_LANGUAGE_PROBE_OBJECT) | pcre2-check update-deps-check
	$(TMP_RUN) $(CXX) -o $@ $^ $(LDFLAGS)

$(PHASE1_REPRO_PROBE_TARGET): $(TVISION_LIB) $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(PHASE1_REPRO_PROBE_OBJECT) | pcre2-check update-deps-check
	$(TMP_RUN) $(CXX) -o $@ $^ $(LDFLAGS)

$(MR_WORKSPACE_SERVICE_CONTEXT_PROBE_TARGET): $(TVISION_LIB) $(CORE_CXX_OBJECTS) $(C_OBJECTS) $(MR_WORKSPACE_SERVICE_CONTEXT_PROBE_OBJECT) | pcre2-check update-deps-check
	$(TMP_RUN) $(CXX) -o $@ $^ $(LDFLAGS)

# C++ compilations
%.o: %.cpp
	$(TMP_RUN) $(CXX) $(CXXFLAGS) -c $< -o $@ $(MR_BUILD_FAILURE_SIGNAL)

# C compilation
%.o: %.c
	$(TMP_RUN) $(CC) $(CFLAGS) -c $< -o $@ $(MR_BUILD_FAILURE_SIGNAL)

clean:
	find . -type f -name '*.o' -delete
	rm -f $(CXX_OBJECTS) $(C_OBJECTS) $(TARGET) $(STAGE_PROFILE_PROBE_OBJECT) \
		$(MRFOLDTRAINER_OBJECT) $(MRFOLDTRAINER_TARGET) \
		$(MRINDENTTRAINER_OBJECT) $(MRINDENTTRAINER_TARGET) \
		$(MROUTLINETRAINER_OBJECT) $(MROUTLINETRAINER_TARGET) \
		$(STAGE_PROFILE_PROBE_TARGET) \
		$(BASIC_LANGUAGE_PROBE_OBJECT) $(BASIC_LANGUAGE_PROBE_TARGET) \
		$(PHASE1_REPRO_PROBE_OBJECT) $(PHASE1_REPRO_PROBE_TARGET) \
		$(MR_WORKSPACE_SERVICE_CONTEXT_PROBE_OBJECT) $(MR_WORKSPACE_SERVICE_CONTEXT_PROBE_TARGET) \
		config/MRDialogPaths.o config/MRSettingsLoader.o \
		misc/mr_keyin_probe.o misc/mr_tofrom_probe.o misc/mr_tofrom_dispatch_probe.o \
		misc/mr_staged_nav_probe misc/mr_staged_mark_page_probe
