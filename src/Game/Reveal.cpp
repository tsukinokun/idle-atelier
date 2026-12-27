#include "Game/Reveal.hpp"

#include <Tsukino/Engine/Asset/Texture/ImageFile.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
    constexpr float kHold     = 0.45f;    // 描き上がったドット絵を、そのまま見せる間（秒）
    constexpr float kInterval = 0.70f;    // 次の波が出るまで
    constexpr float kTravel   = 0.75f;    // 波が端に届くまで
    constexpr float kJitter   = 0.10f;    // 波の縁の乱れ
    constexpr float kGlow     = 0.26f;    // 変わった直後の明るさが引くまで

    float Noise(u32 x, u32 y, u32 seed) {
        u32 h = x * 374761393u + y * 668265263u + seed * 2246822519u;
        h     = (h ^ (h >> 13u)) * 1274126177u;
        return static_cast<float>((h ^ (h >> 16u)) & 0xFFFFu) / 65535.0f;
    }

    // 色味を保ったまま明るくする。白を混ぜると、暗い絵で砂嵐のように見える
    u8 Brighten(u8 value, float amount) { return static_cast<u8>(std::min(255L, std::lround(static_cast<float>(value) * (1.0f + amount) + 26.0f * amount))); }

    PixelImage Shrink(const PixelImage& source, u32 width, u32 height) {
        auto       small = Tsukino::Asset::ResizeImagePixels({source.width, source.height, source.pixels}, 0, 0, source.width, source.height, width, height);
        PixelImage image;
        image.width  = small.width;
        image.height = small.height;
        image.pixels = std::move(small.pixels);
        return image;
    }
}    // namespace

Reveal::Reveal(const PixelImage& art, PixelImage original, u32 cell, u32 originX, u32 originY)
    : m_art(art) {
    const float centerX  = (static_cast<float>(originX) + 0.5f) / static_cast<float>(art.width);
    const float centerY  = (static_cast<float>(originY) + 0.5f) / static_cast<float>(art.height);
    const float aspect   = static_cast<float>(art.height) / static_cast<float>(art.width);
    const float farthest = std::hypot(std::max(centerX, 1.0f - centerX), std::max(centerY, 1.0f - centerY) * aspect);

    // 2倍、4倍と細かくし、原画の細かさに届いたら終わり
    u32 columns = art.width, rows = art.height;
    for(u32 scale = 2;; scale *= 2) {
        const bool last = scale >= cell;
        Step       step;
        step.columns = columns;
        step.rows    = rows;
        step.image   = last ? std::move(original) : Shrink(original, art.width * scale, art.height * scale);

        const u32   index = static_cast<u32>(m_steps.size());
        const float start = kHold + kInterval * static_cast<float>(index);
        step.times.reserve(static_cast<std::size_t>(columns) * rows);
        for(u32 y = 0; y < rows; ++y) {
            for(u32 x = 0; x < columns; ++x) {
                const float dx = (static_cast<float>(x) + 0.5f) / static_cast<float>(columns) - centerX;
                const float dy = ((static_cast<float>(y) + 0.5f) / static_cast<float>(rows) - centerY) * aspect;
                step.times.push_back(start + std::hypot(dx, dy) / farthest * kTravel + Noise(x, y, index) * kJitter);
            }
        }
        columns = step.image.width;
        rows    = step.image.height;
        m_steps.push_back(std::move(step));
        if(last)
            break;
    }
    m_duration = kHold + kInterval * static_cast<float>(m_steps.size() - 1) + kTravel + kJitter + kGlow;
}

void Reveal::Draw(float seconds, PixelImage& canvas) const {
    for(u32 y = 0; y < canvas.height; ++y) {
        for(u32 x = 0; x < canvas.width; ++x) {
            Rgb color = m_art.Get(x * m_art.width / canvas.width, y * m_art.height / canvas.height);
            // 届いている波のうち、いちばん細かいもの
            for(auto step = m_steps.rbegin(); step != m_steps.rend(); ++step) {
                const u32   column = x * step->columns / canvas.width, row = y * step->rows / canvas.height;
                const float since = seconds - step->times[static_cast<std::size_t>(row) * step->columns + column];
                if(since < 0.0f)
                    continue;
                color            = step->image.Get(x * step->image.width / canvas.width, y * step->image.height / canvas.height);
                const float glow = std::max(0.0f, 1.0f - since / kGlow) * 0.70f;
                if(glow > 0.0f)
                    color = {Brighten(color.r, glow), Brighten(color.g, glow), Brighten(color.b, glow)};
                break;
            }
            canvas.Set(x, y, color);
        }
    }
}
