#pragma once
#include "Game/PixelArt.hpp"

#include <functional>

struct SDL_Tray;
struct SDL_TrayEntry;

// 通知領域のアイコンとメニュー
class TrayMenu {
public:
    std::function<void()>     onGallery;
    std::function<void()>     onRecords;
    std::function<void()>     onSettings;
    std::function<void(bool)> onTopmost;
    std::function<void()>     onQuit;

    TrayMenu() = default;
    ~TrayMenu();
    TrayMenu(const TrayMenu&)            = delete;
    TrayMenu& operator=(const TrayMenu&) = delete;

    bool Create(const PixelImage& icon, bool topmost);

    // 設定の画面で変えたとき、メニューの印を揃える
    void SetTopmost(bool topmost);

private:
    SDL_Tray*      m_tray    = nullptr;
    SDL_TrayEntry* m_topmost = nullptr;
};
