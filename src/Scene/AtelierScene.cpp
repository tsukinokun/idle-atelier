#include "Scene/AtelierScene.hpp"
#include "Game/TextLayout.hpp"
#include "Platform/Startup.hpp"

#include <Tsukino/BuiltIn/ECS/Component/FontComponent.hpp>
#include <Tsukino/BuiltIn/ECS/Component/SpriteComponent.hpp>
#include <Tsukino/BuiltIn/ECS/Component/TransformComponent.hpp>
#include <Tsukino/BuiltIn/ECS/Component/UIRectComponent.hpp>
#include <Tsukino/Core/IO/FileSystem.hpp>
#include <Tsukino/Core/Input/InputSystem.hpp>
#include <Tsukino/Core/Log.hpp>
#include <Tsukino/Core/Math/Color.hpp>
#include <Tsukino/Engine/Asset/AssetManager.hpp>
#include <Tsukino/EngineIntegration/EngineAPI.hpp>
#include <Tsukino/EngineIntegration/EngineContext.hpp>
#include <Tsukino/EngineIntegration/Scene/SceneHelpers.hpp>
#include <Tsukino/Renderer/RenderResources.hpp>
#include <Tsukino/Renderer/Renderer.hpp>

#include <SDL3/SDL_mouse.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <memory>
#include <random>
#include <semaphore>

using namespace Tsukino::EngineIntegration;
using namespace Tsukino::BuiltIn::ECS;
using Tsukino::Core::Window;
using Tsukino::Core::Math::Color::FromSrgb8;
using Tsukino::Input::KeyCode;

namespace {
    using Gallery::kFloorRows;
    using Gallery::kWallHeight;
    using Gallery::kWallWidth;

    constexpr std::array<const char*, 6> kFacetNames   = {"作家", "流派", "時代", "国", "主題", "所蔵先"};
    constexpr std::array<const char*, 3> kHoldingNames = {"収蔵した絵", "すべての絵", "まだの絵"};
    constexpr std::array<const char*, 8> kSortingNames = {
        "新しく収蔵した順", "先に収蔵した順", "制作の古い順", "制作の新しい順", "作家順", "題名順", "名高い順", "何枚も描いた順"};
    constexpr std::array<const char*, 3> kIndexOrderNames = {"点数順", "名前順", "年代順"};

    constexpr float kSaveInterval   = 5.0f;    // 秒
    constexpr float kHungGuard      = 1.0f;    // 完成した直後の連打で、次の絵へ進めてしまわないための間（秒）
    constexpr int   kDragThreshold  = 4;       // これより動いたらクリックではなく移動
    constexpr int   kCaptionPadding = 11;
    constexpr int   kMenuHeight     = 24;      // 絵の下の「画廊　記録　設定」（拡大率100%でのピクセル。以下も同じ）
    constexpr int   kPanelWidth     = 360;     // 記録と設定の画面
    constexpr int   kPanelMargin    = 20;
    constexpr int   kSettleFrames   = 3;       // 変わったあとに描く回数

    constexpr float kFallTime    = 0.22f;    // 絵具が画布に落ちるまで（秒）
    constexpr float kSplashTime  = 0.42f;    // しぶきと照りが消えるまで
    constexpr int   kMaxDrops    = 24;       // これより多く重なったら、演出なしで塗る
    constexpr float kCaptionFade = 0.60f;    // 札が現れるまで
    constexpr float kHungSide    = 240.0f;    // 完成した絵の長辺。小品もここまで寄って見せる（拡大率100%でのピクセル）

    // 札の中の縦の位置（拡大率100%でのピクセル）
    constexpr float kTitleLine = 19.0f;    // 題が2行以上のとき、下の行をずらす幅
    constexpr float kNoteTop   = 68.0f;    // 題が1行のとき
    constexpr float kNoteLine  = 16.5f;
    constexpr float kNoteSize  = 10.5f;

    const hlslpp::float4 kInk   = FromSrgb8(48, 43, 38);
    const hlslpp::float4 kFaint = FromSrgb8(112, 103, 92);
    const hlslpp::float4 kPaper = FromSrgb8(243, 239, 229);
    const hlslpp::float4 kOnWall  = FromSrgb8(106, 96, 84);    // 壁に直に書いた、控えめな文字
    const hlslpp::float4 kOnFloor = FromSrgb8(205, 194, 176);
    const hlslpp::float4 kOnWood  = FromSrgb8(226, 214, 192);

    // 小品も指しやすいよう、小さい絵ほど1画素を少し大きく見せる
    int EaselPixel(const PixelImage& art) {
        const u32 side = std::max(art.width, art.height);
        return side >= 44 ? 4 : side >= 28 ? 5 : 6;
    }

    // ドット絵を、そのままの見た目で大きくする
    PixelImage Enlarge(const PixelImage& art, u32 width, u32 height) {
        PixelImage image(width, height);
        for(u32 y = 0; y < height; ++y) {
            for(u32 x = 0; x < width; ++x) image.Set(x, y, art.Get(x * art.width / width, y * art.height / height));
        }
        return image;
    }

    // 原画のうち、ドット絵にした範囲を width × height に縮める。読めなければ空の画像。どのスレッドから呼んでもよい
    PixelImage LoadOriginalPart(const Painting& painting, u32 width, u32 height) {
        PixelImage                  image;
        Tsukino::Asset::ImagePixels original;
        if(painting.crop.size() != 4 || !Tsukino::Asset::LoadImagePixels(Tsukino::Core::Path(painting.original), original))
            return image;
        const auto at    = [](float ratio, u32 side) { return static_cast<u32>(std::lround(ratio * static_cast<float>(side))); };
        const u32  left  = at(painting.crop[0], original.width), top = at(painting.crop[1], original.height);
        const u32  right = at(painting.crop[2], original.width), bottom = at(painting.crop[3], original.height);
        image.width      = width;
        image.height     = height;
        image.pixels     = Tsukino::Asset::ResizeImagePixels(original, left, top, right - left, bottom - top, width, height).pixels;
        return image;
    }

    // 18432 → 18,432
    std::string Grouped(u32 number) {
        std::string text = std::to_string(number);
        for(int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3) text.insert(static_cast<std::size_t>(i), ",");
        return text;
    }

    std::string Credit(const Painting& painting) { return painting.artist + "　" + painting.year; }

    // 2026-12-27 → 2026年12月27日
    std::string JapaneseDate(const std::string& date) {
        int year = 0, month = 0, day = 0;
        if(sscanf_s(date.c_str(), "%d-%d-%d", &year, &month, &day) != 3)
            return date;
        return std::to_string(year) + "年" + std::to_string(month) + "月" + std::to_string(day) + "日";
    }

    // 2026-12-27 → 12月27日
    std::string ShortDate(const std::string& date) {
        const std::string text = JapaneseDate(date);
        const auto        year = text.find("年");
        return year == std::string::npos ? text : text.substr(year + std::string("年").size());
    }
}    // namespace

AtelierScene::AtelierScene(std::string savePath)
    : m_file(std::move(savePath))
    , m_random((static_cast<Tsukino::u64>(std::random_device{}()) << 32u) | std::random_device{}()) {}

// ---------------------------------------------------------------- 起動と終了

void AtelierScene::OnInitialize(EngineAPI&) {
    AddDefaultSystems(m_scene);
    AddDefaultUISystems(m_scene);
    AddUICamera(m_scene, hlslpp::float2(0, 0));    // UI の座標 = 窓のピクセル

    EngineContext& context = GetEngineContext(m_scene);
    context.renderer->SetClearColor(0.0f, 0.0f, 0.0f, 1.0f);

    if(Tsukino::IO::FileSystem::Exists(Tsukino::Core::Path("Assets/Fonts/Caption.dfont")))
        m_font = LoadAsset(m_scene, "Assets/Fonts/Caption.dfont");

    if(!m_catalog.Load("Assets/Data/Paintings.json", "paintings") || m_catalog.Rows().empty()) {
        Tsukino::Core::Log::Error("No paintings can be shown: " + m_catalog.Error());
        context.window->RequestClose();
        return;
    }

    m_save = m_file.Load();
    context.window->SetTopmost(m_save.topmost);
    if(m_catalog.Find(m_save.currentId))
        StartPainting(m_save.currentId, m_save.progress);
    else
        StartRandomPainting();

    m_ready     = true;
    m_requested = Home();
    m_sinceCompletion = kHungGuard;
    Show(m_requested);
}

