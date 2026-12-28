#include "Game/Records.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace {
    constexpr std::size_t kMaxDays = 366;    // 日ごとの記録を残す日数

    // date の offset 日後。読めない日付なら空
    std::string Shift(const std::string& date, int offset) {
        int year = 0, month = 0, day = 0;
        if(sscanf_s(date.c_str(), "%d-%d-%d", &year, &month, &day) != 3)
            return {};
        using namespace std::chrono;
        const year_month_day moved{sys_days(std::chrono::year(year) / month / day) + days(offset)};
        char                 text[32];
        std::snprintf(text, sizeof(text), "%04d-%02u-%02u", static_cast<int>(moved.year()), static_cast<unsigned>(moved.month()), static_cast<unsigned>(moved.day()));
        return text;
    }
}    // namespace

void Records::Add(Press press, const std::string& date) {
    if(since.empty())
        since = date;
    // PC の時計を戻しても、日の並びは崩さない（この形の日付は、文字の順が日の順になる）
    auto found = std::lower_bound(days.begin(), days.end(), date, [](const DayCount& d, const std::string& value) { return d.date < value; });
    if(found == days.end() || found->date != date)
        found = days.insert(found, {date});
    ++(press == Press::Click ? clicks : keys);
    ++(press == Press::Click ? found->clicks : found->keys);
    if(days.size() > kMaxDays)
        days.erase(days.begin());
}

std::vector<DayCount> Records::Recent(const std::string& today, int count) const {
    std::vector<DayCount> recent;
    for(int i = count - 1; i >= 0; --i) {
        const std::string date  = Shift(today, -i);
        const auto        found = std::find_if(days.begin(), days.end(), [&](const DayCount& d) { return d.date == date; });
        recent.push_back(found != days.end() ? *found : DayCount{date});
    }
    return recent;
}
