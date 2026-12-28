#include "Game/Gallery.hpp"
#include "Game/PaintSession.hpp"
#include "Game/PaintingCatalog.hpp"
#include "Game/Reveal.hpp"
#include "Game/SaveData.hpp"
#include "Game/TextLayout.hpp"

#include <Tsukino/Core/Testing/UnitTest.hpp>

#include <filesystem>
#include <fstream>
#include <set>

using Tsukino::Core::Math::Random;

TEST(EveryPixelIsPaintedExactlyOnce) {
    Random        random(1);
    PaintSession  session(17 * 13, "", random);
    std::set<u32> seen;
    while(const auto pixel = session.PaintNext()) {
        CHECK(*pixel < 17 * 13);
        CHECK(seen.insert(*pixel).second);
    }
    CHECK(seen.size() == 17 * 13);
    CHECK(session.IsComplete());
}

TEST(ResumingNeitherRepeatsNorSkips) {
    Random        random(2);
    std::set<u32> seen;
    std::string   progress;
    // 7画素ごとに中断して再開する（31画素なので、4画素で割り切れない端数も通る）
    for(int run = 0; run < 5; ++run) {
        PaintSession session(31, progress, random);
        CHECK(session.PaintedCount() == seen.size());
        for(int i = 0; i < 7; ++i) {
            if(const auto pixel = session.PaintNext())
                CHECK(seen.insert(*pixel).second);
        }
        progress = session.Progress();
    }
    CHECK(seen.size() == 31);
    CHECK(PaintSession(31, progress, random).IsComplete());
}

TEST(ClicksAfterCompletionDoNothing) {
    Random       random(3);
    PaintSession session(1, "", random);
    CHECK(session.PaintNext().has_value());
    CHECK(!session.PaintNext().has_value());
    CHECK(session.PaintedCount() == 1);
}

TEST(ProgressThatDoesNotFitStartsBlank) {
    Random random(4);
    CHECK(PaintSession(16, "ffffff", random).PaintedCount() == 0);
    CHECK(PaintSession(16, "zz!!", random).PaintedCount() == 0);
    CHECK(PaintSession(16, "ffff", random).IsComplete());
    CHECK(!PaintSession().IsComplete());
}

TEST(RepeatedPaintingsAreCounted) {
    SaveData data;
    data.AddFinished("wave", "2026-01-01");
    data.AddFinished("pearl", "2026-01-02");
    data.AddFinished("wave", "2026-01-03");
    CHECK(data.finished.size() == 2);
    CHECK(data.Find("wave")->count == 2);
    CHECK(data.Find("wave")->firstDate == "2026-01-01");
    CHECK(data.Find("none") == nullptr);
}

namespace {
    struct TemporarySave {
        std::filesystem::path folder = std::filesystem::temp_directory_path() / "IdleAtelierTests";
        std::string           path   = (folder / "save.json").string();
        TemporarySave() {
            std::filesystem::remove_all(folder);
            std::filesystem::create_directories(folder);
        }
        ~TemporarySave() { std::filesystem::remove_all(folder); }
        void Overwrite(const std::string& text) const { std::ofstream(path, std::ios::trunc) << text; }
    };
}    // namespace

TEST(SaveRoundTrip) {
    TemporarySave temporary;
    SaveFile      file(temporary.path);
    SaveData      data;
    data.currentId   = "wave";
    data.progress    = "0f3";
    data.x           = -1200;
    data.hasPosition = true;
    data.topmost     = false;
    data.AddFinished("pearl", "2026-01-02");
    CHECK(file.Save(data));

    // 起動し直しても、同じ絵の回数は続きから数える
    SaveData again = file.Load();
    again.AddFinished("pearl", "2026-01-05");
    CHECK(file.Save(again));
    CHECK(file.Load().Find("pearl")->count == 2);
    CHECK(file.Load().Find("pearl")->firstDate == "2026-01-02");

    const SaveData loaded = file.Load();
    CHECK(loaded.currentId == "wave");
    CHECK(loaded.progress == "0f3");
    CHECK(loaded.x == -1200);
    CHECK(loaded.hasPosition);
    CHECK(!loaded.topmost);
    CHECK(loaded.Find("pearl") != nullptr);
}

