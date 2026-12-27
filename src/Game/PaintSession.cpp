#include "Game/PaintSession.hpp"

namespace {
    int HexValue(char c) {
        if(c >= '0' && c <= '9')
            return c - '0';
        if(c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        return -1;
    }

    std::vector<bool> Decode(u32 pixelCount, const std::string& text) {
        std::vector<bool> painted(pixelCount, false);
        if(text.size() != (pixelCount + 3) / 4)
            return painted;
        for(u32 i = 0; i < pixelCount; ++i) {
            const int value = HexValue(text[i / 4]);
            if(value < 0)
                return std::vector<bool>(pixelCount, false);
            painted[i] = ((value >> (i % 4)) & 1) != 0;
        }
        return painted;
    }
}    // namespace

PaintSession::PaintSession(u32 pixelCount, const std::string& progress, Tsukino::Core::Math::Random& random)
    : m_painted(Decode(pixelCount, progress)) {
    for(u32 i = 0; i < pixelCount; ++i) {
        if(!m_painted[i])
            m_remaining.push_back(i);
    }
    random.Shuffle(m_remaining);
}

std::optional<u32> PaintSession::PaintNext() {
    if(m_remaining.empty())
        return std::nullopt;
    const u32 pixel = m_remaining.back();
    m_remaining.pop_back();
    m_painted[pixel] = true;
    return pixel;
}

std::string PaintSession::Progress() const {
    std::string text((m_painted.size() + 3) / 4, '0');
    for(std::size_t digit = 0; digit < text.size(); ++digit) {
        int value = 0;
        for(std::size_t bit = 0; bit < 4; ++bit) {
            const std::size_t pixel = digit * 4 + bit;
            if(pixel < m_painted.size() && m_painted[pixel])
                value |= 1 << bit;
        }
        text[digit] = "0123456789abcdef"[value];
    }
    return text;
}
