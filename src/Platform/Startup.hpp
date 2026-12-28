#pragma once

// Windows にサインインしたとき、このアプリを自動で始めるための登録（今のユーザーだけ）。
// 登録があるかどうかは Windows に尋ねるので、保存データには持たない
namespace Startup {
    // いま動いているこの exe が登録されていれば true
    bool IsEnabled();
    bool SetEnabled(bool enabled);
}    // namespace Startup
