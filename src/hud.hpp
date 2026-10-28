#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

// Shared state between the game thread (hooks) and the overlay window thread.
namespace hud {

struct Note {
    float time = 0.f;   // seconds from the attempt start
    bool player2 = false;
    bool down = true;
};

extern std::atomic<bool>  inLevel;
extern std::atomic<bool>  visible;    // CTRL+F8
extern std::atomic<float> levelTime;  // seconds since the attempt started

struct Config {
    int   laneSide   = 0;      // 0 = left edge, 1 = right edge
    int   laneWidth  = 180;    // px at 96 dpi
    float window     = 2.0f;   // seconds of look-ahead shown on the lane
    bool  showName   = true;
    bool  background = true;
    int   color      = 0x7CFF9A;
};

extern Config config;
extern std::mutex configMutex;

extern std::string macroName;
extern std::vector<Note> notes;
extern std::mutex macroMutex;

void start();

// Called from the game thread after a macro has been parsed.
void setMacro(std::string const& name, std::vector<Note> const& list);

} // namespace hud
