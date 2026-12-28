#pragma once
#include <Tsukino/Core/typedef.hpp>

#include <string>
#include <vector>

using Tsukino::u32;
using Tsukino::u8;

struct Rgb {
    u8 r = 0, g = 0, b = 0;
};

// sRGB の RGBA8 の画像。GPU へそのまま送れる並び
struct PixelImage {
    u32             width  = 0;
    u32             height = 0;
    std::vector<u8> pixels;

    PixelImage() = default;
    PixelImage(u32 w, u32 h)
        : width(w)
        , height(h)
        , pixels(static_cast<std::size_t>(w) * h * 4, 255) {}

    [[nodiscard]] Rgb Get(u32 x, u32 y) const {
        const u8* p = &pixels[(static_cast<std::size_t>(y) * width + x) * 4];
        return {p[0], p[1], p[2]};
    }
    void Set(u32 x, u32 y, Rgb c) {
        u8* p = &pixels[(static_cast<std::size_t>(y) * width + x) * 4];
        p[0]  = c.r;
        p[1]  = c.g;
        p[2]  = c.b;
    }
};

namespace PixelArt {
    // 額縁の太さ（絵の画素で数える）。大きな絵ほど太い
    u32 FrameThickness(u32 paintingWidth, u32 paintingHeight);

    // 額縁だけを描いた画像。内側は張ったばかりの画布。大きさは絵 + 太さ × 2
    PixelImage FramedCanvas(u32 paintingWidth, u32 paintingHeight, const std::string& frame);

    // 額縁の下に付ける木の札。額縁と同じ木で作る
    PixelImage Plate(u32 width, u32 height, const std::string& frame);

    // 漆喰の壁。下端の floorRows 行は幅木
    PixelImage Plaster(u32 width, u32 height, u32 floorRows);

    // 絵を外した跡。周りより日に焼けていない四角と、残った釘
    PixelImage EmptySpot(u32 width, u32 height);
}    // namespace PixelArt
