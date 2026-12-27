#include "Game/SaveData.hpp"

#include <Tsukino/Core/IO/FileSystem.hpp>
#include <Tsukino/Core/IO/JsonFile.hpp>
#include <Tsukino/Core/Log.hpp>

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <system_error>

namespace {
    constexpr const char* kRootKey = "atelier";

    std::filesystem::path ToNative(const std::string& utf8) {
        return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
    }
}    // namespace

const FinishedPainting* SaveData::Find(const std::string& id) const {
    const auto found = std::find_if(finished.begin(), finished.end(), [&](const FinishedPainting& f) { return f.id == id; });
    return found != finished.end() ? &*found : nullptr;
}

void SaveData::AddFinished(const std::string& id, const std::string& date) {
    for(FinishedPainting& f : finished) {
        if(f.id == id) {
            ++f.count;
            return;
        }
    }
    finished.push_back({id, 1, date});
}

SaveData SaveFile::Load() const {
    SaveData data;
    for(const std::string& path : {m_path, m_path + ".bak"}) {
        if(Tsukino::IO::FileSystem::Exists(Tsukino::Core::Path(path)) && Tsukino::IO::TryLoadJson(path, kRootKey, data))
            return data;
    }
    return data;
}

bool SaveFile::Save(const SaveData& data) const {
    const std::string temporary = m_path + ".tmp";
    if(!Tsukino::IO::TrySaveJson(temporary, kRootKey, data))
        return false;

    std::error_code error;
    if(std::filesystem::exists(ToNative(m_path), error))
        std::filesystem::copy_file(ToNative(m_path), ToNative(m_path + ".bak"), std::filesystem::copy_options::overwrite_existing, error);
    std::filesystem::rename(ToNative(temporary), ToNative(m_path), error);
    if(error) {
        Tsukino::Core::Log::Error("Failed to replace the save file: " + error.message() + ". The previous save is kept.");
        return false;
    }
    return true;
}

std::string Today() {
    const std::time_t now = std::time(nullptr);
    std::tm           local{};
    localtime_s(&local, &now);
    char text[16];
    std::strftime(text, sizeof(text), "%Y-%m-%d", &local);
    return text;
}
