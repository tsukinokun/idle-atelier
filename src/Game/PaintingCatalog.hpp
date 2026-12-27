#pragma once
#include <Tsukino/Core/IO/DataTable.hpp>

#include <cereal/cereal.hpp>
#include <cereal/types/string.hpp>

#include <string>

// 絵1点。Assets/Data/Paintings.json の1行
struct Painting {
    std::string id;
    std::string title;
    std::string artist;
    std::string year;
    std::string image;     // 縮小済みの PNG。1画素が1クリック
    std::string frame;     // 額縁の種類（oak / walnut / black）
    int         room = 1;     // 掛ける部屋。1 から数える
    int         wallX = 0;    // コレクションの壁での、額縁の左端
    int         wallY = 0;    // 同じく、額縁の中心の高さ
    std::string source;    // 原画の出典
};

template <class Archive>
void load(Archive& archive, Painting& painting) {
    archive(cereal::make_nvp("title", painting.title),
            cereal::make_nvp("artist", painting.artist),
            cereal::make_nvp("year", painting.year),
            cereal::make_nvp("image", painting.image),
            cereal::make_nvp("frame", painting.frame),
            cereal::make_nvp("room", painting.room),
            cereal::make_nvp("wallX", painting.wallX),
            cereal::make_nvp("wallY", painting.wallY),
            cereal::make_nvp("source", painting.source));
}

using PaintingCatalog = Tsukino::IO::DataTable<Painting>;
