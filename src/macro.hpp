#pragma once

#include <asp/fs.hpp>
#include <filesystem> // только для file_time_type
#include <cstdint>
#include <string>
#include <vector>

namespace hud {
    struct Note {
        float time = 0.f;   // seconds from the attempt start
        bool player2 = false;
        bool down = true;
    };
}

namespace macro {

struct Entry {
    asp::fs::Path path;
    std::uint32_t levelId = 0;
    std::string levelName;
    std::filesystem::file_time_type time{};
};

struct Data {
    std::string name;
    double framerate = 240.0;
    std::vector<hud::Note> notes;
};

// Загружает макрос и возвращает текст ошибки (пустая строка — успех).
std::string load(asp::fs::Path const& path, Data& out);

// Возвращает список всех .gdr2 макросов в папке мода.
std::vector<Entry> list();

// Разрешает имя файла (или путь) в полный путь.
asp::fs::Path resolve(std::string const& preferred);

// Выбирает макрос для уровня (по levelId, затем по имени, иначе самый свежий).
asp::fs::Path pickForLevel(int levelId, std::string const& levelName);

void setManual(asp::fs::Path const& path);
void clearManual();

} // namespace macro