void AtelierScene::OnUpdate(EngineAPI&, float deltaTime) {
    m_scene.Update(deltaTime);
}

void AtelierScene::OnExit() {
    if(m_ready)
        Save();
    Clear();
}

void AtelierScene::Save() {
    if(m_painting) {
        m_save.currentId = m_painting->id;
        m_save.progress  = m_session.Progress();
    }
    m_unsaved   = !m_file.Save(m_save);
    m_sinceSave = 0.0f;
}

void AtelierScene::SetTopmost(bool topmost) {
    m_save.topmost = topmost;
    m_unsaved      = true;
    GetEngineContext(m_scene).window->SetTopmost(topmost);
    if(onTopmostChanged)
        onTopmostChanged(topmost);
    if(m_view == View::Settings)
        Show(View::Settings);
}

// ---------------------------------------------------------------- 絵を塗る

void AtelierScene::StartPainting(const std::string& id, const std::string& progress) {
    m_painting            = m_catalog.Find(id);
    const PixelImage& art = Artwork(*m_painting);
    m_session             = PaintSession(art.width * art.height, progress, m_random);
}

void AtelierScene::StartRandomPainting() {
    const auto& rows = m_catalog.Rows();
    StartPainting(rows[m_random.NextIndex(static_cast<u32>(rows.size()))].id, "");
    m_unsaved = true;
}

void AtelierScene::OnPressAnywhere(Press press) {
    if(!m_ready || !m_save.settings.Accepts(press))
        return;
    m_save.records.Add(press, Today());
    m_unsaved        = true;
    m_recordsChanged = true;
    const auto pixel = m_session.PaintNext();
    if(!pixel)
        return;
    m_lastPixel = *pixel;
    if(m_view == View::Easel && m_save.settings.drops && static_cast<int>(m_drops.size()) < kMaxDrops)
        AddDrop(*pixel);
    else
        PaintPixel(*pixel);

    if(m_session.IsComplete()) {
        m_save.AddFinished(m_painting->id, Today());
        m_sinceCompletion = 0.0f;
        Save();
        if(m_view != View::Wall && m_view != View::Index && m_view != View::Detail)
            m_findId = m_painting->id;    // 次に壁を開いたら、掛かったばかりの部屋から見せる
        m_revealPending = true;
        if(m_view == View::Wall)
            Show(View::Wall);    // 掛かった絵を足す
    }
}

void AtelierScene::PaintPixel(u32 pixel) {
    if(m_view != View::Easel || !m_canvas.IsValid())
        return;
    const PixelImage& art = Artwork(*m_painting);
    const u32         t   = PixelArt::FrameThickness(art.width, art.height);
    const u32         x = pixel % art.width, y = pixel / art.width;
    GetEngineContext(m_scene).renderer->GetResources().UpdateTexture(m_canvas, x + t, y + t, 1, 1, &art.pixels[pixel * 4], 4);
    m_dirty = true;
}

const PixelImage& AtelierScene::Artwork(const Painting& painting) {
    const auto found = m_artworks.find(painting.id);
    if(found != m_artworks.end())
        return found->second;

    PixelImage                  image(static_cast<u32>(painting.columns), static_cast<u32>(painting.rows));
    Tsukino::Asset::ImagePixels pixels;
    if(Tsukino::Asset::LoadImagePixels(Tsukino::Core::Path(painting.image), pixels) && pixels.width == image.width && pixels.height == image.height)
        image.pixels = std::move(pixels.pixels);
    else
        Tsukino::Core::Log::Error("The size of " + painting.image + " does not match Paintings.json. The painting is shown blank.");
    return m_artworks.emplace(painting.id, std::move(image)).first->second;
}

PixelImage AtelierScene::OriginalPart(const Painting& painting, u32 width, u32 height) {
    PixelImage image = LoadOriginalPart(painting, width, height);
    return image.pixels.empty() ? Enlarge(Artwork(painting), width, height) : image;    // 読めないときは、ドット絵のまま見せる
}

// ---------------------------------------------------------------- 絵具が落ちる

void AtelierScene::AddDrop(u32 pixel) {
    Drop drop;
    drop.pixel       = pixel;
    const auto quad  = [this](int order) { return CreateUIPanel(m_scene, hlslpp::float2(0, 0), hlslpp::float2(0, 0), hlslpp::float4(0, 0, 0, 0), entt::null, order); };
    drop.shadow      = quad(1);
    drop.paint       = quad(3);
    for(auto& speck : drop.specks) speck = quad(2);
    m_drops.push_back(drop);
}

void AtelierScene::SetQuad(Tsukino::ECS::Entity entity, float centerX, float centerY, float size, const hlslpp::float4& color) {
    auto& registry     = m_scene.GetRegistry();
    auto& transform    = registry.GetComponent<TransformComponent>(entity);
    transform.position = hlslpp::float3(centerX - size * 0.5f, centerY - size * 0.5f, 0.0f);
    transform.dirty    = true;
    registry.GetComponent<UIRectComponent>(entity).size      = hlslpp::float2(size, size);
    registry.GetComponent<SpriteComponent>(entity).tintColor = color;
}

void AtelierScene::UpdateDrops(float deltaTime) {
    if(m_drops.empty())
        return;
    const PixelImage& art  = Artwork(*m_painting);
    const u32         t    = PixelArt::FrameThickness(art.width, art.height);
    const float       cell = static_cast<float>(m_cell);
    m_dirty                = true;

    for(Drop& drop : m_drops) {
        drop.age += deltaTime;
        const u32   column = drop.pixel % art.width, row = drop.pixel / art.width;
        const float x = (static_cast<float>(column + t) + 0.5f) * cell, y = (static_cast<float>(row + t) + 0.5f) * cell;
        const Rgb   rgb    = art.Get(column, row);
        const auto  tinted = [&](float alpha, float shade = 1.0f) {
            const auto     dim   = [shade](u8 value) { return static_cast<u8>(static_cast<float>(value) * shade); };
            hlslpp::float4 color = FromSrgb8(dim(rgb.r), dim(rgb.g), dim(rgb.b));
            color.w              = alpha;
            return color;
        };

        if(!drop.landed && drop.age >= kFallTime) {
            drop.landed = true;
            PaintPixel(drop.pixel);
        }
        if(!drop.landed) {
            // 手前から奥へ落ちる。影は画布の上で濃く、小さくなる
            const float near = 1.0f - drop.age / kFallTime;
            const float high = near * near;
            SetQuad(drop.paint, x, y - cell * 3.0f * high, cell * (1.0f + 2.4f * high), tinted(1.0f - 0.25f * high));
            SetQuad(drop.shadow, x + cell * 0.5f * high, y + cell * 0.7f * high, cell * (1.2f + 1.6f * high), hlslpp::float4(0, 0, 0, 0.50f - 0.30f * high));
            continue;
        }

        const float after = std::min(1.0f, (drop.age - kFallTime) / kSplashTime);
        const float ease  = 1.0f - (1.0f - after) * (1.0f - after);
        SetQuad(drop.shadow, x, y, 0.0f, hlslpp::float4(0, 0, 0, 0));
        SetQuad(drop.paint, x, y, cell * (1.2f + 1.2f * ease), hlslpp::float4(1.0f, 0.96f, 0.88f, 0.65f * (1.0f - after)));
        // しぶきは少し濃くして、淡い絵具でも画布に埋もれないようにする
        for(std::size_t i = 0; i < drop.specks.size(); ++i) {
            const float angle = static_cast<float>(drop.pixel % 97) * 0.9f + static_cast<float>(i) * 2.2f;
            const float reach = cell * (0.7f + (1.4f + 0.45f * static_cast<float>(i)) * ease);
            SetQuad(drop.specks[i], x + std::cos(angle) * reach, y + std::sin(angle) * reach + cell * 0.7f * after * after, cell * (0.70f - 0.35f * after),
                    tinted(1.0f - after * after, 0.82f));
        }
    }

    std::erase_if(m_drops, [this](const Drop& drop) {
        if(drop.age < kFallTime + kSplashTime)
            return false;
        auto& registry = m_scene.GetRegistry();
        registry.DestroyEntity(drop.paint);
        registry.DestroyEntity(drop.shadow);
        for(const auto speck : drop.specks) registry.DestroyEntity(speck);
        return true;
    });
}

