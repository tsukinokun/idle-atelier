#pragma once
#include "Game/PaintingCatalog.hpp"
#include "Game/Records.hpp"

#include <Tsukino/Core/IO/CerealOptional.hpp>

#include <cereal/cereal.hpp>
#include <cereal/types/string.hpp>
#include <cereal/types/vector.hpp>

#include <algorithm>
#include <string>
#include <vector>

// 完成させたことのある絵
struct FinishedPainting {
    std::string id;
    int         count = 0;
    std::string firstDate;       // 初めて完成した日（2026-12-27 の形）
    std::string lastDate;        // 最後に完成した日。この項目が無い古い保存データでは空
    int         lastTurn = 0;    // 最後に完成したのが、通算で何枚目だったか（同じく 0）
};

// 塗るために押すもの
enum class PaintBy { Both, Click, Key };

struct Settings {
    PaintBy paintBy = PaintBy::Both;
    int     size    = 1;       // 制作中の絵の大きさ。0 = 小、1 = 中、2 = 大
    bool    drops   = true;    // 絵具が落ちる演出

    [[nodiscard]] bool Accepts(Press press) const { return paintBy == PaintBy::Both || (paintBy == PaintBy::Click) == (press == Press::Click); }
};

struct SaveData {
    std::string                   currentId;    // 画架にある絵
    std::string                   progress;     // PaintSession::Progress()
    std::vector<FinishedPainting> finished;     // 完成した順
    bool                          hasPosition = false;
    int                           x           = 0;    // 額縁の窓の左上（スクリーン座標）
    int                           y           = 0;
    bool                          topmost     = true;
    Settings                      settings;
    Records                       records;

    [[nodiscard]] const FinishedPainting* Find(const std::string& id) const;

    // 完成を1回数える
    void AddFinished(const std::string& id, const std::string& date);

    // 描き上げた枚数。同じ絵も描いた分だけ数える
    [[nodiscard]] int FinishedCount() const;

    // 描き上げた絵を、最後に描き上げたのが新しい順に count 点まで
    [[nodiscard]] std::vector<const FinishedPainting*> Latest(std::size_t count) const;

    // 描き上げた絵の画素の合計
    [[nodiscard]] u32 FinishedPixels(const PaintingCatalog& catalog) const;
};

template <class Archive>
void save(Archive& archive, const FinishedPainting& f) {
    archive(cereal::make_nvp("id", f.id),
            cereal::make_nvp("count", f.count),
            cereal::make_nvp("firstDate", f.firstDate),
            cereal::make_nvp("lastDate", f.lastDate),
            cereal::make_nvp("lastTurn", f.lastTurn));
}
template <class Archive>
void load(Archive& archive, FinishedPainting& f) {
    archive(cereal::make_nvp("id", f.id), cereal::make_nvp("count", f.count), cereal::make_nvp("firstDate", f.firstDate));
    Tsukino::IO::LoadOptional(archive, "lastDate", f.lastDate);
    Tsukino::IO::LoadOptional(archive, "lastTurn", f.lastTurn);
}
template <class Archive>
void save(Archive& archive, const Settings& s) {
    archive(cereal::make_nvp("paintBy", static_cast<int>(s.paintBy)), cereal::make_nvp("size", s.size), cereal::make_nvp("drops", s.drops));
}
template <class Archive>
void load(Archive& archive, Settings& s) {
    using Tsukino::IO::LoadOptional;
    int paintBy = 0;
    LoadOptional(archive, "paintBy", paintBy);
    LoadOptional(archive, "size", s.size);
    LoadOptional(archive, "drops", s.drops);
    s.paintBy = static_cast<PaintBy>(std::clamp(paintBy, 0, 2));
    s.size    = std::clamp(s.size, 0, 2);
}
template <class Archive>
void save(Archive& archive, const SaveData& d) {
    archive(cereal::make_nvp("currentId", d.currentId),
            cereal::make_nvp("progress", d.progress),
            cereal::make_nvp("finished", d.finished),
            cereal::make_nvp("hasPosition", d.hasPosition),
            cereal::make_nvp("x", d.x),
            cereal::make_nvp("y", d.y),
            cereal::make_nvp("topmost", d.topmost),
            cereal::make_nvp("settings", d.settings),
            cereal::make_nvp("records", d.records));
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
    LoadOptional(archive, "settings", d.settings);
    LoadOptional(archive, "records", d.records);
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
