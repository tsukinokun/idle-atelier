#include "Game/TextLayout.hpp"

#include <string_view>

namespace {
    // UTF-8 を1文字ずつに分ける
    std::vector<std::string> Split(const std::string& text) {
        std::vector<std::string> characters;
        for(const char c : text) {
            if((static_cast<unsigned char>(c) & 0xC0u) != 0x80u || characters.empty())
                characters.emplace_back();
            characters.back() += c;
        }
        return characters;
    }

    float CharacterWidth(const std::string& character) { return character.size() == 1 ? 0.55f : 1.0f; }

    bool Contains(std::string_view set, const std::string& character) { return set.find(character) != std::string_view::npos; }

    constexpr std::string_view kNotAtStart = "、。」』）・ーぁぃぅぇぉっゃゅょァィゥェォッャュョ々！？";
    constexpr std::string_view kNotAtEnd   = "「『（";
}    // namespace

namespace TextLayout {
    float Width(const std::string& text) {
        float width = 0.0f;
        for(const std::string& character : Split(text)) width += CharacterWidth(character);
        return width;
    }

    std::vector<std::string> Wrap(const std::string& text, float width) {
        std::vector<std::string> lines;
        std::vector<std::string> line;
        float                    used  = 0.0f;
        const auto               flush = [&](std::vector<std::string> next) {
            std::string joined;
            for(const std::string& character : line) joined += character;
            lines.push_back(std::move(joined));
            line = std::move(next);
            used = 0.0f;
            for(const std::string& character : line) used += CharacterWidth(character);
        };

        for(const std::string& character : Split(text)) {
            if(!line.empty() && used + CharacterWidth(character) > width) {
                // 次の行へ連れていく文字。行の頭に置けない文字の前と、行の終わりに置けない括弧
                std::vector<std::string> carried;
                bool                     carry = Contains(kNotAtStart, character);
                while(line.size() > 1 && (carry || Contains(kNotAtEnd, line.back()))) {
                    carried.insert(carried.begin(), line.back());
                    line.pop_back();
                    carry = Contains(kNotAtStart, carried.front());
                }
                flush(std::move(carried));
            }
            line.push_back(character);
            used += CharacterWidth(character);
        }
        if(!line.empty())
            flush({});
        return lines;
    }
}    // namespace TextLayout
