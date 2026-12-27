#include "Scene/AtelierScene.hpp"
#include "Game/TextLayout.hpp"

#include <Tsukino/BuiltIn/ECS/Component/FontComponent.hpp>
#include <Tsukino/BuiltIn/ECS/Component/SpriteComponent.hpp>
#include <Tsukino/BuiltIn/ECS/Component/TransformComponent.hpp>
#include <Tsukino/BuiltIn/ECS/Component/UIRectComponent.hpp>
#include <Tsukino/Core/IO/FileSystem.hpp>
#include <Tsukino/Core/Input/InputSystem.hpp>
#include <Tsukino/Core/Log.hpp>
#include <Tsukino/Core/Math/Color.hpp>
#include <Tsukino/Engine/Asset/AssetManager.hpp>
#include <Tsukino/Engine/Asset/Texture/TextureAsset.hpp>
#include <Tsukino/EngineIntegration/EngineAPI.hpp>
#include <Tsukino/EngineIntegration/EngineContext.hpp>
#include <Tsukino/EngineIntegration/Scene/SceneHelpers.hpp>
#include <Tsukino/Renderer/RenderResources.hpp>
#include <Tsukino/Renderer/Renderer.hpp>

#include <SDL3/SDL_mouse.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>

using namespace Tsukino::EngineIntegration;
using namespace Tsukino::BuiltIn::ECS;
using Tsukino::Core::Window;
using Tsukino::Core::Math::Color::FromSrgb8;
using Tsukino::Input::KeyCode;

namespace {
    // 壁の大きさ（絵の画素で数える）。Paintings.json の wallX・wallY はこの上の位置
    constexpr int kWallWidth  = 376;
    constexpr int kWallHeight = 212;
    constexpr int kFloorRows  = 13;

    constexpr float kSaveInterval   = 5.0f;    // 秒
    constexpr float kHungGuard      = 1.0f;    // 完成した直後の連打で、次の絵へ進めてしまわないための間（秒）
    constexpr int   kDragThreshold  = 4;       // これより動いたらクリックではなく移動
    constexpr int   kCaptionPadding = 11;
    constexpr int   kSettleFrames   = 3;       // 変わったあとに描く回数

    constexpr float kFallTime    = 0.22f;    // 絵具が画布に落ちるまで（秒）
    constexpr float kSplashTime  = 0.42f;    // しぶきと照りが消えるまで
    constexpr int   kMaxDrops    = 24;       // これより多く重なったら、演出なしで塗る
    constexpr float kCaptionFade = 0.60f;    // 札が現れるまで
    constexpr float kHungSide    = 240.0f;    // 完成した絵の長辺。小品もここまで寄って見せる（拡大率100%でのピクセル）

    // 札の中の縦の位置（拡大率100%でのピクセル）
    constexpr float kNoteTop   = 68.0f;
    constexpr float kNoteLine  = 16.5f;
    constexpr float kNoteSize  = 10.5f;

    const hlslpp::float4 kInk   = FromSrgb8(48, 43, 38);
    const hlslpp::float4 kFaint = FromSrgb8(112, 103, 92);
    const hlslpp::float4 kPaper = FromSrgb8(243, 239, 229);
    const hlslpp::float4 kOnFloor = FromSrgb8(205, 194, 176);

    // 小品も指しやすいよう、小さい絵ほど1画素を少し大きく見せる
    int EaselPixel(const PixelImage& art) {
        const u32 side = std::max(art.width, art.height);
        return side >= 44 ? 4 : side >= 28 ? 5 : 6;
    }

    std::string Credit(const Painting& painting) { return painting.artist + "　" + painting.year; }

