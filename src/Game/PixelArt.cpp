#include "Game/PixelArt.hpp"

#include <algorithm>
#include <cmath>

namespace {
    // 場所だけで決まる 0〜1 の値。起動のたびに木目が変わらないよう、乱数列は使わない
    float Hash(u32 x, u32 y, u32 seed) {
        u32 h = x * 374761393u + y * 668265263u + seed * 2246822519u;
        h     = (h ^ (h >> 13u)) * 1274126177u;
        h ^= h >> 16u;
        return static_cast<float>(h & 0xFFFFu) / 65535.0f;
    }

    Rgb Shade(Rgb c, float amount) {
        const auto channel = [amount](u8 v) { return static_cast<u8>(std::clamp(std::lround(static_cast<float>(v) * amount), 0L, 255L)); };
        return {channel(c.r), channel(c.g), channel(c.b)};
    }

    constexpr Rgb kWall{214, 207, 192};
    constexpr Rgb kCanvas{236, 230, 215};
    constexpr Rgb kGilt{176, 143, 82};

    Rgb WoodColor(const std::string& frame) {
        if(frame == "oak")
            return {139, 101, 62};
        if(frame == "black")
            return {52, 47, 43};
        return {94, 62, 42};    // walnut
    }

    Rgb WallColor(u32 x, u32 y) {
        // こてで均したむら（横に長い）と、細かな粒
        const float trowel = Hash(x / 9, y / 4, 11) - 0.5f;
        const float grain  = Hash(x, y, 12) - 0.5f;
        return Shade(kWall, 1.0f + trowel * 0.012f + grain * 0.014f);
    }
}    // namespace

namespace PixelArt {
    u32 FrameThickness(u32 paintingWidth, u32 paintingHeight) {
        const u32 side = std::max(paintingWidth, paintingHeight);
        return side >= 60 ? 6 : side >= 44 ? 5 : side >= 28 ? 4 : 3;
    }

    PixelImage FramedCanvas(u32 paintingWidth, u32 paintingHeight, const std::string& frame) {
        const u32  t = FrameThickness(paintingWidth, paintingHeight);
        PixelImage image(paintingWidth + t * 2, paintingHeight + t * 2);
        const Rgb  wood = WoodColor(frame);

        for(u32 y = 0; y < image.height; ++y) {
            for(u32 x = 0; x < image.width; ++x) {
                const u32 left = x, right = image.width - 1 - x;
                const u32 top = y, bottom = image.height - 1 - y;
                const u32 depth = std::min({left, right, top, bottom});    // 外側から何画素目か

                if(depth >= t) {
                    // 画布。縦糸と横糸が交互に見える
                    const float weave = ((x + y) % 2 == 0 ? 0.006f : -0.006f) + (Hash(x, y, 21) - 0.5f) * 0.012f;
                    image.Set(x, y, Shade(kCanvas, 1.0f + weave));
                    continue;
                }

                // 縦の棒と横の棒を45度で継ぐ。木目は棒の向きに流れる
                const bool vertical = std::min(left, right) < std::min(top, bottom);
                const bool lit      = vertical ? left < right : top < bottom;    // 光は左上から
                const u32  along    = vertical ? y : x;
                const u32  bar      = vertical ? (left < right ? 0u : 1u) : (top < bottom ? 2u : 3u);

                if(depth == t - 1) {
                    // 画布に接する金縁。ところどころ箔が擦れている
                    const float worn = Hash(along, bar, 31) > 0.86f ? 0.78f : 1.0f;
                    image.Set(x, y, Shade(kGilt, (lit ? 0.86f : 1.08f) * worn));
                    continue;
                }

                const u32   length = 5 + static_cast<u32>(Hash(depth, bar, 41) * 7.0f);    // 木目の1本の長さ
                const u32   offset = static_cast<u32>(Hash(depth, bar, 42) * 11.0f);
                const float grain  = (Hash((along + offset) / length, depth * 4 + bar, 43) - 0.5f) * 0.20f;
                float       light  = lit ? 1.10f : 0.84f;
                if(depth == 0)
                    light *= 0.74f;
                else if(depth == 1)
                    light *= 1.14f;
                if(std::min(left, right) == std::min(top, bottom))
                    light *= 0.80f;    // 継ぎ目
                image.Set(x, y, Shade(wood, light + grain));
            }
        }
        return image;
    }

    PixelImage Plate(u32 width, u32 height, const std::string& frame) {
        PixelImage image(width, height);
        // 文字を載せるので、額縁より暗く、木目も浅くする
        const Rgb wood = Shade(WoodColor(frame), frame == "black" ? 0.92f : 0.66f);
        for(u32 y = 0; y < height; ++y) {
            for(u32 x = 0; x < width; ++x) {
                const float grain = (Hash((x + y * 5) / 11, y, 61) - 0.5f) * 0.10f;
                const float edge  = y == 0 ? 0.60f : y == 1 ? 1.16f : y == height - 1 ? 0.76f : 1.0f;    // 上端は額縁の影
                image.Set(x, y, Shade(wood, edge + grain));
            }
        }
        return image;
    }

    PixelImage Plaster(u32 width, u32 height, u32 floorRows) {
        PixelImage image(width, height);
        const Rgb  board{92, 78, 64};
        for(u32 y = 0; y < height; ++y) {
            const u32 fromBottom = height - 1 - y;
            for(u32 x = 0; x < width; ++x) {
                if(fromBottom < floorRows) {
                    const float grain = (Hash(x / 13, y, 51) - 0.5f) * 0.10f;
                    image.Set(x, y, Shade(board, (fromBottom == floorRows - 1 ? 1.22f : 1.0f) + grain));
                } else {
                    image.Set(x, y, WallColor(x, y));
                }
            }
        }
        return image;
    }

    PixelImage EmptySpot(u32 width, u32 height) {
        PixelImage image(width, height);
        for(u32 y = 0; y < height; ++y) {
            for(u32 x = 0; x < width; ++x) {
                const u32   edge = std::min({x, y, width - 1 - x, height - 1 - y});
                const float fade = edge == 0 ? (Hash(x, y, 61) > 0.5f ? 0.965f : 0.985f) : 1.035f;    // 縁には埃が溜まる
                image.Set(x, y, Shade(WallColor(x + 40, y + 70), fade));
            }
        }
        const u32 nailX = width / 2;
        const u32 nailY = std::min(3u, height - 2);
        image.Set(nailX, nailY, {70, 64, 58});
        image.Set(nailX, nailY + 1, Shade(kWall, 0.80f));
        return image;
    }
}    // namespace PixelArt
