#pragma once

#include "types.hpp"
#include <string>

namespace chibido {

// Returns %APPDATA%\ChibiDo directory path (creates it if needed).
std::wstring GetAppDataDirectory();

// Returns full path to %APPDATA%\ChibiDo\state.json.
std::wstring GetStateFilePath();

// Loads state from disk; seeds starter quests on first run.
AppState LoadAppState();

// Atomically writes state to tasks/state temp file and renames over state.json.
bool SaveAppStateAtomic(const AppState& state);

} // namespace chibido
