include "External/TsukinoEngine/Tools/premake/tsukino.lua"

workspace "IdleAtelier"
    startproject "IdleAtelier"
    location ".build"
    tsukino_workspace_defaults()

include "External/TsukinoEngine"

project "IdleAtelier"
    kind "WindowedApp"
    language "C++"
    cppdialect "C++20"
    location ".build"
    targetdir "bin/%{cfg.buildcfg}"
    objdir "bin-int/%{cfg.buildcfg}/%{prj.name}"

    files { "src/**.cpp", "src/**.hpp" }
    includedirs { "src" }

    tsukino_link()
    tsukino_release_payload()
    tsukino_icon("Assets/Icon/App.ico")

    filter "configurations:Release"
        postbuildcommands(tsukino_mirror_commands("Assets", "Assets"))
    filter {}

-- 画面を出さずに確かめられる部分（塗り・抽選・保存）のテスト。終了コード 0 なら成功
project "IdleAtelier.Tests"
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++20"
    location ".build"
    targetdir "bin/%{cfg.buildcfg}"
    objdir "bin-int/%{cfg.buildcfg}/%{prj.name}"

    files { "tests/**.cpp", "src/Game/**.cpp", "src/Game/**.hpp" }
    includedirs { "src" }

    tsukino_link()
