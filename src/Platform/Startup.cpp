#include "Platform/Startup.hpp"

#include <Tsukino/Core/Log.hpp>
#include <Tsukino/Core/WindowsLean.hpp>

#include <string>

#pragma comment(lib, "advapi32.lib")

namespace {
    constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    constexpr const wchar_t* kName   = L"IdleAtelier";

    // 空白を含む場所でも1つの名前と読まれるよう、引用符で囲む
    std::wstring Command() {
        std::wstring path(32768, L'\0');
        path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
        return L"\"" + path + L"\"";
    }
}    // namespace

bool Startup::IsEnabled() {
    std::wstring value(32768, L'\0');
    DWORD        bytes = static_cast<DWORD>(value.size() * sizeof(wchar_t));
    if(RegGetValueW(HKEY_CURRENT_USER, kRunKey, kName, RRF_RT_REG_SZ, nullptr, value.data(), &bytes) != ERROR_SUCCESS)
        return false;
    return _wcsicmp(value.c_str(), Command().c_str()) == 0;
}

bool Startup::SetEnabled(bool enabled) {
    LSTATUS result = ERROR_SUCCESS;
    if(enabled) {
        const std::wstring command = Command();
        result = RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kName, REG_SZ, command.c_str(), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
        result = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kName);
        if(result == ERROR_FILE_NOT_FOUND)
            result = ERROR_SUCCESS;
    }
    if(result != ERROR_SUCCESS)
        Tsukino::Core::Log::Error("Failed to change the startup registration (error " + std::to_string(result) + ")");
    return result == ERROR_SUCCESS;
}
