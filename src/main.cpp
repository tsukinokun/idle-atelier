#include "Platform/TrayMenu.hpp"
#include "Scene/AtelierScene.hpp"

#include <Tsukino/Core/IO/FileSystem.hpp>
#include <Tsukino/Core/Input/InputSystem.hpp>
#include <Tsukino/Core/Log.hpp>
#include <Tsukino/Core/Window.hpp>
#include <Tsukino/Core/WindowsLean.hpp>
#include <Tsukino/Engine/Asset/Texture/ImageFile.hpp>
#include <Tsukino/EngineIntegration/EngineAPI.hpp>
#include <Tsukino/EngineIntegration/EngineContext.hpp>
#include <Tsukino/EngineIntegration/EngineIntegration.hpp>

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>

using Tsukino::Core::Window;

namespace {
    // 確認用の引数。普段は何も付けずに起動する
    struct Options {
        int         frames = 0;    // この回数だけ回して終わる（0 なら終わらない）
        int         clicks = 0;    // 起動した直後に、この回数だけ塗る
        float       autoPress = 0.0f;    // 1秒にこの回数だけ、押されたことにする
        int         room   = 0;    // 起動した直後に、この部屋の壁を開く
        std::string view;    // 起動した直後に、この画面を開く（records / settings）
        std::string saveDir;    // 保存先を変える（普段の進み具合を汚さない）
    };

    Options Parse(int argc, char* argv[]) {
        Options options;
        for(int i = 1; i < argc; ++i) {
            const std::string argument = argv[i];
            const auto        value    = [&](const char* name) { return argument.substr(std::string(name).size()); };
            if(argument.starts_with("--frames="))
                options.frames = std::atoi(value("--frames=").c_str());
            else if(argument.starts_with("--clicks="))
                options.clicks = std::atoi(value("--clicks=").c_str());
            else if(argument.starts_with("--auto="))
                options.autoPress = static_cast<float>(std::atof(value("--auto=").c_str()));
            else if(argument.starts_with("--save-dir="))
                options.saveDir = value("--save-dir=") + "/";
            else if(argument.starts_with("--view="))
                options.view = value("--view=");
            else if(argument.starts_with("--room="))
                options.room = std::atoi(value("--room=").c_str());
        }
        return options;
    }

    // 通知領域のアイコン。拡大率に合わせて描き分けたものから、縮めずに済む大きさを選ぶ
    PixelImage TrayIcon() {
        const int needed = GetSystemMetrics(SM_CXSMICON);
        const int size   = needed <= 16 ? 16 : needed <= 20 ? 20 : needed <= 24 ? 24 : 32;
        Tsukino::Asset::ImagePixels pixels;
        if(!Tsukino::Asset::LoadImagePixels(Tsukino::Core::Path("Assets/Icon/Tray" + std::to_string(size) + ".png"), pixels))
            return PixelArt::FramedCanvas(10, 10, "oak");
        PixelImage image(pixels.width, pixels.height);
        image.pixels = std::move(pixels.pixels);
        return image;
    }
}    // namespace

