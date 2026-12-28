#pragma once
#include <Tsukino/Core/IO/CerealOptional.hpp>
#include <Tsukino/Core/typedef.hpp>

#include <cereal/cereal.hpp>
#include <cereal/types/string.hpp>
#include <cereal/types/vector.hpp>

#include <string>
#include <vector>

using Tsukino::u32;

// 押したものの種類。キーは、どのキーかを知らない
enum class Press { Click, Key };

// 1日に押した回数
struct DayCount {
    std::string date;    // 2026-12-27 の形
    u32         clicks = 0;
    u32         keys   = 0;

    [[nodiscard]] u32 Total() const { return clicks + keys; }
};

// 押した回数の記録。回数と日付だけで、押した場所や時刻は残さない
struct Records {
    u32                   clicks = 0;    // これまでの合計。古い日を捨てても減らない
    u32                   keys   = 0;
    std::string           since;    // 数え始めた日。まだなら空
    std::vector<DayCount> days;     // 押した日だけ。古い順

    void Add(Press press, const std::string& date);

    // today で終わる count 日分。押さなかった日は 0
    [[nodiscard]] std::vector<DayCount> Recent(const std::string& today, int count) const;
};

template <class Archive>
void save(Archive& archive, const DayCount& d) {
    archive(cereal::make_nvp("date", d.date), cereal::make_nvp("clicks", d.clicks), cereal::make_nvp("keys", d.keys));
}
template <class Archive>
void load(Archive& archive, DayCount& d) {
    archive(cereal::make_nvp("date", d.date), cereal::make_nvp("clicks", d.clicks), cereal::make_nvp("keys", d.keys));
}
template <class Archive>
void save(Archive& archive, const Records& r) {
    archive(cereal::make_nvp("clicks", r.clicks), cereal::make_nvp("keys", r.keys), cereal::make_nvp("since", r.since), cereal::make_nvp("days", r.days));
}
template <class Archive>
void load(Archive& archive, Records& r) {
    using Tsukino::IO::LoadOptional;
    LoadOptional(archive, "clicks", r.clicks);
    LoadOptional(archive, "keys", r.keys);
    LoadOptional(archive, "since", r.since);
    LoadOptional(archive, "days", r.days);
}
