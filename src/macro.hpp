#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "hud.hpp"

namespace macro {

// Parsed GDR2 macro: hit times in seconds plus the framerate it was recorded at.
struct Data {
    std::string name;
    double framerate = 240.0;
    std::vector<hud::Note> notes;   // only "down" events, sorted by time
};

// Header of a macro file: enough to know which level it belongs to.
struct Entry {
    std::filesystem::path path;
    std::uint32_t levelId = 0;
    std::string levelName;
    std::filesystem::file_time_type time{};
};

// Returns an empty string on success, otherwise a human readable error.
std::string load(std::filesystem::path const& path, Data& out);

// All .gdr2 files in the Click Indicators macro folder, sorted by name.
std::vector<Entry> list();

// Resolves an explicit file name (settings) or the newest .gdr2 in the folder.
std::filesystem::path resolve(std::string const& preferred);

// Picks the macro whose level id (or name) matches the current level.
// Falls back to the newest .gdr2 when nothing matches.
std::filesystem::path pickForLevel(int levelId, std::string const& levelName);

// Macro chosen from the pause menu; overrides auto-pick until the next level.
void setManual(std::filesystem::path const& path);
void clearManual();

} // namespace macro
