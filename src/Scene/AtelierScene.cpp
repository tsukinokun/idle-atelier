#include "Scene/AtelierScene.hpp"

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

    const hlslpp::float4 kInk   = FromSrgb8(48, 43, 38);
    const hlslpp::float4 kFaint = FromSrgb8(112, 103, 92);
    const hlslpp::float4 kPaper = FromSrgb8(243, 239, 229);
    const hlslpp::float4 kOnFloor = FromSrgb8(205, 194, 176);

    // 小品も指しやすいよう、小さい絵ほど1画素を少し大きく見せる
    int EaselPixel(const PixelImage& art) {
        const u32 side = std::max(art.width, art.height);
        return side >= 44 ? 4 : side >= 28 ? 5 : 6;
    }

    // 文字の幅の見積もり（全角を1とする）
    float TextWidth(const std::string& text) {
        float width = 0.0f;
        for(const char c : text) {
            const auto byte = static_cast<unsigned char>(c);
            if((byte & 0xC0u) != 0x80u)    // UTF-8 の2バイト目以降は数えない
                width += byte < 0x80u ? 0.55f : 1.0f;
        }
        return width;
    }

    std::string Credit(const Painting& painting) { return painting.artist + "　" + painting.year; }

    // 長い作品名や作者名は、字を縮めずに札を広げる
    float CaptionWidth(const Painting& painting, float minimum) {
        const float text = std::max(TextWidth(painting.title) * 14.0f, TextWidth(Credit(painting)) * 11.0f);
        return std::clamp(text + kCaptionPadding * 2.0f + 4.0f, minimum, 300.0f);
    }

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
    PaintPixel(*pixel);
    m_unsaved = true;

    if(m_session.IsComplete()) {
        m_save.AddFinished(m_painting->id, Today());
        m_sinceCompletion = 0.0f;
        Save();
        if(m_view != View::Wall && m_view != View::Detail)
            m_room = m_painting->room;    // 次に壁を開いたら、掛かったばかりの部屋から見せる
        if(m_view == View::Easel)
            m_requested = View::Hung;
        else if(m_view == View::Wall)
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

PixelImage AtelierScene::FinishedImage(const Painting& painting) {
    const PixelImage& art   = Artwork(painting);
    const u32         t     = PixelArt::FrameThickness(art.width, art.height);
    PixelImage        image = PixelArt::FramedCanvas(art.width, art.height, painting.frame);
    for(u32 y = 0; y < art.height; ++y) {
        for(u32 x = 0; x < art.width; ++x) image.Set(x + t, y + t, art.Get(x, y));
    }
    return image;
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
        if(m_sinceCompletion >= kHungGuard) {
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
    m_canvas = AddImage(image, 0, 0, pixel, 0);
}

void AtelierScene::BuildHung() {
    const PixelImage image  = FinishedImage(*m_painting);
    const int        pixel  = std::max(1, Scaled(static_cast<float>(EaselPixel(Artwork(*m_painting)))));
    const int        margin = 5;    // 額縁の周りに見せる壁（画素）
    const int        captionWidth  = Scaled(CaptionWidth(*m_painting, 176));
    const int        captionHeight = Scaled(66);
    const int        frameWidth = static_cast<int>(image.width) * pixel, frameHeight = static_cast<int>(image.height) * pixel;
    const int        columns = (std::max(frameWidth, captionWidth) + pixel - 1) / pixel + margin * 2;
    const int        rows    = static_cast<int>(image.height) + (captionHeight + pixel - 1) / pixel + margin * 3;

    Resize(columns * pixel, rows * pixel, false);
    AddImage(PixelArt::Plaster(static_cast<u32>(columns), static_cast<u32>(rows), 0), 0, 0, pixel, 0);
    AddImage(image, margin * pixel, margin * pixel, pixel, 1);
    AddCaption(*m_painting, m_save.Find(m_painting->id), margin * pixel, frameHeight + margin * 2 * pixel, captionWidth);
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
            AddImage(FinishedImage(painting), x, y, pixel, 1);
            m_spots.push_back({x, y, width * pixel, height * pixel, painting.id});
        } else {
            AddImage(PixelArt::EmptySpot(static_cast<u32>(width), static_cast<u32>(height)), x, y, pixel, 1);
        }
    }

    const int textY = (kWallHeight - kFloorRows) * pixel + (kFloorRows * pixel - Scaled(13)) / 2 - Scaled(2);
    AddText("第" + std::to_string(m_room) + "室　　収蔵 " + std::to_string(m_save.finished.size()) + " 点", 10 * pixel, textY, 13, kOnFloor, 0, 2);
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
    AddText(text, right - width, y, 13, kOnFloor, 0, 2);
    m_spots.push_back({right - width - margin, y - margin, width + margin * 2, Scaled(13) + margin * 2, "", room});
}