// ---------------------------------------------------------------- 本物の絵に変わる

void AtelierScene::UpdateReveal(float deltaTime) {
    if(m_revealing) {
        m_revealTime += deltaTime;
        m_reveal.Draw(m_revealTime, m_revealImage);
        GetEngineContext(m_scene).renderer->GetResources().UpdateTexture(
            m_revealTexture, 0, 0, m_revealImage.width, m_revealImage.height, m_revealImage.pixels.data(), m_revealImage.width * 4);
        m_dirty = true;
        if(m_revealTime >= m_reveal.Duration()) {
            m_revealing       = false;
            m_revealPending   = false;
            m_sinceCompletion = 0.0f;
        }
    } else if(m_captionAlpha < 1.0f) {
        SetCaptionAlpha(std::min(1.0f, m_captionAlpha + deltaTime / kCaptionFade));
    }
}

void AtelierScene::SetCaptionAlpha(float alpha) {
    m_captionAlpha = alpha;
    m_dirty        = true;
    auto& registry = m_scene.GetRegistry();
    for(const Tsukino::ECS::Entity entity : m_caption) {
        if(registry.HasComponent<FontComponent>(entity))
            registry.GetComponent<FontComponent>(entity).color.w = alpha;
        else
            registry.GetComponent<SpriteComponent>(entity).tintColor.w = alpha;
    }
}

// ---------------------------------------------------------------- 毎フレーム

bool AtelierScene::Tick(float deltaTime) {
    if(!m_ready)
        return true;

    m_sinceCompletion += deltaTime;
    m_sinceSave += deltaTime;
    if(m_unsaved && m_sinceSave >= kSaveInterval)
        Save();

    HandlePointer();
    UpdateDrops(deltaTime);
    UpdateReveal(deltaTime);
    UpdateLoading();
    if(m_view == View::Easel && m_requested == View::Easel && m_session.IsComplete() && m_drops.empty())
        m_requested = View::Hung;    // 最後の1滴が落ちきってから
    // 記録を見ている間も、押せば数字が進む
    m_sinceRecords += deltaTime;
    if(m_view == View::Records && m_recordsChanged && m_sinceRecords >= 1.0f && !m_pressed)
        Show(m_requested);
    if(m_requested != m_view)
        Show(m_requested);

    // 描いた画面が実際に出るのは次の描画の頭なので、変わったあとも少し描き続ける
    if(m_dirty)
        m_framesToDraw = kSettleFrames;
    m_dirty = false;
    return m_framesToDraw > 0 && m_framesToDraw-- > 0;
}

bool AtelierScene::TakeBoundsChanged() {
    const bool changed = m_boundsChanged;
    m_boundsChanged    = false;
    return changed;
}

void AtelierScene::HandlePointer() {
    EngineContext& context = GetEngineContext(m_scene);
    const auto&    input   = *context.inputSystem;
    int            cursorX = 0, cursorY = 0;
    Window::GetCursorScreenPosition(&cursorX, &cursorY);

    const bool enlarged = m_view == View::Wall || m_view == View::Index || m_view == View::Detail;
    const bool panel    = m_view == View::Records || m_view == View::Settings;
    if(input.IsKeyPressed(KeyCode::RButton) || ((enlarged || panel) && input.IsKeyPressed(KeyCode::Escape))) {
        // 右クリックで1段戻る。額縁のときは壁を開く
        if(m_view == View::Detail || m_view == View::Index)
            m_requested = View::Wall;
        else if(m_view == View::Wall || panel)
            m_requested = Home();
        else
            m_requested = View::Wall;
        m_pressed = false;
        return;
    }

    if(enlarged) {
        const float wheel = input.GetWheelDelta();
        const int   step  = wheel < 0.0f || input.IsKeyPressed(KeyCode::Right) ? 1 : wheel > 0.0f || input.IsKeyPressed(KeyCode::Left) ? -1 : 0;
        if(step != 0 && m_view == View::Wall)
            OpenRoom(m_room + step);
        else if(step != 0 && m_view == View::Detail)
            StepDetail(step);
        else if(const int page = std::clamp(m_page + step, 1, m_pages); m_view == View::Index && page != m_page) {
            m_page = page;
            Show(View::Index);
        }
    }

    if(input.IsKeyPressed(KeyCode::LButton)) {
        m_pressed     = true;
        m_dragged     = false;
        m_pressX      = cursorX;
        m_pressY      = cursorY;
        m_pressBounds = context.window->GetBounds();
    }
    if(m_pressed) {
        const int dx = cursorX - m_pressX, dy = cursorY - m_pressY;
        m_dragged    = m_dragged || std::abs(dx) > kDragThreshold || std::abs(dy) > kDragThreshold;
        if(m_dragged) {
            Window::ScreenRect bounds = context.window->GetBounds();
            bounds.x                  = m_pressBounds.x + dx;
            bounds.y                  = m_pressBounds.y + dy;
            context.window->SetBounds(bounds);
            if(!enlarged) {
                m_save.x           = bounds.x;
                m_save.y           = bounds.y;
                m_save.hasPosition = true;
                m_unsaved          = true;
            }
        }
        if(!input.IsKeyDown(KeyCode::LButton)) {
            m_pressed = false;
            if(!m_dragged)
                OnClicked(m_pressX - m_pressBounds.x, m_pressY - m_pressBounds.y);
        }
    }

    // 押せる絵の上でだけ、カーソルを手にする
    const Window::ScreenRect bounds = context.window->GetBounds();
    const int                x = cursorX - bounds.x, y = cursorY - bounds.y;
    const bool               hand = SpotAt(x, y) != nullptr;
    if(hand != m_handCursor) {
        static SDL_Cursor* s_Hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
        SDL_SetCursor(hand ? s_Hand : SDL_GetDefaultCursor());
        m_handCursor = hand;
    }
}

AtelierScene::Spot* AtelierScene::SpotAt(int x, int y) {
    const auto found = std::find_if(m_spots.begin(), m_spots.end(), [&](const Spot& s) {
        return x >= s.x && y >= s.y && x < s.x + s.width && y < s.y + s.height;
    });
    return found != m_spots.end() ? &*found : nullptr;
}

void AtelierScene::OnClicked(int x, int y) {
    if(const Spot* spot = SpotAt(x, y)) {
        const auto action = spot->action;    // 呼ぶと m_spots が作り直されることがある
        action();
        return;
    }
    switch(m_view) {
    case View::Hung:
        // 下の項目を押し損ねたときに、次の絵へ進めてしまわない
        if(!m_revealing && m_sinceCompletion >= kHungGuard && y < m_nextBottom) {
            StartRandomPainting();
            Save();
            m_requested = View::Easel;
        }
        break;
    case View::Detail:
        m_requested = View::Wall;
        break;
    default:
        break;    // 制作中の絵を塗るのは OnPressAnywhere
    }
}

// ---------------------------------------------------------------- 見た目

int AtelierScene::Scaled(float value) const {
    return static_cast<int>(std::lround(value * GetEngineContext(const_cast<Tsukino::ECS::Scene&>(m_scene)).window->GetDisplayScale()));
}

