#pragma once
#include <string>
#include <vector>

namespace TextLayout {
    // 文字の幅の見積もり（全角を1とする）
    float Width(const std::string& text);

    // width（全角の文字数）に収まるよう改行する。句読点や閉じ括弧は行の頭に、開き括弧は行の終わりに置かない
    std::vector<std::string> Wrap(const std::string& text, float width);
}    // namespace TextLayout