void AtelierScene::BuildDetail() {
    const Painting* painting = m_catalog.Find(m_detailId);
    if(!painting)
        return;
    const Window::ScreenRect bounds = GetEngineContext(m_scene).window->GetBounds();
    const int                wall   = std::max(1, bounds.width / kWallWidth);
    AddImage(PixelArt::Plaster(kWallWidth, kWallHeight, 0), 0, 0, wall, 0);

    const PixelImage image         = FinishedImage(*painting);
    const int        captionWidth  = Scaled(CaptionWidth(*painting, 210));
    const int        gap           = Scaled(28);
    const int        pixel         = std::max(1, std::min((bounds.width - captionWidth - gap * 3) / static_cast<int>(image.width),
                                                 bounds.height * 82 / 100 / static_cast<int>(image.height)));
    // 小品を大作と同じ大きさまで引き伸ばさない
    const int shown  = std::min(pixel, wall * 4);
    const int width  = static_cast<int>(image.width) * shown;
    const int height = static_cast<int>(image.height) * shown;
    const int x      = (bounds.width - width - gap - captionWidth) / 2;
    const int y      = (bounds.height - height) / 2;
    AddImage(image, x, y, shown, 1);
    AddCaption(*painting, m_save.Find(painting->id), x + width + gap, y + height - Scaled(66), captionWidth);
}

Tsukino::Renderer::TextureHandle AtelierScene::AddImage(const PixelImage& image, int x, int y, int pixelSize, int order) {
    using Tsukino::GraphicsCommon::TextureFormat;
    auto&      registry = m_scene.GetRegistry();
    const auto texture  = GetEngineContext(m_scene).renderer->GetResources().CreateTexture(
        image.width, image.height, TextureFormat::RGBA8_sRGB, image.pixels.data(), image.width * 4);
    const auto entity = CreateUIPanel(m_scene,
                                      hlslpp::float2(static_cast<float>(x), static_cast<float>(y)),
                                      hlslpp::float2(static_cast<float>(image.width) * static_cast<float>(pixelSize),
                                                     static_cast<float>(image.height) * static_cast<float>(pixelSize)),
                                      hlslpp::float4(1, 1, 1, 1),
                                      entt::null,
                                      order);
    auto& sprite    = registry.GetComponent<SpriteComponent>(entity);
    sprite.texture  = texture;
    sprite.sampling = SpriteSampling::Point;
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

void AtelierScene::AddCaption(const Painting& painting, const FinishedPainting* record, int x, int y, int width) {
    const int   padding = Scaled(kCaptionPadding);
    const float inner   = static_cast<float>(width - padding * 2);
    m_entities.push_back(CreateUIPanel(m_scene,
                                       hlslpp::float2(static_cast<float>(x), static_cast<float>(y)),
                                       hlslpp::float2(static_cast<float>(width), static_cast<float>(Scaled(66))),
                                       kPaper,
                                       entt::null,
                                       2));
    AddText(painting.title, x + padding, y + Scaled(8), 14, kInk, inner, 3);
    AddText(Credit(painting), x + padding, y + Scaled(28), 11, kInk, inner, 3);
    if(record) {
        std::string note = JapaneseDate(record->firstDate);
        if(record->count > 1)
            note += "　" + std::to_string(record->count) + "枚";
        AddText(note, x + padding, y + Scaled(45), 10, kFaint, inner, 3);
    }
}