void AtelierScene::OpenRoom(int room) {
    room = std::clamp(room, 1, m_rooms);
    if(room == m_room && m_view == View::Wall)
        return;
    m_room = room;
    if(m_view == View::Wall)
        Show(View::Wall);
    else
        m_requested = View::Wall;
}

void AtelierScene::Show(View view) {
    Clear();
    m_view = m_requested = view;
    switch(view) {
    case View::Easel:
        BuildEasel();
        break;
    case View::Hung:
        BuildHung();
        break;
    case View::Wall:
        BuildWall();
        break;
    case View::Index:
        BuildIndex();
        break;
    case View::Detail:
        BuildDetail();
        break;
    case View::Records:
        BuildRecords();
        break;
    case View::Settings:
        BuildSettings();
        break;
    }
    m_dirty = true;
}

void AtelierScene::Clear() {
    // システムの外（Tick の中）なので、その場で消してよい。次の描画に前の画面が残らない
    for(const Tsukino::ECS::Entity entity : m_entities) m_scene.GetRegistry().DestroyEntity(entity);
    m_entities.clear();
    for(const Drop& drop : m_drops) {
        m_scene.GetRegistry().DestroyEntity(drop.paint);
        m_scene.GetRegistry().DestroyEntity(drop.shadow);
        for(const auto speck : drop.specks) m_scene.GetRegistry().DestroyEntity(speck);
    }
    m_drops.clear();
    m_caption.clear();
    m_captionAlpha = 1.0f;
    m_revealing    = false;    // 途中で壁を開いても、戻ってくれば最初から見られる
    for(const auto texture : m_textures) GetEngineContext(m_scene).renderer->GetResources().DestroyTexture(texture);
    m_textures.clear();
    m_spots.clear();
    m_canvas = {};
    if(m_loadingCanceled)
        *m_loadingCanceled = true;
    m_loading.clear();    // 読んでいる途中のもの（同時に2枚まで）だけは待つ
}

void AtelierScene::Resize(int width, int height, bool keepCenter) {
    Window&                  window = *GetEngineContext(m_scene).window;
    const Window::ScreenRect before = window.GetBounds();
    Window::ScreenRect       bounds{before.x, before.y, width, height};

    if(keepCenter) {
        bounds.x = before.x + (before.width - width) / 2;
        bounds.y = before.y + (before.height - height) / 2;
    } else if(m_save.hasPosition) {
        bounds.x = m_save.x;
        bounds.y = m_save.y;
    } else {
        // 初めての起動では、作業の邪魔になりにくい右下に置く
        const Window::ScreenRect area = window.GetWorkArea();
        bounds.x = area.x + area.width - width - Scaled(28);
        bounds.y = area.y + area.height - height - Scaled(28);
    }

    // 画面の外に出さない（画面を外した・解像度を変えたときも戻ってこられる）
    const Window::ScreenRect area = window.GetWorkArea(bounds);
    bounds.x                      = std::max(area.x, std::min(bounds.x, area.x + area.width - width));
    bounds.y                      = std::max(area.y, std::min(bounds.y, area.y + area.height - height));

    window.SetBounds(bounds);
    m_boundsChanged = true;
}

void AtelierScene::BuildEasel() {
    const PixelImage& art   = Artwork(*m_painting);
    const u32         t     = PixelArt::FrameThickness(art.width, art.height);
    constexpr int     kSizes[] = {-1, 0, 2};    // 小・中・大で、1画素の大きさに足す分
    const int         pixel = std::max(1, Scaled(static_cast<float>(EaselPixel(art) + kSizes[m_save.settings.size])));
    PixelImage        image = PixelArt::FramedCanvas(art.width, art.height, m_painting->frame);
    for(u32 i = 0; i < m_session.PixelCount(); ++i) {
        if(m_session.IsPainted(i))
            image.Set(i % art.width + t, i / art.width + t, art.Get(i % art.width, i / art.width));
    }
    const int width = static_cast<int>(image.width) * pixel, height = static_cast<int>(image.height) * pixel;
    const int grain = std::max(1, Scaled(2)), menu = Scaled(kMenuHeight);    // 札の1画素
    Resize(width, height + menu, false);
    m_cell   = pixel;
    m_canvas = AddImage(image, 0, 0, pixel, 0);
    const PixelImage plate = PixelArt::Plate(static_cast<u32>((width + grain - 1) / grain), static_cast<u32>((menu + grain - 1) / grain), m_painting->frame);
    AddImage(plate, 0, height, grain, 0);
    AddMenu(0, height, width, menu, kOnWood);
}

void AtelierScene::BuildHung() {
    const PixelImage& art     = Artwork(*m_painting);
    const u32         side    = std::max(art.width, art.height);
    const float       near    = std::max(static_cast<float>(EaselPixel(art)), std::ceil(kHungSide / static_cast<float>(side)));
    const int         pixel   = std::max(1, Scaled(near));
    const int         grain   = std::max(1, Scaled(4));    // 壁の1画素
    const int         margin  = Scaled(20);                // 額縁の周りに見せる壁
    const PixelImage  frame   = PixelArt::FramedCanvas(art.width, art.height, m_painting->frame);
    const Caption     caption = LayoutCaption(*m_painting, 236);
    const int         frameWidth = static_cast<int>(frame.width) * pixel, frameHeight = static_cast<int>(frame.height) * pixel;
    const int         columns = (std::max(frameWidth, caption.width) + margin * 2 + grain - 1) / grain;
    const int         menuY   = frameHeight + caption.height + margin * 2 + Scaled(10);
    const int         rows    = (menuY + Scaled(kMenuHeight + 8) + grain - 1) / grain;

    Resize(columns * grain, rows * grain, false);
    AddImage(PixelArt::Plaster(static_cast<u32>(columns), static_cast<u32>(rows), 0), 0, 0, grain, 0);
    AddImage(frame, margin, margin, pixel, 1);

    const int  inset  = margin + static_cast<int>(PixelArt::FrameThickness(art.width, art.height)) * pixel;
    const u32  width  = art.width * static_cast<u32>(pixel), height = art.height * static_cast<u32>(pixel);
    PixelImage picture = OriginalPart(*m_painting, width, height);
    if(m_revealPending) {
        m_reveal      = Reveal(art, std::move(picture), static_cast<u32>(pixel), m_lastPixel % art.width, m_lastPixel / art.width);
        m_revealImage = PixelImage(width, height);
        m_reveal.Draw(0.0f, m_revealImage);
        m_revealTexture = AddTexture(m_revealImage, inset, inset, static_cast<int>(width), static_cast<int>(height), true, 2);
        m_revealTime    = 0.0f;
        m_revealing     = true;
    } else {
        AddTexture(picture, inset, inset, static_cast<int>(width), static_cast<int>(height), true, 2);
    }
    AddCaption(*m_painting, caption, margin, frameHeight + margin * 2);
    if(m_revealPending)
        SetCaptionAlpha(0.0f);
    m_nextBottom = menuY - Scaled(10);
    AddMenu(margin - Scaled(12), menuY, Scaled(140), Scaled(kMenuHeight), kOnWall);
}

