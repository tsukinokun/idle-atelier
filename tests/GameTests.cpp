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

    const SaveData loaded = file.Load();
    CHECK(loaded.currentId == "wave");
    CHECK(loaded.progress == "0f3");
    CHECK(loaded.x == -1200);
    CHECK(loaded.hasPosition);
    CHECK(!loaded.topmost);
    CHECK(loaded.Find("pearl") != nullptr);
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
        CHECK(!painting.note.empty());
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
