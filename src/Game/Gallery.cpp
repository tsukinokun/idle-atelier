#include "Game/Gallery.hpp"
#include "Game/PixelArt.hpp"

#include <algorithm>
#include <unordered_map>

namespace {
    constexpr int kMargin        = 14;     // 壁の左右の端
    constexpr int kSmallestGap   = 13;     // 絵と絵の間
    constexpr int kWidestGap     = 34;     // 絵が少ない段は、広げすぎずに中央へ寄せる
    constexpr int kRowCenters[2] = {61, 145};

    using FinishedMap = std::unordered_map<std::string, std::pair<int, int>>;    // 絵 → 収蔵した順番と枚数

    FinishedMap MapFinished(const SaveData& save) {
        FinishedMap map;
        for(const FinishedPainting& f : save.finished) map.emplace(f.id, std::pair(static_cast<int>(map.size()), f.count));
        return map;
    }

    bool Matches(const Painting& painting, const GalleryQuery& query, Facet except) {
        for(std::size_t i = 0; i < query.values.size(); ++i) {
            const Facet facet = static_cast<Facet>(i);
            if(facet != except && !query.values[i].empty() && Gallery::Value(painting, facet) != query.values[i])
                return false;
        }
        return true;
    }
}    // namespace

bool GalleryQuery::IsFiltered() const {
    return std::any_of(values.begin(), values.end(), [](const std::string& value) { return !value.empty(); });
}

namespace Gallery {
    const std::string& Value(const Painting& painting, Facet facet) {
        static const std::string kNone;
        switch(facet) {
        case Facet::Artist:
            return painting.artist;
        case Facet::Movement:
            return painting.movement;
        case Facet::Era:
            return painting.era;
        case Facet::Country:
            return painting.country;
        case Facet::Genre:
            return painting.genre;
        case Facet::Collection:
            return painting.collection;
        case Facet::Count:
            break;
        }
        return kNone;
    }

    std::vector<const Painting*> Select(const std::vector<Painting>& paintings, const SaveData& save, const GalleryQuery& query) {
        const FinishedMap            finished = MapFinished(save);
        std::vector<const Painting*> selected;
        for(const Painting& painting : paintings) {
            const bool have = finished.contains(painting.id);
            if((query.holding == Holding::Finished && !have) || (query.holding == Holding::Unfinished && have))
                continue;
            if(Matches(painting, query, Facet::Count))
                selected.push_back(&painting);
        }

        // 収蔵した順番と枚数。まだの絵は後ろへ回す
        const auto order = [&](const Painting* p) {
            const auto found = finished.find(p->id);
            return found == finished.end() ? -1 : found->second.first;
        };
        const auto count = [&](const Painting* p) {
            const auto found = finished.find(p->id);
            return found == finished.end() ? 0 : found->second.second;
        };
        // 同じなら Paintings.json の順（名高い順）のまま
        std::stable_sort(selected.begin(), selected.end(), [&](const Painting* a, const Painting* b) {
            switch(query.sorting) {
            case Sorting::Newest:
                return order(a) > order(b);
            case Sorting::Oldest: {
                const int left = order(a), right = order(b);
                return (left < 0) != (right < 0) ? right < 0 : left < right;
            }
            case Sorting::YearUp:
                return a->yearNumber < b->yearNumber;
            case Sorting::YearDown:
                return a->yearNumber > b->yearNumber;
            case Sorting::Artist:
                if(a->artist != b->artist)
                    return a->artist < b->artist;
                return a->yearNumber < b->yearNumber;
            case Sorting::Title:
                return a->title < b->title;
            case Sorting::Repeated:
                return count(a) > count(b);
            case Sorting::Fame:
                break;
            }
            return false;
        });
        return selected;
    }

    std::vector<GalleryHeading> Index(const std::vector<Painting>& paintings, const SaveData& save, const GalleryQuery& query, Facet facet, IndexOrder order) {
        const FinishedMap                            finished = MapFinished(save);
        std::vector<GalleryHeading>                  headings;
        std::unordered_map<std::string, std::size_t> positions;
        for(const Painting& painting : paintings) {
            const std::string& name = Value(painting, facet);
            if(name.empty() || !Matches(painting, query, facet))
                continue;
            const int year            = facet == Facet::Artist ? painting.artistBorn : painting.yearNumber;
            const auto [found, added] = positions.emplace(name, headings.size());
            if(added)
                headings.push_back({name, 0, 0, year});
            GalleryHeading& heading = headings[found->second];
            heading.year            = std::min(heading.year, year);
            ++heading.total;
            heading.finished += finished.contains(painting.id) ? 1 : 0;
        }
        std::stable_sort(headings.begin(), headings.end(), [order](const GalleryHeading& a, const GalleryHeading& b) {
            if(order == IndexOrder::Number && a.total != b.total)
                return a.total > b.total;
            if(order == IndexOrder::Year && a.year != b.year)
                return a.year < b.year;
            return a.name < b.name;
        });
        return headings;
    }

    std::vector<Room> Hang(const std::vector<const Painting*>& paintings, const SaveData& save) {
        const FinishedMap finished = MapFinished(save);
        std::vector<Room> rooms;
        Room              row;
        int               used     = 0;    // row の絵の幅の合計
        int               rowCount = 0;

        const auto flush = [&] {
            if(row.empty())
                return;
            const int gaps = static_cast<int>(row.size()) - 1;
            const int free = kWallWidth - kMargin * 2 - used;
            const int gap  = gaps > 0 ? std::min(free / gaps, kWidestGap) : 0;
            int       x    = (kWallWidth - used - gap * gaps) / 2;
            if(rowCount % 2 == 0)
                rooms.emplace_back();
            for(Placement& placement : row) {
                placement.x = x;
                placement.y = kRowCenters[rowCount % 2] - placement.height / 2;
                x += placement.width + gap;
                rooms.back().push_back(placement);
            }
            ++rowCount;
            row.clear();
            used = 0;
        };

        for(const Painting* painting : paintings) {
            const int t = static_cast<int>(PixelArt::FrameThickness(static_cast<u32>(painting->columns), static_cast<u32>(painting->rows)));
            Placement placement{painting, finished.contains(painting->id), 0, 0, painting->columns + t * 2, painting->rows + t * 2};
            if(!row.empty() && used + placement.width + kSmallestGap * static_cast<int>(row.size()) > kWallWidth - kMargin * 2)
                flush();
            used += placement.width;
            row.push_back(placement);
        }
        flush();
        return rooms;
    }
}    // namespace Gallery