void AtelierScene::BuildWall() {
    Window&                  window = *GetEngineContext(m_scene).window;
    const Window::ScreenRect area   = window.GetWorkArea();
    const int pixel = std::max(1, std::min({Scaled(3), area.width * 9 / 10 / kWallWidth, area.height * 9 / 10 / kWallHeight}));

    Resize(kWallWidth * pixel, kWallHeight * pixel, true);
    AddImage(PixelArt::Plaster(kWallWidth, kWallHeight, kFloorRows), 0, 0, pixel, 0);
    AddHeader();

    const auto rooms = Gallery::Hang(Gallery::Select(m_catalog.Rows(), m_save, m_query), m_save);
    m_rooms          = std::max(1, static_cast<int>(rooms.size()));
    for(std::size_t i = 0; i < rooms.size() && !m_findId.empty(); ++i) {
        if(std::any_of(rooms[i].begin(), rooms[i].end(), [&](const Placement& p) { return p.painting->id == m_findId; }))
            m_room = static_cast<int>(i) + 1;
    }
    m_findId.clear();
    m_room = std::clamp(m_room, 1, m_rooms);

    m_loadingCanceled = std::make_shared<std::atomic<bool>>(false);
    std::unordered_map<std::string, PixelImage> hung;    // 前の部屋のものは手放す
    for(const Placement& p : rooms.empty() ? Room{} : rooms[static_cast<std::size_t>(m_room) - 1]) {
        const Painting& painting = *p.painting;
        const int       x = p.x * pixel, y = p.y * pixel;
        if(!p.finished) {
            AddImage(PixelArt::EmptySpot(static_cast<u32>(p.width), static_cast<u32>(p.height)), x, y, pixel, 1);
            continue;
        }
        const u32   columns = static_cast<u32>(painting.columns), lines = static_cast<u32>(painting.rows);
        const u32   width = columns * static_cast<u32>(pixel), height = lines * static_cast<u32>(pixel);
        PixelImage& picture = hung[painting.id];
        if(const auto kept = m_hung.find(painting.id); kept != m_hung.end() && kept->second.width == width && kept->second.height == height)
            picture = std::move(kept->second);
        const int inset = static_cast<int>(PixelArt::FrameThickness(columns, lines)) * pixel;
        AddImage(PixelArt::FramedCanvas(columns, lines, painting.frame), x, y, pixel, 1);
        const bool ready   = !picture.pixels.empty();
        const auto texture = AddTexture(ready ? picture : Enlarge(Artwork(painting), width, height), x + inset, y + inset, static_cast<int>(width),
                                        static_cast<int>(height), true, 2);
        if(!ready) {
            m_loading.push_back({painting.id, texture, std::async(std::launch::async, [&painting, width, height, canceled = m_loadingCanceled] {
                                     static std::counting_semaphore<> s_Slots(2);    // 使っている PC を重くしないよう、同時に2枚まで
                                     s_Slots.acquire();
                                     PixelImage loaded = *canceled ? PixelImage{} : LoadOriginalPart(painting, width, height);
                                     s_Slots.release();
                                     return loaded;
                                 })});
        }
        m_spots.push_back({x, y, p.width * pixel, p.height * pixel, [this, id = painting.id] {
                               m_detailId  = id;
                               m_requested = View::Detail;
                           }});
    }
    m_hung = std::move(hung);
    if(rooms.empty())
        AddText("この条件で掛かる絵は、まだありません", 14 * pixel, 56 * pixel, 14, kOnWall, 0, 3);

    const int textY = (kWallHeight - kFloorRows) * pixel + (kFloorRows * pixel - Scaled(13)) / 2 - Scaled(2);
    // 点数は、絞り込んだ条件の中で数える
    const auto count = [this](Holding holding) {
        GalleryQuery query = m_query;
        query.holding      = holding;
        return std::to_string(Gallery::Select(m_catalog.Rows(), m_save, query).size());
    };
    AddText("第" + std::to_string(m_room) + "室 / " + std::to_string(m_rooms) + "　　収蔵 " + count(Holding::Finished) + " / " + count(Holding::All) + " 点",
            14 * pixel, textY, 13, kOnFloor, 0, 3);
    AddHomeLink(textY, kOnFloor);
    const int right = (kWallWidth - 14) * pixel;
    if(m_room < m_rooms)
        AddLink("次の部屋", right - Scaled(52), textY, 13, kOnFloor, 0, [this] { OpenRoom(m_room + 1); });
    if(m_room > 1)
        AddLink("前の部屋", right - Scaled(128), textY, 13, kOnFloor, 0, [this] { OpenRoom(m_room - 1); });
}