    // 2026-12-27 → 2026年12月27日
    std::string JapaneseDate(const std::string& date) {
        int year = 0, month = 0, day = 0;
        if(sscanf_s(date.c_str(), "%d-%d-%d", &year, &month, &day) != 3)
            return date;
        return std::to_string(year) + "年" + std::to_string(month) + "月" + std::to_string(day) + "日";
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

    // 1画素ずつ読み出すので、圧縮も縮小もさせない
    context.assetManager->SetTextureImportRule("Assets/Paintings", {});
    if(Tsukino::IO::FileSystem::Exists(Tsukino::Core::Path("Assets/Fonts/Caption.dfont")))
        m_font = LoadAsset(m_scene, "Assets/Fonts/Caption.dfont");

    if(!m_catalog.Load("Assets/Data/Paintings.json", "paintings") || m_catalog.Rows().empty()) {
        Tsukino::Core::Log::Error("No paintings can be shown: " + m_catalog.Error());
        context.window->RequestClose();
        return;
    }

    for(const Painting& painting : m_catalog.Rows()) m_rooms = std::max(m_rooms, painting.room);

    m_save = m_file.Load();
    context.window->SetTopmost(m_save.topmost);
    if(m_catalog.Find(m_save.currentId))
        StartPainting(m_save.currentId, m_save.progress);
    else
        StartRandomPainting();

    m_ready     = true;
    m_requested = m_session.IsComplete() ? View::Hung : View::Easel;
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

void AtelierScene::OnPressAnywhere() {
    if(!m_ready)
        return;
    const auto pixel = m_session.PaintNext();
    if(!pixel)
        return;
    m_lastPixel = *pixel;
    m_unsaved   = true;
    if(m_view == View::Easel && static_cast<int>(m_drops.size()) < kMaxDrops)
        AddDrop(*pixel);
    else
        PaintPixel(*pixel);

    if(m_session.IsComplete()) {
        m_save.AddFinished(m_painting->id, Today());
        m_sinceCompletion = 0.0f;
        Save();
        if(m_view != View::Wall && m_view != View::Detail)
            m_room = m_painting->room;    // 次に壁を開いたら、掛かったばかりの部屋から見せる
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

    // 画素は GPU へ送ると捨てられるので、描く前に写しておく（この画像そのものは描かない）
    PixelImage image(1, 1);
    auto&      assets = *GetEngineContext(m_scene).assetManager;
    const auto asset  = std::dynamic_pointer_cast<Tsukino::Asset::TextureAsset>(assets.Get(LoadAsset(m_scene, painting.image)));
    if(asset && asset->pixels.size() >= static_cast<std::size_t>(asset->width) * asset->height * 4) {
        using Tsukino::GraphicsCommon::TextureFormat;
        image        = PixelImage(asset->width, asset->height);
        const bool bgra = asset->format == TextureFormat::BGRA8 || asset->format == TextureFormat::BGRA8_sRGB;
        for(std::size_t i = 0; i < image.pixels.size(); i += 4) {
            image.pixels[i]     = asset->pixels[i + (bgra ? 2 : 0)];
            image.pixels[i + 1] = asset->pixels[i + 1];
            image.pixels[i + 2] = asset->pixels[i + (bgra ? 0 : 2)];
        }
    } else {
        Tsukino::Core::Log::Error("Failed to read the pixels of " + painting.image + ". The painting is shown as a single blank pixel.");
    }
    return m_artworks.emplace(painting.id, std::move(image)).first->second;
}

PixelImage AtelierScene::OriginalPart(const Painting& painting, u32 width, u32 height) {
    PixelImage                  image(width, height);
    Tsukino::Asset::ImagePixels original;
    if(painting.crop.size() == 4 && Tsukino::Asset::LoadImagePixels(Tsukino::Core::Path(painting.original), original)) {
        const auto at     = [](float ratio, u32 side) { return static_cast<u32>(std::lround(ratio * static_cast<float>(side))); };
        const u32  left   = at(painting.crop[0], original.width), top = at(painting.crop[1], original.height);
        const u32  right  = at(painting.crop[2], original.width), bottom = at(painting.crop[3], original.height);
        image.pixels      = Tsukino::Asset::ResizeImagePixels(original, left, top, right - left, bottom - top, width, height).pixels;
        return image;
    }
    // 原画が読めないときは、ドット絵のまま見せる
    const PixelImage& art = Artwork(painting);
    for(u32 y = 0; y < height; ++y) {
        for(u32 x = 0; x < width; ++x) image.Set(x, y, art.Get(x * art.width / width, y * art.height / height));
    }
    return image;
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
    if(m_view == View::Easel && m_requested == View::Easel && m_session.IsComplete() && m_drops.empty())
        m_requested = View::Hung;    // 最後の1滴が落ちきってから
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

    const bool enlarged = m_view == View::Wall || m_view == View::Detail;
    if(input.IsKeyPressed(KeyCode::RButton) || (enlarged && input.IsKeyPressed(KeyCode::Escape))) {
        // 右クリックで1段戻る。額縁のときは壁を開く
        if(m_view == View::Detail)
            m_requested = View::Wall;
        else if(m_view == View::Wall)
            m_requested = m_session.IsComplete() ? View::Hung : View::Easel;
        else
            m_requested = View::Wall;
        m_pressed = false;
        return;
    }

    if(m_view == View::Wall) {
        const float wheel = input.GetWheelDelta();
        if(wheel < 0.0f || input.IsKeyPressed(KeyCode::Right))
            OpenRoom(m_room + 1);
        else if(wheel > 0.0f || input.IsKeyPressed(KeyCode::Left))
            OpenRoom(m_room - 1);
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
    const bool               hand = std::any_of(m_spots.begin(), m_spots.end(), [&](const Spot& s) {
        return x >= s.x && y >= s.y && x < s.x + s.width && y < s.y + s.height;
    });
    if(hand != m_handCursor) {
        static SDL_Cursor* s_Hand = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
        SDL_SetCursor(hand ? s_Hand : SDL_GetDefaultCursor());
        m_handCursor = hand;
    }
}

void AtelierScene::OnClicked(int x, int y) {
    switch(m_view) {
    case View::Easel:
        break;    // 塗るのは OnPressAnywhere
    case View::Hung:
        if(!m_revealing && m_sinceCompletion >= kHungGuard) {
            StartRandomPainting();
            Save();
            m_requested = View::Easel;
        }
        break;
    case View::Wall:
        for(const Spot& spot : m_spots) {
            if(x >= spot.x && y >= spot.y && x < spot.x + spot.width && y < spot.y + spot.height) {
                if(spot.id.empty()) {
                    OpenRoom(spot.room);
                } else {
                    m_detailId  = spot.id;
                    m_requested = View::Detail;
                }
                break;    // 部屋を移ると m_spots は作り直されている
            }
        }
        break;
    case View::Detail:
        m_requested = View::Wall;
        break;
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
    case View::Detail:
        BuildDetail();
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
    const int         pixel = std::max(1, Scaled(static_cast<float>(EaselPixel(art))));
    PixelImage        image = PixelArt::FramedCanvas(art.width, art.height, m_painting->frame);
    for(u32 i = 0; i < m_session.PixelCount(); ++i) {
        if(m_session.IsPainted(i))
            image.Set(i % art.width + t, i / art.width + t, art.Get(i % art.width, i / art.width));
    }
    Resize(static_cast<int>(image.width) * pixel, static_cast<int>(image.height) * pixel, false);
    m_cell   = pixel;
    m_canvas = AddImage(image, 0, 0, pixel, 0);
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
    const int         rows    = (frameHeight + caption.height + margin * 3 + grain - 1) / grain;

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
}

void AtelierScene::BuildWall() {
    Window&                  window = *GetEngineContext(m_scene).window;
    const Window::ScreenRect area   = window.GetWorkArea();
    const int pixel = std::max(1, std::min({Scaled(3), area.width * 9 / 10 / kWallWidth, area.height * 9 / 10 / kWallHeight}));

    Resize(kWallWidth * pixel, kWallHeight * pixel, true);
    AddImage(PixelArt::Plaster(kWallWidth, kWallHeight, kFloorRows), 0, 0, pixel, 0);

    for(const Painting& painting : m_catalog.Rows()) {
        if(painting.room != m_room)
            continue;
        const PixelImage& art    = Artwork(painting);
        const u32         t      = PixelArt::FrameThickness(art.width, art.height);
        const int         width  = static_cast<int>(art.width + t * 2);
        const int         height = static_cast<int>(art.height + t * 2);
        const int         x      = painting.wallX * pixel;
        const int         y      = (painting.wallY - height / 2) * pixel;
        if(m_save.Find(painting.id)) {
            const u32   pictureWidth = art.width * static_cast<u32>(pixel), pictureHeight = art.height * static_cast<u32>(pixel);
            PixelImage& picture = m_hung[painting.id];
            if(picture.width != pictureWidth || picture.height != pictureHeight)
                picture = OriginalPart(painting, pictureWidth, pictureHeight);
            const int inset = static_cast<int>(t) * pixel;
            AddImage(PixelArt::FramedCanvas(art.width, art.height, painting.frame), x, y, pixel, 1);
            AddTexture(picture, x + inset, y + inset, static_cast<int>(pictureWidth), static_cast<int>(pictureHeight), true, 2);
            m_spots.push_back({x, y, width * pixel, height * pixel, painting.id});
        } else {
            AddImage(PixelArt::EmptySpot(static_cast<u32>(width), static_cast<u32>(height)), x, y, pixel, 1);
        }
    }

    const int textY = (kWallHeight - kFloorRows) * pixel + (kFloorRows * pixel - Scaled(13)) / 2 - Scaled(2);
    AddText("第" + std::to_string(m_room) + "室　　収蔵 " + std::to_string(m_save.finished.size()) + " 点", 10 * pixel, textY, 13, kOnFloor, 0, 3);
    const int right = (kWallWidth - 10) * pixel;
    if(m_room < m_rooms)
        AddDoor("次の部屋", right, textY, m_room + 1);
    if(m_room > 1)
        AddDoor("前の部屋", right - Scaled(76), textY, m_room - 1);
}

// 床の右端に置く、隣の部屋へ移る文字。押せる範囲は床の高さいっぱいに広げる
void AtelierScene::AddDoor(const std::string& text, int right, int y, int room) {
    const int width  = Scaled(13) * 4;    // 全角4文字
    const int margin = Scaled(10);
    AddText(text, right - width, y, 13, kOnFloor, 0, 3);
    m_spots.push_back({right - width - margin, y - margin, width + margin * 2, Scaled(13) + margin * 2, "", room});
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
    AddCaption(*painting, caption, x + width + gap, std::min(y + height, bounds.height - gap) - caption.height);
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
    // 長い作品名や作者名は、字を縮めずに札を広げる
    const float text  = std::max(TextLayout::Width(painting.title) * 14.0f, TextLayout::Width(Credit(painting)) * 11.0f);
    const float width = std::clamp(text + kCaptionPadding * 2.0f + 4.0f, minimumWidth, 300.0f);

    Caption caption;
    caption.note   = TextLayout::Wrap(painting.note, (width - kCaptionPadding * 2.0f) / kNoteSize);
    caption.width  = Scaled(width);
    caption.height = Scaled(kNoteTop + kNoteLine * static_cast<float>(caption.note.size()) + (m_save.Find(painting.id) ? 34.0f : 12.0f));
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
    AddText(painting.title, x + padding, y + Scaled(8), 14, kInk, inner, 4);
    AddText(Credit(painting), x + padding, y + Scaled(29), 11, kInk, inner, 4);
    AddText(painting.collection, x + padding, y + Scaled(45), 10, kFaint, inner, 4);
    float line = kNoteTop;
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
