#pragma once
#include "Game/Gallery.hpp"
#include "Game/PaintSession.hpp"
#include "Game/PaintingCatalog.hpp"
#include "Game/PixelArt.hpp"
#include "Game/Reveal.hpp"
#include "Game/SaveData.hpp"

#include <Tsukino/Core/Window.hpp>
#include <Tsukino/Engine/Asset/AssetHandle.hpp>
#include <Tsukino/Engine/Asset/Texture/ImageFile.hpp>
#include <Tsukino/EngineIntegration/Scene/GameSceneBase.hpp>
#include <Tsukino/Renderer/GpuHandles.hpp>

#include <hlsl++.h>

#include <array>
#include <atomic>
#include <functional>
#include <future>
#include <memory>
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
        Index,     // 目録。壁に掛ける絵の選び方と並べ方を決める
        Detail,    // 壁の1点を近くで見る
        Records,     // 作った絵と押した回数
        Settings,
    };

    explicit AtelierScene(std::string savePath);

    // 描き直しが要れば true
    bool Tick(float deltaTime);

    // 前回の呼び出しから窓の大きさが変わっていれば true
    bool TakeBoundsChanged();

    // PC のどこかで、左ボタンかキーが押された
    void OnPressAnywhere(Press press);

    // 「いつも手前に表示」が変わった
    std::function<void(bool)> onTopmostChanged;

    void OpenWall() { m_requested = View::Wall; }
    void OpenRecords() { m_requested = View::Records; }
    void OpenSettings() { m_requested = View::Settings; }
    void OpenRoom(int room);
    void SetTopmost(bool topmost);
    void Save();

    [[nodiscard]] bool IsReady() const { return m_ready; }
    // なめらかに動いて見えるよう、間を詰めて呼んでほしいとき
    [[nodiscard]] bool IsMoving() const { return m_pressed || !m_drops.empty() || m_revealing || !m_loading.empty() || m_captionAlpha < 1.0f; }
    [[nodiscard]] bool IsTopmost() const { return m_save.topmost; }

    void OnUpdate(Tsukino::EngineIntegration::EngineAPI& api, float deltaTime) override;
    void OnExit() override;

protected:
    void OnInitialize(Tsukino::EngineIntegration::EngineAPI& api) override;

