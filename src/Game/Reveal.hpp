#pragma once
#include "Game/PixelArt.hpp"

#include <vector>

// 描き上がったドット絵が、本物の絵に変わっていく様子。時刻を渡すと、その瞬間の画像を作る。
// 最後に塗られた画素から波が広がり、通ったところの画素が割れて細かくなる。これを原画の細かさまで繰り返す。
class Reveal {
public:
    Reveal() = default;

    // original は art と同じ範囲の原画で、大きさは art の cell 倍。origin は波の中心になる art の画素
    Reveal(const PixelImage& art, PixelImage original, u32 cell, u32 originX, u32 originY);

    // canvas（original と同じ大きさ）に、seconds 秒後の姿を描く
    void Draw(float seconds, PixelImage& canvas) const;

    [[nodiscard]] float Duration() const { return m_duration; }

private:
    // 1段ぶん細かくした絵と、そこへ切り替わる時刻。時刻は1つ前の段の画素ごとに持つ
    struct Step {
        PixelImage         image;
        u32                columns = 0, rows = 0;
        std::vector<float> times;
    };

    PixelImage        m_art;
    std::vector<Step> m_steps;
    float             m_duration = 0.0f;
};
