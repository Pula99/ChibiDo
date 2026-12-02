#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace chibido {

enum class Priority : uint8_t {
    Normal = 0,
    High = 1,
    Urgent = 2
};

struct TaskItem {
    uint64_t id = 0;
    std::wstring title;
    bool done = false;
    Priority priority = Priority::Normal;
};

enum class AvatarKind : uint8_t {
    Samurai = 0,
    Cat = 1,
    Dog = 2,
    Rabbit = 3,
    BlackCat = 4
};

constexpr size_t kAvatarCount = 5;

enum class SamuraiAnim : uint8_t {
    Idle = 0,       // Row 0
    DrawSword = 1,  // Row 1 (triggered when adding a task)
    Slash = 2,      // Row 2 (triggered when completing a task)
    Victory = 3,    // Row 3 (triggered when reaching 100% completion)
    Walk = 4        // Row 4 (4-frame walking cycle along bottom bar)
};

enum class PinMode : uint8_t {
    SmartBottom = 0, // HWND_BOTTOM behind apps + Win+D foreground survival
    WorkerW = 1      // Experimental WorkerW desktop parenting
};

struct AppState {
    int windowX = -1; // -1 means auto-position top-right of work area
    int windowY = -1;
    PinMode pinMode = PinMode::SmartBottom;
    AvatarKind avatar = AvatarKind::Samurai;
    bool startWithWindows = false;
    bool defeatedCollapsed = false;
    uint64_t nextId = 1;
    std::vector<TaskItem> tasks;
};

} // namespace chibido