TEST(PressesAreCountedByKindAndDay) {
    Records records;
    records.Add(Press::Click, "2026-12-31");
    records.Add(Press::Key, "2026-12-31");
    records.Add(Press::Key, "2027-01-02");
    CHECK(records.clicks == 1 && records.keys == 2);
    CHECK(records.since == "2026-12-31");

    const auto recent = records.Recent("2027-01-02", 4);    // 年をまたぎ、押さなかった日も並ぶ
    CHECK(recent.size() == 4);
    CHECK(recent[0].date == "2026-12-30" && recent[0].Total() == 0);
    CHECK(recent[1].clicks == 1 && recent[1].keys == 1);
    CHECK(recent[2].date == "2027-01-01" && recent[2].Total() == 0);
    CHECK(recent[3].clicks == 0 && recent[3].keys == 1);

    records.Add(Press::Click, "2026-12-31");    // 時計が戻っても、その日に足す
    CHECK(records.days.size() == 2 && records.days[0].clicks == 2);
}

TEST(OldDaysAreDroppedButTheTotalStays) {
    Records records;
    char    date[16];
    int     added = 0;
    for(int year = 2026; year < 2028; ++year) {
        for(int month = 1; month <= 12; ++month) {
            for(int day = 1; day <= 28; ++day, ++added) {
                std::snprintf(date, sizeof(date), "%04d-%02d-%02d", year, month, day);
                records.Add(Press::Click, date);
            }
        }
    }
    CHECK(records.clicks == static_cast<u32>(added));
    CHECK(records.days.size() == 366);
    CHECK(records.days.back().date == "2027-12-28");
    CHECK(records.since == "2026-01-01");
}

TEST(SettingsAndRecordsAreKept) {
    TemporarySave temporary;
    SaveFile      file(temporary.path);
    SaveData      data;
    data.settings.paintBy = PaintBy::Key;
    data.settings.size    = 2;
    data.settings.drops   = false;
    data.records.Add(Press::Key, "2026-12-28");
    CHECK(file.Save(data));

    SaveData loaded = file.Load();
    CHECK(loaded.settings.paintBy == PaintBy::Key && loaded.settings.size == 2 && !loaded.settings.drops);
    CHECK(loaded.settings.Accepts(Press::Key) && !loaded.settings.Accepts(Press::Click));
    loaded.records.Add(Press::Key, "2026-12-28");
    CHECK(loaded.records.keys == 2 && loaded.records.days.size() == 1);
}

TEST(SavesFromBeforeRecordsStillLoad) {
    TemporarySave temporary;
    temporary.Overwrite(R"({"atelier": {"currentId": "wave", "progress": "0f3", "finished": [
        {"id": "wave", "count": 2, "firstDate": "2026-12-27"}, {"id": "pearl", "count": 1, "firstDate": "2026-12-28"}],
        "hasPosition": true, "x": 12, "y": 34, "topmost": false}})");
    SaveData data = SaveFile(temporary.path).Load();
    CHECK(data.currentId == "wave" && data.progress == "0f3" && data.x == 12 && data.y == 34 && !data.topmost);
    CHECK(data.FinishedCount() == 3);
    CHECK(data.settings.paintBy == PaintBy::Both && data.settings.size == 1 && data.settings.drops);
    CHECK(data.records.clicks == 0 && data.records.since.empty());

    CHECK(data.Latest(5).front()->id == "pearl");
    data.AddFinished("wave", "2026-12-29");    // 描き直した絵が先頭へ来る
    CHECK(data.Latest(5).front()->id == "wave" && data.Latest(1).size() == 1);
    CHECK(data.Find("wave")->firstDate == "2026-12-27" && data.Find("wave")->lastDate == "2026-12-29");

    PaintingCatalog catalog;
    CHECK(catalog.Load("Assets/Data/Paintings.json", "paintings"));
    const Painting *wave = catalog.Find("wave"), *pearl = catalog.Find("pearl");
    CHECK(wave && pearl);
    CHECK(data.FinishedPixels(catalog) == static_cast<u32>(wave->columns * wave->rows * 3 + pearl->columns * pearl->rows));
}

