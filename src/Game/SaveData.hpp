#pragma once
#include <Tsukino/Core/IO/CerealOptional.hpp>

#include <cereal/cereal.hpp>
#include <cereal/types/string.hpp>
#include <cereal/types/vector.hpp>

#include <string>
#include <vector>

// 完成させたことのある絵
struct FinishedPainting {
    std::string id;
    int         count = 0;
    std::string firstDate;    // 初めて完成した日（2026-12-27 の形）
};

struct SaveData {
    std::string                   currentId;    // 画架にある絵
    std::string                   progress;     // PaintSession::Progress()
    std::vector<FinishedPainting> finished;     // 完成した順
    bool                          hasPosition = false;
    int                           x           = 0;    // 額縁の窓の左上（スクリーン座標）
    int                           y           = 0;
    bool                          topmost     = true;

    [[nodiscard]] const FinishedPainting* Find(const std::string& id) const;

    // 完成を1回数える
    void AddFinished(const std::string& id, const std::string& date);
};

template <class Archive>
void save(Archive& archive, const FinishedPainting& f) {
    archive(cereal::make_nvp("id", f.id), cereal::make_nvp("count", f.count), cereal::make_nvp("firstDate", f.firstDate));
}
template <class Archive>
void load(Archive& archive, FinishedPainting& f) {
    archive(cereal::make_nvp("id", f.id), cereal::make_nvp("count", f.count), cereal::make_nvp("firstDate", f.firstDate));
}
template <class Archive>
void save(Archive& archive, const SaveData& d) {
    archive(cereal::make_nvp("currentId", d.currentId),
            cereal::make_nvp("progress", d.progress),
            cereal::make_nvp("finished", d.finished),
            cereal::make_nvp("hasPosition", d.hasPosition),
            cereal::make_nvp("x", d.x),
            cereal::make_nvp("y", d.y),
            cereal::make_nvp("topmost", d.topmost));
}
template <class Archive>
void load(Archive& archive, SaveData& d) {
    using Tsukino::IO::LoadOptional;
    LoadOptional(archive, "currentId", d.currentId);
    LoadOptional(archive, "progress", d.progress);
    LoadOptional(archive, "finished", d.finished);
    LoadOptional(archive, "hasPosition", d.hasPosition);
    LoadOptional(archive, "x", d.x);
    LoadOptional(archive, "y", d.y);
    LoadOptional(archive, "topmost", d.topmost);
}

// 保存ファイル1つ。一時ファイルへ書いてから置き換え、直前の内容を .bak に残す
class SaveFile {
public:
    explicit SaveFile(std::string path)
        : m_path(std::move(path)) {}

    // 読めなければ .bak を読む。どちらも読めなければ初期値
    [[nodiscard]] SaveData Load() const;
    bool                   Save(const SaveData& data) const;

private:
    std::string m_path;    // UTF-8
};

// 今日の日付（2026-12-27 の形）
std::string Today();