private:
    // 押せるところ
    struct Spot {
        int                   x, y, width, height;    // 窓の中のピクセル
        std::function<void()> action;
    };

    // 壁の絵の、裏で読んでいる原画。読み終えるまではドット絵を見せておく
    struct Loading {
        std::string                      id;
        Tsukino::Renderer::TextureHandle texture;
        std::future<PixelImage>          picture;    // 読めなければ空の画像
    };

    // 目録の見出し。先頭は Facet と同じ順
    enum class Tab { Artist, Movement, Era, Country, Genre, Collection, Holding, Sorting, Count };

    // 画布に落ちてくる1滴の絵具。落ちるまで、その画素は白いまま
    struct Drop {
        u32                                 pixel  = 0;
        float                               age    = 0.0f;
        bool                                landed = false;
        Tsukino::ECS::Entity                paint  = entt::null;    // 落ちるまでは絵具、落ちたあとは濡れた照り
        Tsukino::ECS::Entity                shadow = entt::null;
        std::array<Tsukino::ECS::Entity, 3> specks{};    // 飛び散ったしぶき
    };

    // 作品の札。題と解説の行数で高さが変わる
    struct Caption {
        int                      width  = 0;
        int                      height = 0;
        std::vector<std::string> title;
        std::vector<std::string> note;
    };

    void StartPainting(const std::string& id, const std::string& progress);
    void StartRandomPainting();
    void PaintPixel(u32 pixel);

    void AddDrop(u32 pixel);
    void UpdateDrops(float deltaTime);
    void UpdateReveal(float deltaTime);
    void UpdateLoading();
    void SetQuad(Tsukino::ECS::Entity entity, float centerX, float centerY, float size, const hlslpp::float4& color);
    void SetCaptionAlpha(float alpha);

    void Show(View view);
    void Clear();
    void BuildEasel();
    void BuildHung();
    void BuildWall();
    void BuildIndex();
    void AddHeader();
    // 画廊から、いつもの額縁へ戻る文字。right を渡すと、中央ではなくそこへ右端を揃える
    void AddHomeLink(int y, const hlslpp::float4& color, int right = 0);
    // 押せる文字。y は文字の上端で、押せる範囲は少し広い
    void AddLink(const std::string& text, int x, int y, float size, const hlslpp::float4& color, float maxWidth, std::function<void()> action);
    void OpenIndex(Tab tab);
    void Choose(Facet facet, const std::string& value);
    void StepDetail(int step);
    void BuildDetail();
    void BuildRecords();
    void BuildSettings();
    // 記録と設定の画面の、壁と見出しと「戻る」
    void AddPanel(const std::string& title, int height);
    // 絵の下の「画廊　記録　設定」。left から width の幅を3つに分けて置く
    void AddMenu(int left, int y, int width, int height, const hlslpp::float4& color);
    void AddBar(int x, int y, int width, int height, const hlslpp::float4& color);
    // 絵のある画面。戻るとき、制作中か完成かで行き先が変わる
    [[nodiscard]] View Home() const { return m_session.IsComplete() ? View::Hung : View::Easel; }
    [[nodiscard]] Spot* SpotAt(int x, int y);

    void HandlePointer();
    void OnClicked(int x, int y);
    void Resize(int width, int height, bool keepCenter);

    // 原画のうち、ドット絵にした範囲。width × height に縮める
    PixelImage        OriginalPart(const Painting& painting, u32 width, u32 height);
    const PixelImage& Artwork(const Painting& painting);

    Tsukino::Renderer::TextureHandle AddImage(const PixelImage& image, int x, int y, int pixelSize, int order);
    Tsukino::Renderer::TextureHandle AddTexture(const PixelImage& image, int x, int y, int width, int height, bool smooth, int order);
    void AddText(const std::string& text, int x, int y, float size, const hlslpp::float4& color, float maxWidth, int order);
    [[nodiscard]] Caption LayoutCaption(const Painting& painting, float minimumWidth) const;
    void                  AddCaption(const Painting& painting, const Caption& caption, int x, int y);
    [[nodiscard]] int Scaled(float value) const;

    PaintingCatalog                             m_catalog;
    std::unordered_map<std::string, PixelImage> m_artworks;    // 縮小済みの絵の画素
    std::unordered_map<std::string, PixelImage> m_hung;        // 壁に掛ける大きさの原画。いまの部屋のものだけ
    SaveFile                                    m_file;
    SaveData                                    m_save;
    Tsukino::Core::Math::Random                 m_random;

    const Painting*                  m_painting = nullptr;    // 画架にある絵
    PaintSession                     m_session;
    Tsukino::Renderer::TextureHandle m_canvas;    // 画架の絵のテクスチャ（Easel のときだけ有効）

    int               m_cell = 1;    // 画架の絵の1画素の大きさ（ピクセル）
    std::vector<Drop> m_drops;

    // 完成した絵が、本物の絵に変わる演出
    Reveal                           m_reveal;
    PixelImage                       m_revealImage;
    Tsukino::Renderer::TextureHandle m_revealTexture;
    bool                             m_revealPending = false;    // 完成したが、まだ演出を見せていない
    bool                             m_revealing     = false;
    float                            m_revealTime    = 0.0f;
    u32                              m_lastPixel     = 0;    // 最後に塗った画素。波はここから広がる

    std::vector<Tsukino::ECS::Entity> m_caption;               // 演出のあとに現れる札
    float                             m_captionAlpha = 1.0f;

    View                                          m_view      = View::Easel;
    View                                          m_requested = View::Easel;
    std::string                                   m_detailId;
    int                                           m_room  = 1;    // 壁に出している部屋
    int                                           m_rooms = 1;    // 部屋の数
    std::string                                   m_findId;       // 次に壁を開いたら、この絵のある部屋を見せる
    GalleryQuery                                  m_query;
    Tab                                           m_tab        = Tab::Artist;
    IndexOrder                                    m_indexOrder = IndexOrder::Number;
    int                                           m_page       = 1;    // 目録のページ
    int                                           m_pages      = 1;
    std::vector<Loading>                          m_loading;
    std::shared_ptr<std::atomic<bool>>            m_loadingCanceled;    // 部屋を移ったら、読み始めていない原画は読まない
    std::vector<Tsukino::ECS::Entity>             m_entities;
    std::vector<Tsukino::Renderer::TextureHandle> m_textures;
    std::vector<Spot>                             m_spots;
    Tsukino::Asset::AssetHandle                   m_font;

    int   m_nextBottom      = 0;    // 完成した画面で、ここより上を押すと次の絵へ進む
    bool  m_ready           = false;
    bool  m_dirty           = true;     // 描き直しが要る
    int   m_framesToDraw    = 0;
    bool  m_unsaved         = false;    // 前回の保存から変わった
    bool  m_boundsChanged   = false;
    bool  m_recordsChanged  = false;    // 記録の画面を出してから、また押された
    float m_sinceRecords    = 0.0f;     // 記録の画面を最後に作ってからの秒数
    float m_sinceSave       = 0.0f;
    float m_sinceCompletion = 0.0f;    // 完成してからの秒数

    bool                              m_pressed = false;    // 窓の上で左ボタンを押している
    bool                              m_dragged = false;
    bool                              m_handCursor = false;
    int                               m_pressX = 0, m_pressY = 0;    // 押したときのカーソル（スクリーン座標）
    Tsukino::Core::Window::ScreenRect m_pressBounds;
};