TEST(BrokenSaveFallsBackToThePreviousOne) {
    TemporarySave temporary;
    SaveFile      file(temporary.path);
    SaveData      data;
    data.currentId = "first";
    CHECK(file.Save(data));
    data.currentId = "second";
    CHECK(file.Save(data));
    temporary.Overwrite("{ \"atelier\": { \"curr");
    CHECK(file.Load().currentId == "first");
}

TEST(MissingAndBrokenSavesStartFresh) {
    TemporarySave temporary;
    SaveFile      file(temporary.path);
    CHECK(file.Load().currentId.empty());
    temporary.Overwrite("not json");
    CHECK(file.Load().currentId.empty());
    CHECK(file.Load().topmost);
}

TEST(WrappingKeepsTheTextAndTheLineBreakRules) {
    // どの幅で折り返しても、文字は失われず、行の頭に句読点が来ない
    PaintingCatalog catalog;
    CHECK(catalog.Load("Assets/Data/Paintings.json", "paintings"));
    for(const Painting& painting : catalog.Rows()) {
        for(float width = 8.0f; width < 30.0f; width += 1.0f) {
            std::string joined;
            for(const std::string& line : TextLayout::Wrap(painting.note, width)) {
                CHECK(!line.empty());
                CHECK(TextLayout::Width(line) <= width);
                CHECK(!line.starts_with("、") && !line.starts_with("。") && !line.starts_with("」"));
                CHECK(!line.ends_with("「"));
                joined += line;
            }
            CHECK(joined == painting.note);
        }
    }
}

TEST(EveryPaintingHasAnOriginal) {
    PaintingCatalog catalog;
    CHECK(catalog.Load("Assets/Data/Paintings.json", "paintings"));
    for(const Painting& painting : catalog.Rows()) {
        CHECK(std::filesystem::exists(painting.original));
        CHECK(std::filesystem::exists(painting.image));
        CHECK(painting.columns > 0 && painting.columns <= 64 && painting.rows > 0 && painting.rows <= 64);
        CHECK(!painting.artist.empty() && !painting.era.empty());
        CHECK(painting.crop.size() == 4);
        CHECK(painting.crop[0] >= 0.0f && painting.crop[0] < painting.crop[2] && painting.crop[2] <= 1.0f);
        CHECK(painting.crop[1] >= 0.0f && painting.crop[1] < painting.crop[3] && painting.crop[3] <= 1.0f);
    }
}

TEST(RevealStartsAsPixelsAndEndsAsTheOriginal) {
    const PixelImage art(6, 4);
    for(const u32 cell : {1u, 2u, 5u, 8u}) {    // 2倍ずつで割り切れない細かさも通る
        PixelImage original(6 * cell, 4 * cell);
        for(u32 y = 0; y < original.height; ++y) {
            for(u32 x = 0; x < original.width; ++x) original.Set(x, y, {static_cast<u8>(x * 5), static_cast<u8>(y * 7), 90});
        }
        const Reveal reveal(art, original, cell, 5, 0);
        PixelImage   canvas(original.width, original.height);
        reveal.Draw(0.0f, canvas);
        CHECK(canvas.Get(0, 0).g == 255);
        reveal.Draw(reveal.Duration(), canvas);
        CHECK(canvas.pixels == original.pixels);
    }
}

