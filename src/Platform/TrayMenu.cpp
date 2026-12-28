#include "Platform/TrayMenu.hpp"

#include <Tsukino/Core/Log.hpp>

#include <SDL3/SDL.h>

TrayMenu::~TrayMenu() {
    if(m_tray)
        SDL_DestroyTray(m_tray);
}

bool TrayMenu::Create(const PixelImage& icon, bool topmost) {
    std::vector<u8> pixels  = icon.pixels;
    SDL_Surface*    surface = SDL_CreateSurfaceFrom(
        static_cast<int>(icon.width), static_cast<int>(icon.height), SDL_PIXELFORMAT_RGBA32, pixels.data(), static_cast<int>(icon.width * 4));
    m_tray = SDL_CreateTray(surface, "IdleAtelier");
    SDL_DestroySurface(surface);
    if(!m_tray) {
        Tsukino::Core::Log::Error(std::string("Failed to create the tray icon: ") + SDL_GetError());
        return false;
    }

    SDL_TrayMenu*  menu    = SDL_CreateTrayMenu(m_tray);
    SDL_TrayEntry* gallery = SDL_InsertTrayEntryAt(menu, -1, "画廊", SDL_TRAYENTRY_BUTTON);
    SDL_TrayEntry* records  = SDL_InsertTrayEntryAt(menu, -1, "記録", SDL_TRAYENTRY_BUTTON);
    SDL_TrayEntry* settings = SDL_InsertTrayEntryAt(menu, -1, "設定", SDL_TRAYENTRY_BUTTON);
    SDL_InsertTrayEntryAt(menu, -1, nullptr, 0);
    m_topmost              = SDL_InsertTrayEntryAt(menu, -1, "いつも手前に表示", SDL_TRAYENTRY_CHECKBOX);
    SDL_InsertTrayEntryAt(menu, -1, nullptr, 0);
    SDL_TrayEntry* quit = SDL_InsertTrayEntryAt(menu, -1, "終了", SDL_TRAYENTRY_BUTTON);
    SDL_SetTrayEntryChecked(m_topmost, topmost);

    SDL_SetTrayEntryCallback(gallery, [](void* self, SDL_TrayEntry*) { static_cast<TrayMenu*>(self)->onGallery(); }, this);
    SDL_SetTrayEntryCallback(records, [](void* self, SDL_TrayEntry*) { static_cast<TrayMenu*>(self)->onRecords(); }, this);
    SDL_SetTrayEntryCallback(settings, [](void* self, SDL_TrayEntry*) { static_cast<TrayMenu*>(self)->onSettings(); }, this);
    SDL_SetTrayEntryCallback(
        m_topmost, [](void* self, SDL_TrayEntry* entry) { static_cast<TrayMenu*>(self)->onTopmost(SDL_GetTrayEntryChecked(entry)); }, this);
    SDL_SetTrayEntryCallback(quit, [](void* self, SDL_TrayEntry*) { static_cast<TrayMenu*>(self)->onQuit(); }, this);
    return true;
}

void TrayMenu::SetTopmost(bool topmost) {
    if(m_topmost)
        SDL_SetTrayEntryChecked(m_topmost, topmost);
}
