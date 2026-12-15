#include "drawing.hpp"

#include <algorithm>
#include <cmath>

namespace vove::handlers::dxf {
namespace {
struct Stroke {
    DxfDrawing &im;
    int w, h;
    bool exhausted{}, marked{};
    double radius;
    std::array<int, 3> rgb{};
    size_t left = 16000000;
    void line(Point a, Point b) {
        const Point v = b - a;
        const double len = v.squared();
        if (len <= 1e-20)
            return;
        // Visit only a narrow band around each segment, even on long diagonals.
        const bool flip = std::abs(v.y) > std::abs(v.x);
        const double major = flip ? v.y : v.x, minor = flip ? v.x : v.y;
        const double aa = flip ? a.y : a.x, bb = flip ? b.y : b.x;
        const int lo = std::max(0, int(std::floor(std::min(aa, bb) - radius)));
        const int hi = std::min((flip ? h : w) - 1, int(std::ceil(std::max(aa, bb) + radius)));
        for (int i = lo; i <= hi; ++i) {
            const double center = (flip ? a.x : a.y) + (i + .5 - aa) * minor / major;
            const int start = std::max(0, int(std::floor(center - 2 * radius)));
            const int stop = std::min((flip ? w : h) - 1, int(std::ceil(center + 2 * radius)));
            for (int j = start; j <= stop; ++j) {
                if (!left) {
                    exhausted = true;
                    return;
                }
                --left;
                int x = flip ? j : i, y = flip ? i : j;
                Point q = Point{x + .5, y + .5} - a;
                const double t = std::clamp(q.dot(v) / len, 0., 1.);
                const double coverage =
                    std::clamp(radius - std::sqrt((q - v * t).squared()), 0., 1.);
                if (coverage == 0)
                    continue;
                auto p = im.rgba8.data() + static_cast<std::size_t>(y * w + x) * 4;
                marked = true;
                for (std::size_t k = 0; k < 3; ++k)
                    p[k] = std::min(p[k], static_cast<std::byte>(static_cast<unsigned char>(
                                              255.5 - (255 - rgb[k]) * coverage)));
            }
        }
    }
    void curve(Point a, Point b, Point c, Point d, int depth = 0) {
        if (exhausted)
            return;
        auto v = d - a;
        auto dist = [&](Point p) {
            auto u = p - a;
            return (u - v * std::clamp(u.dot(v) / std::max(1e-20, v.squared()), 0., 1.)).squared();
        };
        if (std::max(dist(b), dist(c)) < .0064) {
            line(a, d);
            return;
        }
        if (depth > 16) {
            exhausted = true;
            return;
        }
        auto ab = (a + b) * .5, bc = (b + c) * .5, cd = (c + d) * .5;
        auto abc = (ab + bc) * .5, bcd = (bc + cd) * .5, m = (abc + bcd) * .5;
        curve(a, ab, abc, m, depth + 1);
        curve(m, bcd, cd, d, depth + 1);
    }
};

} // namespace

DxfPreviewResult rasterize(std::span<const Curve> curves, std::uint32_t edge) {
    double left = 1e15, right = -1e15, bottom = 1e15, top = -1e15;
    for (const auto &c : curves)
        for (Point p : c.p) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            bottom = std::min(bottom, p.y);
            top = std::max(top, p.y);
        }
    const double x = right - left, y = top - bottom, extent = std::max(x, y);
    if (extent < 1.e-10)
        return {.status = DxfPreviewStatus::no_preview,
                .candidate = {},
                .diagnostic = "DXF has no extent"};
    const int size = static_cast<int>(std::min(edge, 2048U));
    if (size < 8)
        return {.status = DxfPreviewStatus::resource_limit,
                .candidate = {},
                .diagnostic = "DXF target too small"};
    // Fit between pixel centres, keeping narrow negative spaces visible on the grid.
    const int pad = std::max(3, size / 32);
    const double scale = (size - 2. * pad - 1) / extent;
    const int w = static_cast<int>(std::round(x * scale)) + 2 * pad + 1;
    const int h = static_cast<int>(std::round(y * scale)) + 2 * pad + 1;
    auto pixel = [&](Point p) {
        return Point{(p.x - left) * scale + (w - x * scale) * .5,
                     (top - p.y) * scale + (h - y * scale) * .5};
    };
    DxfDrawing image;
    image.width = static_cast<std::uint32_t>(w);
    image.height = static_cast<std::uint32_t>(h);
    image.rgba8.assign(static_cast<std::size_t>(w * h) * 4U, std::byte{255});
    Stroke pen{
        .im = image, .w = w, .h = h, .radius = .5 * (1 + std::clamp(size / 480., 1.15, 3.0))};
    for (const auto &c : curves) {
        pen.rgb = {int((c.rgb >> 16) & 255U), int((c.rgb >> 8) & 255U), int(c.rgb & 255U)};
        pen.curve(pixel(c.p[0]), pixel(c.p[1]), pixel(c.p[2]), pixel(c.p[3]));
        if (pen.exhausted)
            return {.status = DxfPreviewStatus::resource_limit,
                    .candidate = {},
                    .diagnostic = "DXF raster work limit"};
    }
    if (!pen.marked)
        return {.status = DxfPreviewStatus::no_preview,
                .candidate = {},
                .diagnostic = "No visible strokes"};
    return {.status = DxfPreviewStatus::success,
            .candidate = {},
            .diagnostic = {},
            .drawing = std::move(image)};
}
} // namespace vove::handlers::dxf
