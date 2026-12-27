#pragma once
#include "Game/PaintingCatalog.hpp"
#include "Game/SaveData.hpp"

#include <array>
#include <string>
#include <vector>

// コレクションの見せ方。どの絵を、どの順で、どの部屋のどこに掛けるかを決める。描画は知らない。

// 絵を分ける見方。目録の見出しになる
enum class Facet { Artist, Movement, Era, Country, Genre, Collection, Count };

enum class Holding { Finished, All, Unfinished };

enum class Sorting { Newest, Oldest, YearUp, YearDown, Artist, Title, Fame, Repeated };

// 目録に名前を並べる順
enum class IndexOrder { Number, Name, Year };

struct GalleryQuery {
    std::array<std::string, static_cast<std::size_t>(Facet::Count)> values;    // 空なら絞らない。複数あれば、すべてに合う絵だけ
    Holding                                                         holding = Holding::Finished;
    Sorting                                                         sorting = Sorting::Newest;

    [[nodiscard]] std::string&       At(Facet facet) { return values[static_cast<std::size_t>(facet)]; }
    [[nodiscard]] const std::string& At(Facet facet) const { return values[static_cast<std::size_t>(facet)]; }
    [[nodiscard]] bool               IsFiltered() const;
};

// 目録の1行
struct GalleryHeading {
    std::string name;
    int         finished = 0;
    int         total    = 0;
    int         year     = 0;    // 作家なら生年、ほかはいちばん古い絵の年
};

// 壁に掛けた1点。位置と大きさは壁の画素で、額縁を含む
struct Placement {
    const Painting* painting = nullptr;
    bool            finished = false;
    int             x = 0, y = 0, width = 0, height = 0;
};
using Room = std::vector<Placement>;

namespace Gallery {
    // 壁の大きさ（絵の画素で数える）
    constexpr int kWallWidth  = 376;
    constexpr int kWallHeight = 212;
    constexpr int kFloorRows  = 13;

    const std::string& Value(const Painting& painting, Facet facet);

    // 条件に合う絵を、並び順どおりに返す
    std::vector<const Painting*> Select(const std::vector<Painting>& paintings, const SaveData& save, const GalleryQuery& query);

    // facet の目録。facet 以外の条件に合う絵だけを数える（収蔵したかどうかは数え分けるので、条件にしない）
    std::vector<GalleryHeading> Index(const std::vector<Painting>& paintings, const SaveData& save, const GalleryQuery& query, Facet facet, IndexOrder order);

    // 順番どおりに上の段・下の段へ掛けていき、入りきらなければ次の部屋へ移る
    std::vector<Room> Hang(const std::vector<const Painting*>& paintings, const SaveData& save);
}    // namespace Gallery