int main(int argc, char* argv[]) {
    Options options = Parse(argc, argv);

    // ショートカットなど別の場所から起動しても、Assets を見つけられるようにする（Debug では何も変わらない）
    std::error_code error;
    if(!options.saveDir.empty())
        options.saveDir = Tsukino::Core::Path(std::filesystem::absolute(Tsukino::Core::Path(options.saveDir).ToStdPath(), error)).string() + "/";
    std::filesystem::current_path(Tsukino::IO::FileSystem::GetAssetRootPath().ToStdPath(), error);

    // 2つ動くと、同じ保存ファイルを取り合い、1回のクリックで両方が塗られる
    const std::string mutexName = "IdleAtelier" + std::to_string(std::hash<std::string>{}(options.saveDir));
    const HANDLE      mutex     = CreateMutexA(nullptr, TRUE, mutexName.c_str());
    if(GetLastError() == ERROR_ALREADY_EXISTS)
        return EXIT_SUCCESS;

    const std::string saveDir =
        options.saveDir.empty() ? Tsukino::IO::FileSystem::GetUserDataPath("Tsukino", "IdleAtelier").string() + "/" : options.saveDir;
    Tsukino::Core::Log::SetLogFile(options.saveDir.empty() ? saveDir + "IdleAtelier.log" : "Logs/IdleAtelier.log");

    // 額縁が前面に無くても、最初のクリックから受け取る
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");

    Tsukino::EngineIntegration::EngineIntegration engine;
    if(!engine.Initialize(200, 200, "IdleAtelier", Window::WindowStyle::Popup))
        return EXIT_FAILURE;
    Window& window = *engine.GetContext().window;

    Tsukino::EngineIntegration::EngineAPI api(engine.GetContext());
    auto                                  owned = std::make_unique<AtelierScene>(saveDir + "save.json");
    AtelierScene&                         scene = *owned;
    api.ChangeScene(std::move(owned));
    for(int i = 0; i < 3 && !scene.IsReady(); ++i) {
        if(!api.ProcessMessages())
            return EXIT_FAILURE;
        api.Update(0.0f);
        api.Render();
    }

    for(int i = 0; i < options.clicks; ++i) scene.OnPressAnywhere(Press::Click);
    if(options.room > 0)
        scene.OpenRoom(options.room);
    if(options.view == "records")
        scene.OpenRecords();
    if(options.view == "settings")
        scene.OpenSettings();
    // 左ボタンとホイールの押し込みを数える
    window.SetGlobalMouseCallback([&scene](Tsukino::Input::KeyCode button, bool pressed) {
        using Tsukino::Input::KeyCode;
        if(pressed && (button == KeyCode::LButton || button == KeyCode::MButton))
            scene.OnPressAnywhere(Press::Click);
    });

    // キーは押された回数だけを数える。どのキーかはエンジンからも渡されない
    window.SetGlobalKeyPressCallback([&scene] { scene.OnPressAnywhere(Press::Key); });

    // タスクバーから最小化されていても、メニューで選んだ画面が見えるようにする
    const HWND hwnd    = static_cast<HWND>(window.GetNativeHandle());
    const auto restore = [hwnd] {
        if(IsIconic(hwnd))
            ShowWindow(hwnd, SW_RESTORE);
    };

    TrayMenu tray;
    tray.onGallery  = [&scene, restore] { restore(); scene.OpenWall(); };
    tray.onRecords  = [&scene, restore] { restore(); scene.OpenRecords(); };
    tray.onSettings = [&scene, restore] { restore(); scene.OpenSettings(); };
    tray.onTopmost = [&scene](bool topmost) { scene.SetTopmost(topmost); };
    tray.onQuit    = [&window] { window.RequestClose(); };
    scene.onTopmostChanged = [&tray](bool topmost) { tray.SetTopmost(topmost); };
    tray.Create(TrayIcon(), scene.IsTopmost());

    float presses   = 0.0f;    // --auto の端数
    bool  minimized = false;
    auto  last    = std::chrono::steady_clock::now();
    for(int frame = 0; (options.frames == 0 || frame < options.frames) && api.ProcessMessages(); ++frame) {
        const auto  now       = std::chrono::steady_clock::now();
        const float deltaTime = std::min(std::chrono::duration<float>(now - last).count(), 1.0f / 15.0f);
        last                  = now;

        for(presses += options.autoPress * deltaTime; presses >= 1.0f; presses -= 1.0f) scene.OnPressAnywhere(Press::Click);

        // 最小化から戻ったら、その間に変わった大きさで描き直す
        const bool wasMinimized = std::exchange(minimized, IsIconic(hwnd) != FALSE);
        const bool changed      = scene.Tick(deltaTime) || (wasMinimized && !minimized);
        if(scene.TakeBoundsChanged() && !api.ProcessMessages())
            break;

        // 絵が変わったときだけ描く。入力の「押した瞬間」は Update で次へ進むので、描かなくても進めておく
        if(changed) {
            api.Update(deltaTime);
            api.Render();
        } else {
            engine.GetContext().inputSystem->Update();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(scene.IsMoving() ? 8 : 33));
    }

    window.SetGlobalMouseCallback(nullptr);
    window.SetGlobalKeyPressCallback(nullptr);
    scene.onTopmostChanged = nullptr;
    scene.Save();
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return EXIT_SUCCESS;
}
