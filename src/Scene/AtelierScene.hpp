#pragma once
#include "Game/PaintSession.hpp"
#include "Game/PaintingCatalog.hpp"
#include "Game/PixelArt.hpp"
#include "Game/SaveData.hpp"

#include <Tsukino/Core/Window.hpp>
#include <Tsukino/Engine/Asset/AssetHandle.hpp>
#include <Tsukino/EngineIntegration/Scene/GameSceneBase.hpp>
#include <Tsukino/Renderer/GpuHandles.hpp>

#include <hlsl++.h>

#include <string>
#include <unordered_map>
#include <vector>

// 額縁の窓ひとつで、制作中の絵・完成した絵・コレクションの壁を切り替えて見せる。
// 入力の処理は Tick() にまとめてある。窓の大きさが変わった直後に描くと絵が引き伸ばされるので、
// main は Tick() → （大きさが変わったら）ProcessMessages() → Update() → Render() の順に呼ぶ。
class AtelierScene final : public Tsukino::EngineIntegration::GameSceneBase {
public:
    enum class View {
        Easel,     // 制作中。窓は額縁ちょうどの大きさ
        Hung,      // 完成。壁に掛けてキャプションを添える
        Wall,      // コレクションの壁
        Detail,    // 壁の1点を近くで見る
    };

    explicit AtelierScene(std::string savePath);

    // 描き直しが要れば true
    bool Tick(float deltaTime);

    // 前回の呼び出しから窓の大きさが変わっていれば true
    bool TakeBoundsChanged();

    // PC のどこかで、左ボタンかキーが押された
    void OnPressAnywhere();

    void OpenWall() { m_requested = View::Wall; }
    void OpenRoom(int room);
    void SetTopmost(bool topmost);
    void Save();

    [[nodiscard]] bool IsReady() const { return m_ready; }
    [[nodiscard]] bool IsDragging() const { return m_pressed; }
    [[nodiscard]] bool IsTopmost() const { return m_save.topmost; }

    void OnUpdate(Tsukino::EngineIntegration::EngineAPI& api, float deltaTime) override;
    void OnExit() override;

protected:
    void OnInitialize(Tsukino::EngineIntegration::EngineAPI& api) override;

private:
    struct Spot {
        int         x, y, width, height;    // 窓の中のピクセル
        std::string id;          // 絵。部屋を移る文字なら空
        int         room = 0;    // 移る先の部屋
    };

    void StartPainting(const std::string& id, const std::string& progress);
    void StartRandomPainting();
    void PaintPixel(u32 pixel);

    void Show(View view);
    void Clear();
    void BuildEasel();
    void BuildHung();
    void BuildWall();
    void AddDoor(const std::string& text, int right, int y, int room);
    void BuildDetail();

    void HandlePointer();
    void OnClicked(int x, int y);
    void Resize(int width, int height, bool keepCenter);

    // 完成した姿（額縁つき）の画像
    PixelImage FinishedImage(const Painting& painting);
    const PixelImage& Artwork(const Painting& painting);

    Tsukino::Renderer::TextureHandle AddImage(const PixelImage& image, int x, int y, int pixelSize, int order);
    void AddText(const std::string& text, int x, int y, float size, const hlslpp::float4& color, float maxWidth, int order);
    void AddCaption(const Painting& painting, const FinishedPainting* record, int x, int y, int width);
    [[nodiscard]] int Scaled(float value) const;

    PaintingCatalog                             m_catalog;
    std::unordered_map<std::string, PixelImage> m_artworks;    // 縮小済みの絵の画素
    SaveFile                                    m_file;
    SaveData                                    m_save;
    Tsukino::Core::Math::Random                 m_random;

    const Painting*                  m_painting = nullptr;    // 画架にある絵
    PaintSession                     m_session;
    Tsukino::Renderer::TextureHandle m_canvas;    // 画架の絵のテクスチャ（Easel のときだけ有効）

    View                                          m_view      = View::Easel;
    View                                          m_requested = View::Easel;
    std::string                                   m_detailId;
    int                                           m_room  = 1;    // 壁に出している部屋
    int                                           m_rooms = 1;    // 部屋の数
    std::vector<Tsukino::ECS::Entity>             m_entities;
    std::vector<Tsukino::Renderer::TextureHandle> m_textures;
    std::vector<Spot>                             m_spots;    // 壁で押せる絵
    Tsukino::Asset::AssetHandle                   m_font;

    bool  m_ready           = false;
    bool  m_dirty           = true;     // 描き直しが要る
    int   m_framesToDraw    = 0;
    bool  m_unsaved         = false;    // 前回の保存から変わった
    bool  m_boundsChanged   = false;
    float m_sinceSave       = 0.0f;
    float m_sinceCompletion = 0.0f;    // 完成してからの秒数

    bool                              m_pressed = false;    // 窓の上で左ボタンを押している
    bool                              m_dragged = false;
    bool                              m_handCursor = false;
    int                               m_pressX = 0, m_pressY = 0;    // 押したときのカーソル（スクリーン座標）
    Tsukino::Core::Window::ScreenRect m_pressBounds;
};