// 読み終えた原画から順に、ドット絵と差し替える
void AtelierScene::UpdateLoading() {
    std::erase_if(m_loading, [this](Loading& loading) {
        if(loading.picture.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return false;
        PixelImage picture = loading.picture.get();
        if(!picture.pixels.empty()) {
            GetEngineContext(m_scene).renderer->GetResources().UpdateTexture(
                loading.texture, 0, 0, picture.width, picture.height, picture.pixels.data(), picture.width * 4);
            m_hung[loading.id] = std::move(picture);
            m_dirty            = true;
        }
        return true;
    });
}

// 壁の上の端。左に、いま何を掛けているか。右に、目録の見出し
void AtelierScene::AddHeader() {
    const int width = GetEngineContext(m_scene).window->GetBounds().width;
    const int left = width * 14 / kWallWidth, top = Scaled(16);

    int x = width - left;
    for(int i = static_cast<int>(Tab::Count) - 1; i >= 0; --i) {
        const Tab         tab    = static_cast<Tab>(i);
        const bool        facet  = i < static_cast<int>(Facet::Count);
        const std::string text   = facet ? kFacetNames[static_cast<std::size_t>(i)]
                                   : tab == Tab::Holding ? kHoldingNames[static_cast<std::size_t>(m_query.holding)]
                                                         : kSortingNames[static_cast<std::size_t>(m_query.sorting)];
        const bool        chosen = !facet || !m_query.values[static_cast<std::size_t>(i)].empty();
        const int         length = static_cast<int>(std::ceil(TextLayout::Width(text) * static_cast<float>(Scaled(12))));
        x -= length;
        AddLink(text, x, top, 12, chosen ? kInk : kOnWall, 0, [this, tab] { OpenIndex(tab); });
        if(m_view == View::Index && tab == m_tab) {
            // 開いている見出しの下に、墨で線を引く
            m_entities.push_back(CreateUIPanel(m_scene, hlslpp::float2(static_cast<float>(x), static_cast<float>(top + Scaled(18))),
                                               hlslpp::float2(static_cast<float>(length), static_cast<float>(std::max(1, Scaled(1)))), kInk, entt::null, 3));
        }
        x -= Scaled(tab == Tab::Holding ? 30 : 16);
    }

    std::string title;
    for(const std::string& value : m_query.values) {
        if(!value.empty())
            title += (title.empty() ? "" : "　") + value;
    }
    const int   clear = m_query.IsFiltered() ? Scaled(66) : 0;
    const float room  = static_cast<float>(x - left - clear - Scaled(8));
    const float text  = TextLayout::Width(title) * static_cast<float>(Scaled(15));
    AddText(title.empty() ? "全作品" : title, left, top - Scaled(2), 15, kInk, room, 3);
    if(clear > 0) {
        AddLink("条件を外す", left + static_cast<int>(std::min(text, room)) + Scaled(14), top + Scaled(2), 10.5f, kOnWall, 0, [this] {
            m_query.values = {};
            m_room         = 1;
            m_page         = 1;
            Show(m_view);
        });
    }
}

void AtelierScene::AddHomeLink(int y, const hlslpp::float4& color, int right) {
    const std::string text  = m_session.IsComplete() ? "描き上げた絵に戻る" : "制作中の絵に戻る";
    const int         width = static_cast<int>(std::ceil(TextLayout::Width(text) * static_cast<float>(Scaled(13))));
    const int         x     = right > 0 ? right - width : (GetEngineContext(m_scene).window->GetBounds().width - width) / 2;
    AddLink(text, x, y, 13, color, 0, [this] { m_requested = Home(); });
}

void AtelierScene::OpenIndex(Tab tab) {
    if(m_view == View::Index && m_tab == tab) {    // 同じ見出しをもう一度押したら、壁へ戻る
        m_requested = View::Wall;
        return;
    }
    m_tab  = tab;
    m_page = 1;
    if(m_view == View::Index)
        Show(View::Index);
    else
        m_requested = View::Index;
}

void AtelierScene::Choose(Facet facet, const std::string& value) {
    m_query.At(facet) = value;
    m_room            = 1;
    m_requested       = View::Wall;
}

void AtelierScene::BuildIndex() {
    const Window::ScreenRect bounds = GetEngineContext(m_scene).window->GetBounds();
    const int                pixel  = std::max(1, bounds.width / kWallWidth);
    AddImage(PixelArt::Plaster(kWallWidth, kWallHeight, kFloorRows), 0, 0, pixel, 0);
    AddHeader();

    struct Line {
        std::string           text, count;
        bool                  faint  = false;
        bool                  chosen = false;
        std::function<void()> action;
    };
    std::vector<Line> lines;
    const bool        isFacet = m_tab < Tab::Holding;
    if(isFacet) {
        const Facet facet = static_cast<Facet>(m_tab);
        lines.push_back({"すべて", "", false, m_query.At(facet).empty(), [this, facet] { Choose(facet, ""); }});
        for(const GalleryHeading& h : Gallery::Index(m_catalog.Rows(), m_save, m_query, facet, m_indexOrder)) {
            lines.push_back({h.name, std::to_string(h.finished) + " / " + std::to_string(h.total), h.finished == 0, m_query.At(facet) == h.name,
                             [this, facet, name = h.name] { Choose(facet, name); }});
        }
    } else if(m_tab == Tab::Holding) {
        for(std::size_t i = 0; i < kHoldingNames.size(); ++i) {
            lines.push_back({kHoldingNames[i], "", false, static_cast<std::size_t>(m_query.holding) == i, [this, i] {
                                 m_query.holding = static_cast<Holding>(i);
                                 m_room          = 1;
                                 m_requested     = View::Wall;
                             }});
        }
    } else {
        for(std::size_t i = 0; i < kSortingNames.size(); ++i) {
            lines.push_back({kSortingNames[i], "", false, static_cast<std::size_t>(m_query.sorting) == i, [this, i] {
                                 m_query.sorting = static_cast<Sorting>(i);
                                 m_room          = 1;
                                 m_requested     = View::Wall;
                             }});
        }
    }

    constexpr int kColumns = 4;
    const int     left     = 14 * pixel;
    const int     top      = Scaled(58);
    const int     step     = Scaled(23);
    const int     floor    = (kWallHeight - kFloorRows) * pixel;
    const int     perLine  = std::max(1, (floor - top - Scaled(8)) / step);
    const int     gutter   = Scaled(30);
    const int     width    = (bounds.width - left * 2 - gutter * (kColumns - 1)) / kColumns;
    const int     perPage  = perLine * kColumns;
    m_pages                = std::max(1, (static_cast<int>(lines.size()) + perPage - 1) / perPage);
    m_page                 = std::clamp(m_page, 1, m_pages);
    for(int i = (m_page - 1) * perPage; i < std::min(static_cast<int>(lines.size()), m_page * perPage); ++i) {
        const Line& line   = lines[static_cast<std::size_t>(i)];
        const int   place  = i - (m_page - 1) * perPage;
        const int   x      = left + place / perLine * (width + gutter);
        const int   y      = top + place % perLine * step;
        const int   digits = static_cast<int>(std::ceil(TextLayout::Width(line.count) * static_cast<float>(Scaled(11))));
        const int   count  = line.count.empty() ? 0 : std::max(Scaled(52), digits + Scaled(8));
        AddText(line.text, x, y, 13, line.faint ? kOnWall : kInk, static_cast<float>(width - count), 3);
        if(!line.count.empty())
            AddText(line.count, x + width - digits, y + Scaled(2), 11, kOnWall, 0, 3);
        if(line.chosen) {
            m_entities.push_back(CreateUIPanel(m_scene, hlslpp::float2(static_cast<float>(x - Scaled(8)), static_cast<float>(y + Scaled(2))),
                                               hlslpp::float2(static_cast<float>(Scaled(2)), static_cast<float>(Scaled(14))), kInk, entt::null, 3));
        }
        m_spots.push_back({x, y - Scaled(3), width, step, line.action});
    }

    const int textY = floor + (kFloorRows * pixel - Scaled(13)) / 2 - Scaled(2);
    AddHomeLink(textY, kOnFloor);
    if(isFacet) {
        int x = left;
        for(std::size_t i = 0; i < kIndexOrderNames.size(); ++i) {
            const bool chosen = static_cast<std::size_t>(m_indexOrder) == i;
            AddLink(kIndexOrderNames[i], x, textY, 13, chosen ? kPaper : kOnFloor, 0, [this, i] {
                m_indexOrder = static_cast<IndexOrder>(i);
                m_page       = 1;
                Show(View::Index);
            });
            x += Scaled(13) * 3 + Scaled(20);
        }
    }
    const int  right = bounds.width - left;
    const auto turn  = [this](int amount) {
        m_page += amount;
        Show(View::Index);
    };
    if(m_page < m_pages)
        AddLink("次のページ", right - Scaled(65), textY, 13, kOnFloor, 0, [turn] { turn(1); });
    if(m_page > 1)
        AddLink("前のページ", right - Scaled(154), textY, 13, kOnFloor, 0, [turn] { turn(-1); });
}

void AtelierScene::AddLink(const std::string& text, int x, int y, float size, const hlslpp::float4& color, float maxWidth, std::function<void()> action) {
    const int margin = Scaled(7);
    const int width  = static_cast<int>(std::ceil(TextLayout::Width(text) * static_cast<float>(Scaled(size))));
    AddText(text, x, y, size, color, maxWidth, 4);
    m_spots.push_back({x - margin, y - margin, width + margin * 2, Scaled(size) + margin * 2, std::move(action)});
}

// 拡大したまま、いまの並びの前後の絵へ移る
void AtelierScene::StepDetail(int step) {
    std::vector<const Painting*> paintings = Gallery::Select(m_catalog.Rows(), m_save, m_query);
    std::erase_if(paintings, [this](const Painting* p) { return !m_save.Find(p->id); });
    const auto current = std::find_if(paintings.begin(), paintings.end(), [this](const Painting* p) { return p->id == m_detailId; });
    if(current == paintings.end())
        return;
    const auto next = (current - paintings.begin()) + step;
    if(next < 0 || next >= static_cast<std::ptrdiff_t>(paintings.size()))
        return;
    m_detailId = paintings[static_cast<std::size_t>(next)]->id;
    m_findId   = m_detailId;    // 壁へ戻ったら、この絵のある部屋を見せる
    Show(View::Detail);
}

void AtelierScene::BuildDetail() {
    const Painting* painting = m_catalog.Find(m_detailId);
    if(!painting)
        return;
    const Window::ScreenRect bounds = GetEngineContext(m_scene).window->GetBounds();
    const int                wall   = std::max(1, bounds.width / kWallWidth);
    AddImage(PixelArt::Plaster(kWallWidth, kWallHeight, 0), 0, 0, wall, 0);

    // ここでは切り抜かず、原画の全体を見せる
    Tsukino::Asset::ImagePixels original;
    if(!Tsukino::Asset::LoadImagePixels(Tsukino::Core::Path(painting->original), original)) {
        const PixelImage& art = Artwork(*painting);
        original              = {art.width, art.height, art.pixels};
    }
    constexpr u32    kFrameSide = 56;    // 額縁のドットの細かさ。絵の長辺をこの数に分ける
    const u32        longer     = std::max(original.width, original.height);
    const u32        columns    = std::max(1u, (original.width * kFrameSide + longer / 2) / longer);
    const u32        rows       = std::max(1u, (original.height * kFrameSide + longer / 2) / longer);
    const PixelImage frame      = PixelArt::FramedCanvas(columns, rows, painting->frame);

    const Caption caption = LayoutCaption(*painting, 280);
    const int     gap     = Scaled(28);
    // 原画の画素が目立つほどには引き伸ばさない
    const int pixel  = std::max(1, std::min({(bounds.width - caption.width - gap * 3) / static_cast<int>(frame.width),
                                             bounds.height * 88 / 100 / static_cast<int>(frame.height),
                                             static_cast<int>(longer * 3 / 2 / kFrameSide)}));
    const int width  = static_cast<int>(frame.width) * pixel;
    const int height = static_cast<int>(frame.height) * pixel;
    const int x      = (bounds.width - width - gap - caption.width) / 2;
    const int y      = (bounds.height - height) / 2;
    AddImage(frame, x, y, pixel, 1);

    const int  inset        = static_cast<int>(PixelArt::FrameThickness(columns, rows)) * pixel;
    const u32  shownWidth   = columns * static_cast<u32>(pixel), shownHeight = rows * static_cast<u32>(pixel);
    PixelImage picture(std::min(shownWidth, original.width), std::min(shownHeight, original.height));
    picture.pixels = Tsukino::Asset::ResizeImagePixels(original, 0, 0, original.width, original.height, picture.width, picture.height).pixels;
    AddTexture(picture, x + inset, y + inset, static_cast<int>(shownWidth), static_cast<int>(shownHeight), true, 2);
    const int captionX = x + width + gap;
    const int captionY = std::min(y + height, bounds.height - gap) - caption.height;
    AddCaption(*painting, caption, captionX, captionY);

    const int right = bounds.width * (kWallWidth - 14) / kWallWidth;
    AddHomeLink(Scaled(16), kOnWall, right);
    AddLink("画廊に戻る", right - Scaled(13) * 14, Scaled(16), 13, kOnWall, 0, [this] { m_requested = View::Wall; });

    // 札の上に、同じ作家・同じ流派の絵へ行く文字
    int        linkY = captionY - Scaled(26);
    const auto link  = [&](const std::string& text, Facet facet) {
        AddLink(text, captionX, linkY, 11.5f, kOnWall, static_cast<float>(caption.width), [this, facet, value = Gallery::Value(*m_catalog.Find(m_detailId), facet)] {
            m_query.values = {};
            Choose(facet, value);
        });
        linkY -= Scaled(22);
    };
    if(!painting->movement.empty())
        link(painting->movement + "の部屋へ", Facet::Movement);
    link(painting->artist + "の部屋へ", Facet::Artist);
}

// ---------------------------------------------------------------- 絵の下の項目と、記録・設定

void AtelierScene::AddBar(int x, int y, int width, int height, const hlslpp::float4& color) {
    m_entities.push_back(CreateUIPanel(m_scene, hlslpp::float2(static_cast<float>(x), static_cast<float>(y)),
                                       hlslpp::float2(static_cast<float>(width), static_cast<float>(height)), color, entt::null, 3));
}

void AtelierScene::AddMenu(int left, int y, int width, int height, const hlslpp::float4& color) {
    constexpr std::array<std::pair<const char*, View>, 3> kItems = {{{"画廊", View::Wall}, {"記録", View::Records}, {"設定", View::Settings}}};
    const int size = Scaled(11);
    for(int i = 0; i < 3; ++i) {
        const int  x = left + width * i / 3, right = left + width * (i + 1) / 3;
        const View view = kItems[static_cast<std::size_t>(i)].second;
        AddText(kItems[static_cast<std::size_t>(i)].first, x + (right - x - size * 2) / 2, y + (height - size) / 2 - Scaled(2), 11, color, 0, 4);
        m_spots.push_back({x, y, right - x, height, [this, view] { m_requested = view; }});
    }
}

void AtelierScene::AddPanel(const std::string& title, int height) {
    const int grain   = std::max(1, Scaled(4));
    const int columns = (Scaled(kPanelWidth) + grain - 1) / grain, rows = (height + grain - 1) / grain;
    Resize(columns * grain, rows * grain, false);
    AddImage(PixelArt::Plaster(static_cast<u32>(columns), static_cast<u32>(rows), 0), 0, 0, grain, 0);
    AddText(title, Scaled(kPanelMargin), Scaled(16), 15, kInk, 0, 3);
    AddLink("戻る", Scaled(kPanelWidth - kPanelMargin) - Scaled(12) * 2, Scaled(18), 12, kOnWall, 0, [this] { m_requested = Home(); });
}

void AtelierScene::BuildSettings() {
    struct Choice {
        const char*           text;
        bool                  chosen;
        std::function<void()> action;
    };
    const auto row = [this](int& y, const char* name, const std::vector<Choice>& choices) {
        AddText(name, Scaled(kPanelMargin), y, 12, kInk, 0, 3);
        int x = Scaled(kPanelWidth - kPanelMargin);
        for(auto choice = choices.rbegin(); choice != choices.rend(); ++choice) {
            const int length = static_cast<int>(std::ceil(TextLayout::Width(choice->text) * static_cast<float>(Scaled(12))));
            x -= length;
            AddLink(choice->text, x, y, 12, choice->chosen ? kInk : kOnWall, 0, [this, action = choice->action] {
                action();
                Save();
                Show(View::Settings);
            });
            if(choice->chosen)
                AddBar(x, y + Scaled(18), length, std::max(1, Scaled(1)), kInk);
            x -= Scaled(16);
        }
        y += Scaled(32);
    };

    AddPanel("設定", Scaled(222));
    Settings&  settings = m_save.settings;
    const bool startup  = Startup::IsEnabled();
    int        y        = Scaled(56);
    row(y, "いつも手前に表示", {{"する", m_save.topmost, [this] { SetTopmost(true); }}, {"しない", !m_save.topmost, [this] { SetTopmost(false); }}});
    const auto paintBy = [&settings](const char* text, PaintBy value) { return Choice{text, settings.paintBy == value, [&settings, value] { settings.paintBy = value; }}; };
    row(y, "塗る操作", {paintBy("両方", PaintBy::Both), paintBy("クリック", PaintBy::Click), paintBy("キー", PaintBy::Key)});
    const auto size = [&settings](const char* text, int value) { return Choice{text, settings.size == value, [&settings, value] { settings.size = value; }}; };
    row(y, "制作中の絵の大きさ", {size("小", 0), size("中", 1), size("大", 2)});
    row(y, "絵具が落ちる演出", {{"見せる", settings.drops, [&settings] { settings.drops = true; }}, {"省く", !settings.drops, [&settings] { settings.drops = false; }}});
    row(y, "Windows と一緒に起動", {{"する", startup, [] { Startup::SetEnabled(true); }}, {"しない", !startup, [] { Startup::SetEnabled(false); }}});
}

void AtelierScene::BuildRecords() {
    constexpr int kDays = 14, kLatest = 5;
    m_recordsChanged = false;
    m_sinceRecords   = 0.0f;

    const Records& records = m_save.records;
    const auto     latest  = m_save.Latest(kLatest);
    const int      left = Scaled(kPanelMargin), value = Scaled(104), right = Scaled(kPanelWidth - kPanelMargin);
    AddPanel("記録", Scaled(272.0f + 22.0f * static_cast<float>(std::max<std::size_t>(1, latest.size()))));

    const auto label = [&](const char* text, int y) { AddText(text, left, y + Scaled(1), 11, kFaint, 0, 3); };
    // 数字は濃く、内訳は薄く、同じ行に並べる
    const auto line = [&](const char* name, const std::string& number, const std::string& detail, int y) {
        label(name, y);
        AddText(number, value, y, 13, kInk, 0, 3);
        const int x = value + std::max(Scaled(66), static_cast<int>(TextLayout::Width(number) * static_cast<float>(Scaled(13))) + Scaled(14));
        AddText(detail, x, y + Scaled(2), 10.5f, kFaint, static_cast<float>(right - x), 3);
    };
    const auto split = [](u32 clicks, u32 keys) { return "クリック " + Grouped(clicks) + "　キー " + Grouped(keys); };

    // 完成した絵の画素は FinishedPixels が数えるので、制作中のものだけを足す
    const u32  painted = m_save.FinishedPixels(m_catalog) + (m_session.IsComplete() ? 0u : m_session.PaintedCount());
    const auto days    = records.Recent(Today(), kDays);
    line("作った絵", Grouped(static_cast<u32>(m_save.FinishedCount())) + "枚",
         m_save.finished.empty() ? "" : Grouped(static_cast<u32>(m_save.finished.size())) + "点を収蔵（全" + Grouped(static_cast<u32>(m_catalog.Rows().size())) + "点）", Scaled(54));
    line("塗った画素", Grouped(painted), "", Scaled(78));
    line("押した回数", Grouped(records.clicks + records.keys), split(records.clicks, records.keys), Scaled(102));
    line("今日", Grouped(days.back().Total()), split(days.back().clicks, days.back().keys), Scaled(126));

    // 最近の日ごとの回数。いちばん多い日を上端に揃える
    const int bottom = Scaled(206), tall = Scaled(44), step = Scaled(17), wide = Scaled(9);
    u32       most = 1;
    for(const DayCount& day : days) most = std::max(most, day.Total());
    label("最近14日", bottom - Scaled(15));
    for(int i = 0; i < kDays; ++i) {
        const u32 total = days[static_cast<std::size_t>(i)].Total();
        if(total > 0) {
            const int height = std::max(Scaled(2), static_cast<int>(static_cast<float>(tall) * static_cast<float>(total) / static_cast<float>(most)));
            AddBar(value + step * i, bottom - height, wide, height, i == kDays - 1 ? kInk : kOnWall);
        }
    }
    const int end = value + step * (kDays - 1) + wide;
    AddBar(value, bottom, end - value, std::max(1, Scaled(1)), kFaint);
    AddText(ShortDate(days.front().date), value, bottom + Scaled(5), 9.5f, kFaint, 0, 3);
    AddText("今日", end - Scaled(9.5f) * 2, bottom + Scaled(5), 9.5f, kFaint, 0, 3);
    if(!records.since.empty() && records.since > days.front().date)
        AddText(ShortDate(records.since) + "から記録", value + step * 4, bottom + Scaled(5), 9.5f, kFaint, 0, 3);

    int y = Scaled(242);
    label("最近の作品", y);
    if(latest.empty())
        AddText("まだありません", value, y + Scaled(1), 11, kFaint, 0, 3);
    for(const FinishedPainting* f : latest) {
        const Painting* painting = m_catalog.Find(f->id);
        if(!painting)
            continue;
        const std::string date   = ShortDate(f->lastDate.empty() ? f->firstDate : f->lastDate) + (f->count > 1 ? "　" + std::to_string(f->count) + "枚" : "");
        const int         length = static_cast<int>(std::ceil(TextLayout::Width(date) * static_cast<float>(Scaled(10))));
        AddText(date, right - length, y + Scaled(2), 10, kFaint, 0, 3);
        // 長い題は、縮めずに途中で切る
        const float       room  = static_cast<float>(right - length - Scaled(12) - value) / static_cast<float>(Scaled(11.5f));
        const auto        lines = TextLayout::Wrap(painting->title, room - 1.0f);
        const std::string title = TextLayout::Width(painting->title) <= room || lines.empty() ? painting->title : lines.front() + "…";
        AddText(title, value, y, 11.5f, kInk, 0, 4);
        // 押すと、画廊のその絵のある部屋へ
        m_spots.push_back({value, y - Scaled(3), right - value, Scaled(22), [this, id = f->id] {
                               m_query     = {};
                               m_findId    = id;
                               m_requested = View::Wall;
                           }});
        y += Scaled(22);
    }
}

Tsukino::Renderer::TextureHandle AtelierScene::AddImage(const PixelImage& image, int x, int y, int pixelSize, int order) {
    return AddTexture(image, x, y, static_cast<int>(image.width) * pixelSize, static_cast<int>(image.height) * pixelSize, false, order);
}

Tsukino::Renderer::TextureHandle AtelierScene::AddTexture(const PixelImage& image, int x, int y, int width, int height, bool smooth, int order) {
    using Tsukino::GraphicsCommon::TextureFormat;
    auto&      registry = m_scene.GetRegistry();
    const auto texture  = GetEngineContext(m_scene).renderer->GetResources().CreateTexture(
        image.width, image.height, TextureFormat::RGBA8_sRGB, image.pixels.data(), image.width * 4);
    const auto entity = CreateUIPanel(m_scene,
                                      hlslpp::float2(static_cast<float>(x), static_cast<float>(y)),
                                      hlslpp::float2(static_cast<float>(width), static_cast<float>(height)),
                                      hlslpp::float4(1, 1, 1, 1),
                                      entt::null,
                                      order);
    auto& sprite    = registry.GetComponent<SpriteComponent>(entity);
    sprite.texture  = texture;
    sprite.sampling = smooth ? SpriteSampling::Linear : SpriteSampling::Point;
    m_entities.push_back(entity);
    m_textures.push_back(texture);
    return texture;
}

void AtelierScene::AddText(const std::string& text, int x, int y, float size, const hlslpp::float4& color, float maxWidth, int order) {
    constexpr float kFontSize = 32.0f;    // .dfont の Size
    const auto      entity    = CreateUIText(m_scene,
                                     text,
                                     hlslpp::float2(static_cast<float>(x), static_cast<float>(y)),
                                     color,
                                     entt::null,
                                     order,
                                     hlslpp::float2(0, 0),
                                     static_cast<float>(Scaled(size)) / kFontSize);
    auto& font    = m_scene.GetRegistry().GetComponent<FontComponent>(entity);
    font.maxWidth = maxWidth;
    if(m_font.IsValid())
        font.fontHandle = m_font;
    m_entities.push_back(entity);
}

AtelierScene::Caption AtelierScene::LayoutCaption(const Painting& painting, float minimumWidth) const {
    // 長い作品名や作者名は、字を縮めずに札を広げる。それでも入らない作品名は折り返す
    const float text  = std::max(TextLayout::Width(painting.title) * 14.0f, TextLayout::Width(Credit(painting)) * 11.0f);
    const float width = std::clamp(text + kCaptionPadding * 2.0f + 4.0f, minimumWidth, 300.0f);

    Caption caption;
    caption.title  = TextLayout::Wrap(painting.title, (width - kCaptionPadding * 2.0f) / 14.0f);
    caption.note   = TextLayout::Wrap(painting.note, (width - kCaptionPadding * 2.0f) / kNoteSize);
    caption.width  = Scaled(width);
    caption.height = Scaled(kNoteTop + kTitleLine * static_cast<float>(caption.title.size() - 1) + kNoteLine * static_cast<float>(caption.note.size()) + (m_save.Find(painting.id) ? 34.0f : 12.0f));
    return caption;
}

void AtelierScene::AddCaption(const Painting& painting, const Caption& caption, int x, int y) {
    const std::size_t first   = m_entities.size();
    const int         padding = Scaled(kCaptionPadding);
    const float       inner   = static_cast<float>(caption.width - padding * 2);
    m_entities.push_back(CreateUIPanel(m_scene,
                                       hlslpp::float2(static_cast<float>(x), static_cast<float>(y)),
                                       hlslpp::float2(static_cast<float>(caption.width), static_cast<float>(caption.height)),
                                       kPaper,
                                       entt::null,
                                       3));
    for(std::size_t i = 0; i < caption.title.size(); ++i)
        AddText(caption.title[i], x + padding, y + Scaled(8.0f + kTitleLine * static_cast<float>(i)), 14, kInk, inner, 4);
    const float shift = kTitleLine * static_cast<float>(caption.title.size() - 1);
    AddText(Credit(painting), x + padding, y + Scaled(29.0f + shift), 11, kInk, inner, 4);
    AddText(painting.collection, x + padding, y + Scaled(45.0f + shift), 10, kFaint, inner, 4);
    float line = kNoteTop + shift;
    for(const std::string& text : caption.note) {
        AddText(text, x + padding, y + Scaled(line), kNoteSize, kInk, inner, 4);
        line += kNoteLine;
    }
    if(const FinishedPainting* record = m_save.Find(painting.id)) {
        std::string date = JapaneseDate(record->firstDate);
        if(record->count > 1)
            date += "　" + std::to_string(record->count) + "枚";
        AddText(date, x + padding, y + Scaled(line + 7.0f), 10, kFaint, inner, 4);
    }
    m_caption.assign(m_entities.begin() + static_cast<std::ptrdiff_t>(first), m_entities.end());
}
