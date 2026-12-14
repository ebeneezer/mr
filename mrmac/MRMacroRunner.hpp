#ifndef MRMACRORUNNER_HPP
#define MRMACRORUNNER_HPP

#include "MRMacroExecutionSession.hpp"

#include <cstddef>
#include <string>
#include <vector>

class MREditWindow;
struct MacroCommitConflictSnapshot;
struct MRMacroStagedExecutionInput;

bool captureMacroStagedExecutionInput(MREditWindow *window, MRMacroStagedExecutionInput &input, MacroCommitConflictSnapshot &conflictSnapshot);
void logMacroVmErrors(const std::string &label, const std::vector<std::string> &lines);
bool runMacroFileByPath(const char *path);
bool runMacroFileByPath(const char *path, std::string *errorMessage, bool logErrors = true);
bool runMacroFileByPathOnUiThread(const char *path, std::string *errorMessage = nullptr, bool logErrors = true);
bool runFileProfileMacro(const std::string &path, MREditWindow *targetWindow, const char *phase);
bool runMacroSourceText(const char *displayName, const char *source, std::string *errorMessage = nullptr, bool logErrors = true);
bool runMacroSourceTextAsExecutionSessionForOwner(const char *displayName, const char *source, const MRMacroExecutionOwner &owner, MRMacroExecutionSession *sessionOut, std::string *errorMessage = nullptr, bool logErrors = true);
bool runMacroSourceUnitAsExecutionSessionForOwner(const char *displayName, const char *source, const char *unitName, const char *closureId, const MRMacroExecutionOwner &owner, MRMacroExecutionSession *sessionOut, std::string *errorMessage = nullptr, bool logErrors = true);
bool runMacroSpecByName(const char *macroSpec, std::string *errorMessage = nullptr, bool logErrors = true);
bool runMacroSpecByNameAsExecutionSessionForOwner(const char *macroSpec, const MRMacroExecutionOwner &owner, MRMacroExecutionSession *sessionOut, std::string *errorMessage = nullptr, bool logErrors = true);
bool runMacroSpecByNameAsExecutionSessionForOwnerOnUiThread(const char *macroSpec, const MRMacroExecutionOwner &owner, MRMacroExecutionSession *sessionOut, std::string *errorMessage = nullptr, bool logErrors = true);
bool pumpForegroundMacroDelays();
void cancelForegroundMacroDelays();
std::size_t requestMacroExecutionCancellationForOwner(const MRMacroExecutionOwner &owner);

#endif
