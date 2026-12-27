#pragma once
#include <Tsukino/Core/Math/Random.hpp>
#include <Tsukino/Core/typedef.hpp>

#include <optional>
#include <string>
#include <vector>

using Tsukino::u32;

// 1枚の絵の塗り進み。どの画素が塗られたかだけを知っていて、色や描画は知らない。
class PaintSession {
public:
    PaintSession() = default;

    // progress は Progress() が返した文字列。空か、画素数と合わなければ白紙から始める
    PaintSession(u32 pixelCount, const std::string& progress, Tsukino::Core::Math::Random& random);

    // 未塗りの画素を1つ塗り、その番号を返す。塗り終わっていれば空
    std::optional<u32> PaintNext();

    [[nodiscard]] bool IsPainted(u32 pixel) const { return pixel < m_painted.size() && m_painted[pixel]; }
    [[nodiscard]] bool IsComplete() const { return !m_painted.empty() && m_remaining.empty(); }
    [[nodiscard]] u32  PixelCount() const { return static_cast<u32>(m_painted.size()); }
    [[nodiscard]] u32  PaintedCount() const { return PixelCount() - static_cast<u32>(m_remaining.size()); }

    // 保存用の文字列（4画素ごとに16進の1文字）
    [[nodiscard]] std::string Progress() const;

private:
    std::vector<bool> m_painted;
    std::vector<u32>  m_remaining;    // 混ぜてあるので、後ろから取ればランダムな順になる
};
