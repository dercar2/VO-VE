#pragma once

#include "vove/handlers/dxf/embedded_preview.hpp"
#include <array>
#include <map>
#include <string_view>

namespace vove::handlers::dxf {

struct Point {
    double x{}, y{};
    Point operator+(Point b) const {
        return {x + b.x, y + b.y};
    }
    Point operator-(Point b) const {
        return {x - b.x, y - b.y};
    }
    Point operator*(double k) const {
        return {x * k, y * k};
    }
    double dot(Point b) const {
        return x * b.x + y * b.y;
    }
    double squared() const {
        return dot(*this);
    }
};

struct Curve {
    std::array<Point, 4> p;
    std::uint32_t rgb{};
};

DxfPreviewResult rasterize(std::span<const Curve> curves, std::uint32_t edge);

class DrawingReader {
  public:
    void section(std::string_view name);
    void group(int code, std::string_view value);
    void end_section();
    DxfPreviewResult render(std::uint32_t edge);

  private:
    struct Entity {
        std::string type, name, layer{"0"};
        int flags{}, degree{}, count{}, controls{}, color{256}, rgb{-1};
        bool visible{true}, has_dx{}, has_dy{}, has_y{}, unsupported{};
        std::vector<Point> pts;
        std::vector<double> knots, bulges;
        Point direction{}, scale{1, 1};
        double radius{}, from{}, to{};
        bool has_start{}, has_end{};
    };
    struct Block {
        Point base{};
        bool external{};
        std::vector<Entity> entities;
    };
    struct Layer {
        bool visible{true};
        int color{7}, rgb{-1};
    };
    struct Transform {
        Point origin{}, x{1, 0}, y{0, 1};
        Point map(Point p) const {
            return origin + x * p.x + y * p.y;
        }
    };

    void finish();
    void expand(const Block &, Transform, int depth, const std::string &layer,
                std::uint32_t inherited);
    void trace(const Entity &);
    void spline(const Entity &);
    void arc(Point center, Point axis, Point minor, double angle, double sweep);
    void add(Point a, Point b, Point c, Point d);
    void fail(DxfPreviewStatus reason = DxfPreviewStatus::no_preview) {
        if (status_ == DxfPreviewStatus::success)
            status_ = reason;
    }

    std::map<std::string, Layer> layers_;
    std::map<std::string, Block> blocks_;
    Block model_;
    Block *block_{};
    std::string section_;
    Entity entity_;
    bool polyline_{};
    bool vertex_{}, vertex_x_{};
    std::size_t groups_{}, records_{}, points_{}, work_{};
    DxfPreviewStatus status_{DxfPreviewStatus::success};
    Transform transform_;
    std::uint32_t ink_{};
    std::vector<Curve> curves_;
};

} // namespace vove::handlers::dxf
