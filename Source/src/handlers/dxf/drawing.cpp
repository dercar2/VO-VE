#include "drawing.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>

#ifdef __APPLE__
#include <cerrno>
#include <xlocale.h>
#endif

namespace vove::handlers::dxf {
namespace {
constexpr double pi = std::numbers::pi;
constexpr double tau = pi * 2.;
constexpr std::size_t max_curves = 65536;
constexpr auto limit = DxfPreviewStatus::resource_limit;
constexpr auto invalid = DxfPreviewStatus::malformed;

template <typename T>
bool parse_number(std::string_view value, T &out) {
    const auto end = value.data() + value.size();
    const auto result = std::from_chars(value.data(), end, out);
    return result.ec == std::errc{} && result.ptr == end;
}

#ifdef __APPLE__
// CLT 16.4 lacks floating-point from_chars. Keep the DXF decimal grammar
// independent of the user's locale; strtod_l alone would also accept hex.
bool parse_number(std::string_view value, double &out) {
    if (value.empty() || value.front() == '+' ||
        value.find_first_not_of("0123456789.+-eE") != std::string_view::npos)
        return false;
    const std::string text(value);
    char *end{};
    errno = 0;
    out = strtod_l(text.c_str(), &end, LC_C_LOCALE);
    return end == text.c_str() + text.size() && !(errno == ERANGE && out == 0.);
}
#endif

std::string key(std::string_view value) {
    std::string result(value);
    for (auto &c : result)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    return result;
}

// Indexed drawing colours, adapted for a white preview rather than a CAD black canvas.
std::uint32_t color_index(int index) {
    static constexpr std::uint32_t basic[] = {0x202020, 0xff0000, 0xc0a000, 0x009d00, 0x009999,
                                              0x0000ff, 0xff00ff, 0x202020, 0x808080, 0xb0b0b0};
    if (index == 256)
        return basic[7];
    if (index < 10)
        return basic[index];
    if (index >= 250)
        return 0x303030U + 0x202020U * static_cast<unsigned>(index - 250);
    const int hue = (index / 10) - 1;
    constexpr int levels[]{255, 165, 127, 76, 38};
    auto channel = [&](int offset) {
        const int distance = std::abs((hue + offset) % 24 - 12);
        const int value = levels[(index % 10) / 2];
        const int primary = (std::clamp(distance - 4, 0, 4) * value + 2) / 4;
        return static_cast<unsigned>(index % 2 ? (primary + value) / 2 : primary);
    };
    return (channel(0) << 16) | (channel(16) << 8) | channel(8);
}

bool valid(Point p) {
    return std::isfinite(p.squared()) && p.squared() <= 1.e22;
}
} // namespace

void DrawingReader::section(std::string_view name) {
    if (name == "TABLES" || name == "BLOCKS" || name == "ENTITIES")
        section_ = name;
}

void DrawingReader::end_section() {
    if (status_ == DxfPreviewStatus::success)
        finish();
    if (block_ || polyline_)
        fail(invalid);
    section_.clear();
}

void DrawingReader::group(int code, std::string_view value) {
    if (section_.empty() || status_ != DxfPreviewStatus::success)
        return;
    if (++groups_ > 1'000'000) {
        fail(limit);
        return;
    }
    if (code == 0) {
        if (++records_ > 65'536 || value.size() > 64) {
            fail(limit);
            return;
        }
        if (polyline_) {
            if (value != "VERTEX" && value != "SEQEND") {
                fail(invalid);
                return;
            }
            if (vertex_ && (!vertex_x_ || !entity_.has_y)) {
                fail(invalid);
                return;
            }
            vertex_ = value == "VERTEX";
            vertex_x_ = false;
            if (vertex_) {
                return;
            }
            polyline_ = false;
            finish();
            return;
        }
        finish();
        if (section_ == "TABLES" && value != "LAYER")
            return;
        if (value == "POLYLINE")
            polyline_ = true;
        entity_.type = value;
        return;
    }
    auto &s = entity_;
    if (s.type.empty())
        return;
    auto number = [&]<typename T>(T &out) {
        if (value.starts_with('+'))
            value.remove_prefix(1);
        if (!parse_number(value, out) ||
            !std::isfinite(double(out)) || std::abs(double(out)) > 1.e9)
            fail(invalid);
    };
    auto real = [&]() {
        double v{};
        number(v);
        return v;
    };
    auto integer = [&]() {
        int v{};
        number(v);
        return v;
    };
    if ((polyline_ || s.type == "LWPOLYLINE") && (code == 40 || code == 41 || code == 43)) {
        // A wide polyline is an area, not just its centre line.
        if (real() != 0)
            s.unsupported = true;
        return;
    }
    if (vertex_ && code != 10 && code != 20 && code != 30 && code != 42 && code != 70)
        return;
    switch (code) {
    case 2:
    case 8:
        if (value.empty() || value.size() > 255) {
            fail(limit);
            return;
        }
        (code == 2 ? s.name : s.layer) = key(value);
        break;
    case 60:
    case 67:
        if (integer() != 0)
            s.visible = false;
        break;
    case 62:
        s.color = integer();
        break;
    case 420:
        s.rgb = integer();
        break;
    case 70:
        if (vertex_) {
            if (integer() != 0)
                s.unsupported = true;
        } else
            s.flags = integer();
        break;
    case 10:
        if (polyline_ && !vertex_)
            break;
        if (vertex_ && vertex_x_) {
            fail(invalid);
            return;
        }
        vertex_x_ = vertex_;
        if (++points_ > 131072) {
            fail(limit);
            return;
        }
        if (!s.pts.empty() && !s.has_y) {
            fail(invalid);
            return;
        }
        s.pts.push_back({real(), 0});
        s.has_y = false;
        if (polyline_ || s.type == "LWPOLYLINE")
            s.bulges.push_back(0);
        break;
    case 20:
        if (polyline_ && !vertex_)
            break;
        if (s.pts.empty() || s.has_y) {
            fail(invalid);
            return;
        }
        s.pts.back().y = real();
        s.has_y = true;
        break;
    case 11:
        s.direction.x = real();
        s.has_dx = true;
        break;
    case 21:
        s.direction.y = real();
        s.has_dy = true;
        break;
    case 30:
    case 31:
    case 38:
    case 39:
    case 210:
    case 220:
        if (real() != 0)
            s.unsupported = true;
        break;
    case 230:
        if (real() != 1)
            s.unsupported = true;
        break;
    case 40:
        if (s.type == "SPLINE") {
            if (s.knots.size() >= max_curves + 4) {
                fail(limit);
                return;
            }
            s.knots.push_back(real());
        } else
            s.radius = real();
        break;
    case 41:
        if (s.type == "SPLINE" && real() != 1)
            s.unsupported = true;
        else if (s.type == "INSERT")
            s.scale.x = real();
        else if (s.type == "ELLIPSE") {
            s.from = real();
            s.has_start = true;
        }
        break;
    case 42:
        if (polyline_ || s.type == "LWPOLYLINE") {
            if (s.bulges.empty() || (vertex_ && !vertex_x_)) {
                fail(invalid);
                return;
            }
            s.bulges.back() = real();
        } else if (s.type == "INSERT")
            s.scale.y = real();
        else if (s.type == "ELLIPSE") {
            s.to = real();
            s.has_end = true;
        }
        break;
    case 50:
        s.from = real();
        s.has_start = true;
        break;
    case 51:
        s.to = real();
        s.has_end = true;
        break;
    case 66:
        if (s.type == "INSERT" && integer() != 0)
            s.unsupported = true;
        break;
    case 71:
        s.degree = integer();
        break;
    case 72:
    case 90:
        s.count = integer();
        break;
    case 73:
        s.controls = integer();
        break;
    }
}

void DrawingReader::finish() {
    if (entity_.type.empty())
        return;
    Entity s = std::move(entity_);
    entity_ = {};
    if (s.color < -255 || s.color > 256 || s.rgb < -1 || s.rgb > 0xffffff) {
        fail(invalid);
        return;
    }
    if (section_ == "TABLES") {
        if (layers_.size() >= 4096) {
            fail(limit);
            return;
        }
        layers_[s.name] = {s.visible && s.color >= 0 && !(s.flags & 1), std::abs(s.color), s.rgb};
        return;
    }
    if (section_ == "BLOCKS") {
        if (s.type == "BLOCK") {
            if (blocks_.size() >= 4096) {
                fail(limit);
                return;
            }
            if (block_ || s.name.empty() || blocks_.contains(s.name)) {
                fail(invalid);
                return;
            }
            block_ = &blocks_[s.name];
            block_->external =
                s.unsupported || (s.flags & 12) != 0 || s.pts.size() != 1 || !s.has_y;
            if (!block_->external)
                block_->base = s.pts.front();
            return;
        }
        if (s.type == "ENDBLK") {
            block_ = nullptr;
            return;
        }
        if (!block_) {
            fail(invalid);
            return;
        }
    }
    if (s.visible)
        (block_ ? *block_ : model_).entities.push_back(std::move(s));
}

void DrawingReader::expand(const Block &block, Transform transform, int depth,
                           const std::string &parent_layer, std::uint32_t inherited) {
    if (depth > 12) {
        fail(limit);
        return;
    }
    if (block.external) {
        fail();
        return;
    }
    for (const auto &s : block.entities) {
        if (status_ != DxfPreviewStatus::success)
            return;
        if (++work_ > 131072) {
            fail(limit);
            return;
        }
        const auto &name = s.layer == "0" ? parent_layer : s.layer;
        const auto layer = layers_.find(name);
        if (layer != layers_.end() && !layer->second.visible)
            continue;
        if (s.unsupported || s.color < 0) {
            fail();
            return;
        }
        const bool by_layer = s.color == 256 && layer != layers_.end();
        const int index = by_layer ? layer->second.color : s.color;
        const int rgb = s.rgb < 0 && by_layer ? layer->second.rgb : s.rgb;
        ink_ =
            rgb >= 0 ? static_cast<unsigned>(rgb) : (index == 0 ? inherited : color_index(index));
        if (ink_ == 0xffffff)
            ink_ = 0x202020;
        if (s.type != "INSERT") {
            transform_ = transform;
            trace(s);
            continue;
        }
        const auto child = blocks_.find(s.name);
        if (child == blocks_.end() || s.pts.size() != 1 || !s.has_y || s.scale.x == 0 ||
            s.scale.y == 0 || s.flags > 1 || s.degree > 1) {
            fail();
            return;
        }
        const auto angle = s.from * pi / 180.;
        const auto sn = std::sin(angle), cs = std::cos(angle);
        const auto x = (transform.x * cs + transform.y * sn) * s.scale.x;
        const auto y = (transform.y * cs - transform.x * sn) * s.scale.y;
        const auto origin =
            transform.map(s.pts.front()) - x * child->second.base.x - y * child->second.base.y;
        if (!valid(origin) || !valid(x) || !valid(y)) {
            fail(limit);
            return;
        }
        expand(child->second, {origin, x, y}, depth + 1, name, ink_);
    }
}

void DrawingReader::add(Point a, Point b, Point c, Point d) {
    if (curves_.size() >= max_curves) {
        fail(limit);
        return;
    }
    Curve curve{{transform_.map(a), transform_.map(b), transform_.map(c), transform_.map(d)}, ink_};
    for (auto p : curve.p)
        if (!valid(p)) {
            fail(invalid);
            return;
        }
    curves_.push_back(curve);
}

void DrawingReader::arc(Point center, Point axis, Point minor, double angle, double sweep) {
    if (std::abs(sweep) > tau + 1e-8 || sweep == 0) {
        fail(invalid);
        return;
    }
    const int n = static_cast<int>(std::ceil(std::abs(sweep) * 2 / pi));
    const double step = sweep / n, k = (4. / 3.) * std::tan(step / 4);
    auto point = [&](double a) { return center + axis * std::cos(a) + minor * std::sin(a); };
    auto tangent = [&](double a) { return (minor * std::cos(a) - axis * std::sin(a)) * k; };
    for (int i = 0; i < n; ++i) {
        auto a = point(angle), b = point(angle + step);
        add(a, a + tangent(angle), b - tangent(angle + step), b);
        angle += step;
    }
}
void DrawingReader::spline(const Entity &s) {
    const auto &k = s.knots;
    const auto &p = s.pts;
    work_ += p.size();
    if (work_ > 131072) {
        fail(limit);
        return;
    }
    if (s.degree != 3 || p.size() < 4 || k.size() != p.size() + 4 || s.controls != int(p.size()) ||
        s.count != int(k.size()) || !std::is_sorted(k.begin(), k.end()) || k[3] >= k[p.size()]) {
        fail(s.degree == 3 ? invalid : DxfPreviewStatus::no_preview);
        return;
    }
    // The polar form of a polynomial B-spline gives the Bezier controls of each
    // nonempty knot span. Repeated knots are legal, including multiplicity four.
    for (size_t i = 3; i < p.size() && status_ == DxfPreviewStatus::success; ++i) {
        double a = k[i], b = k[i + 1];
        if (a == b)
            continue;
        Point control[4];
        for (int j = 0; j <= 3; ++j) {
            Point d[]{p[i - 3], p[i - 2], p[i - 1], p[i]};
            for (int r = 1; r <= 3; ++r) {
                const double u = r <= 3 - j ? a : b;
                for (int t = 3; t >= r; --t) {
                    auto m = i - 3 + static_cast<size_t>(t);
                    const double f = (u - k[m]) / (k[m + 4 - static_cast<size_t>(r)] - k[m]);
                    d[t] = d[t - 1] * (1 - f) + d[t] * f;
                }
            }
            control[j] = d[3];
        }
        add(control[0], control[1], control[2], control[3]);
    }
}

void DrawingReader::trace(const Entity &s) {
    if (s.pts.empty() || !s.has_y) {
        fail();
        return;
    }
    const Point start = s.pts.front();
    if (s.type == "SPLINE") {
        spline(s);
        return;
    }
    if (s.type == "POLYLINE" || s.type == "LWPOLYLINE") {
        const auto n = s.pts.size();
        if (n < 2 || (s.type == "LWPOLYLINE" && s.count != static_cast<int>(n))) {
            fail(invalid);
            return;
        }
        if (s.flags & ~129) {
            fail();
            return;
        }
        const auto count = (s.flags & 1) ? n : n - 1;
        for (std::size_t i = 0; i < count && status_ == DxfPreviewStatus::success; ++i) {
            auto a = s.pts[i], b = s.pts[(i + 1) % n], v = b - a;
            double t = s.bulges[i];
            if (std::abs(t) < 1.e-10)
                add(a, a, b, b);
            else {
                Point c = (a + b) * .5 + Point{-v.y, v.x} * ((1 - t * t) / (4 * t));
                const auto axis = a - c;
                arc(c, axis, {-axis.y, axis.x}, 0., 4 * std::atan(t));
            }
        }
        return;
    }
    if (s.pts.size() != 1) {
        fail();
        return;
    }
    if (s.type == "LINE" && s.has_dx && s.has_dy) {
        add(start, start, s.direction, s.direction);
    } else if (s.type == "CIRCLE" || s.type == "ARC" || s.type == "ELLIPSE") {
        if (s.radius <= 0) {
            fail(invalid);
            return;
        }
        const bool ellipse = s.type == "ELLIPSE";
        if (ellipse && (!s.has_dx || !s.has_dy || s.radius > 1 || s.direction.squared() == 0)) {
            fail(invalid);
            return;
        }
        if (s.type == "ARC" && (!s.has_start || !s.has_end)) {
            fail(invalid);
            return;
        }
        const auto axis = ellipse ? s.direction : Point{s.radius, 0};
        const auto minor = Point{-axis.y, axis.x} * (ellipse ? s.radius : 1.);
        const auto unit = ellipse ? 1. : pi / 180.;
        const auto a = s.from * unit;
        auto sweep = (s.has_end ? s.to * unit : tau) - a;
        if (sweep < 0)
            sweep += tau;
        arc(start, axis, minor, a, sweep);
    } else
        fail();
}

DxfPreviewResult DrawingReader::render(std::uint32_t edge) {
    if (status_ == DxfPreviewStatus::success)
        expand(model_, {}, 0, "0", 0x202020);
    if (status_ == DxfPreviewStatus::success && !curves_.empty())
        return rasterize(curves_, edge);
    if (status_ == DxfPreviewStatus::success)
        fail();
    return {.status = status_,
            .candidate = {},
            .diagnostic = "DXF has no usable planar drawing or saved thumbnail"};
}

} // namespace vove::handlers::dxf