namespace {
    Painting MakePainting(const std::string& id, const std::string& artist, int born, const std::string& movement, int year, int columns, int rows) {
        Painting painting;
        painting.id         = id;
        painting.title      = "題" + id;
        painting.artist     = artist;
        painting.artistBorn = born;
        painting.movement   = movement;
        painting.yearNumber = year;
        painting.columns    = columns;
        painting.rows       = rows;
        return painting;
    }
    std::string Ids(const std::vector<const Painting*>& paintings) {
        std::string ids;
        for(const Painting* painting : paintings) ids += painting->id;
        return ids;
    }
}    // namespace

TEST(GalleryFiltersAndSorts) {
    const std::vector<Painting> paintings = {MakePainting("a", "モネ", 1840, "印象派", 1899, 48, 40),
                                             MakePainting("b", "ゴッホ", 1853, "ポスト印象派", 1889, 48, 40),
                                             MakePainting("c", "モネ", 1840, "印象派", 1872, 48, 40),
                                             MakePainting("d", "ドガ", 1834, "印象派", 1876, 48, 40)};
    SaveData save;
    for(const char* id : {"c", "a", "b", "b"}) save.AddFinished(id, "2026-01-01");

    GalleryQuery query;
    CHECK(Ids(Gallery::Select(paintings, save, query)) == "bac");
    query.sorting = Sorting::Oldest;
    CHECK(Ids(Gallery::Select(paintings, save, query)) == "cab");
    query.holding = Holding::All;
    CHECK(Ids(Gallery::Select(paintings, save, query)) == "cabd");
    query.sorting = Sorting::YearUp;
    CHECK(Ids(Gallery::Select(paintings, save, query)) == "cdba");
    query.sorting = Sorting::Repeated;
    CHECK(Ids(Gallery::Select(paintings, save, query)) == "bacd");
    query.sorting             = Sorting::Fame;
    query.At(Facet::Movement) = "印象派";
    CHECK(Ids(Gallery::Select(paintings, save, query)) == "acd");
    query.At(Facet::Artist) = "ドガ";
    CHECK(Ids(Gallery::Select(paintings, save, query)) == "d");
    query.holding = Holding::Finished;
    CHECK(Gallery::Select(paintings, save, query).empty());

    // 目録は、ほかの見出しの条件だけを受ける
    const auto artists = Gallery::Index(paintings, save, query, Facet::Artist, IndexOrder::Number);
    CHECK(artists.size() == 2);
    CHECK(artists[0].name == "モネ" && artists[0].finished == 2 && artists[0].total == 2);
    CHECK(artists[1].name == "ドガ" && artists[1].finished == 0);
    CHECK(Gallery::Index(paintings, save, query, Facet::Artist, IndexOrder::Year)[0].name == "ドガ");
}

TEST(EveryPaintingHangsOnceInsideTheWall) {
    PaintingCatalog catalog;
    CHECK(catalog.Load("Assets/Data/Paintings.json", "paintings"));
    GalleryQuery query;
    query.holding = Holding::All;
    std::set<std::string> hung;
    for(const Sorting sorting : {Sorting::Fame, Sorting::Title, Sorting::YearUp}) {
        query.sorting = sorting;
        hung.clear();
        for(const Room& room : Gallery::Hang(Gallery::Select(catalog.Rows(), {}, query), {})) {
            CHECK(!room.empty());
            for(const Placement& a : room) {
                CHECK(hung.insert(a.painting->id).second);
                CHECK(a.x >= 0 && a.x + a.width <= Gallery::kWallWidth);
                CHECK(a.y >= 20 && a.y + a.height <= Gallery::kWallHeight - Gallery::kFloorRows);
                for(const Placement& b : room)
                    CHECK(&a == &b || a.x + a.width <= b.x || b.x + b.width <= a.x || a.y + a.height <= b.y || b.y + b.height <= a.y);
            }
        }
        CHECK(hung.size() == catalog.Rows().size());
    }
}
