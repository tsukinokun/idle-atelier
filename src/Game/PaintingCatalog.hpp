#pragma once
#include <Tsukino/Core/IO/DataTable.hpp>

#include <cereal/cereal.hpp>
#include <cereal/types/string.hpp>
#include <cereal/types/vector.hpp>

#include <string>
#include <vector>

// 絵1点。Assets/Data/Paintings.json の1行
struct Painting {
    std::string        id;
    std::string        title;
    std::string        artist;
    int                artistBorn = 0;    // 作家の生年（分からなければ 0）
    std::string        year;              // 札に書く制作年（1831年頃 など）
    int                yearNumber = 0;    // 並べ替えに使う制作年
    std::string        era;               // 時代（19世紀後半 など）
    std::string        movement;          // 流派。分からなければ空（以下も同じ）
    std::string        country;           // 作家の国
    std::string        genre;             // 主題
    std::string        collection;        // 所蔵先
    std::string        note;              // 札に載せる解説
    std::string        image;             // 縮小済みの PNG。1画素が1クリック
    int                columns = 0;       // image の大きさ
    int                rows    = 0;
    std::string        original;    // 完成後に見せる原画
    std::vector<float> crop;        // image が原画のどこを写したものか（左, 上, 右, 下。0〜1）
    std::string        frame;       // 額縁の種類（oak / walnut / black）
    std::string        source;      // 原画の出典
};

template <class Archive>
void load(Archive& archive, Painting& painting) {
    archive(cereal::make_nvp("title", painting.title),
            cereal::make_nvp("artist", painting.artist),
            cereal::make_nvp("artistBorn", painting.artistBorn),
            cereal::make_nvp("year", painting.year),
            cereal::make_nvp("yearNumber", painting.yearNumber),
            cereal::make_nvp("era", painting.era),
            cereal::make_nvp("movement", painting.movement),
            cereal::make_nvp("country", painting.country),
            cereal::make_nvp("genre", painting.genre),
            cereal::make_nvp("collection", painting.collection),
            cereal::make_nvp("note", painting.note),
            cereal::make_nvp("image", painting.image),
            cereal::make_nvp("columns", painting.columns),
            cereal::make_nvp("rows", painting.rows),
            cereal::make_nvp("original", painting.original),
            cereal::make_nvp("crop", painting.crop),
            cereal::make_nvp("frame", painting.frame),
            cereal::make_nvp("source", painting.source));
}

using PaintingCatalog = Tsukino::IO::DataTable<Painting>;
