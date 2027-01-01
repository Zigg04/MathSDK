#include "steps.h"

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <complex>
#include <limits>
#include <type_traits>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/symengine_exception.h>

namespace mathsdk
{
namespace
{

constexpr double far_step = 1.0 / 16;
constexpr double mid_step = 1.0 / 512;
constexpr double near_step = 1.0 / 16384;

struct Side
{
    bool unbounded = false;
    std::optional<CurvePoint> end;
};

struct Cut
{
    double at;
    std::optional<CurvePoint> left;
    std::optional<CurvePoint> right;
};

class Sampler
{
public:
    Sampler(const std::function<double(double)> &f, double lower, double upper, int count)
        : f_(f), lower_(lower), upper_(upper), step_((upper - lower) / (count - 1))
    {
        if (!std::isfinite(upper - lower)) {
            throw SymEngine::NotImplementedError("the interval is too long for a double");
        }
        for (int k = 0; k < count; ++k) {
            const double x = k == count - 1 ? upper : lower + (upper - lower) * k / (count - 1);
            grid_.push_back({x, f(x)});
        }
        std::vector<double> heights;
        for (const auto &point : grid_) {
            if (std::isfinite(point.y)) {
                heights.push_back(point.y);
            }
        }
        if (heights.empty()) {
            return;
        }
        std::sort(heights.begin(), heights.end());
        // The tenth on each side may be the flanks of an asymptote.
        const auto tenth = heights.size() / 10;
        height_ = heights[heights.size() - 1 - tenth] - heights[tenth];
        if (height_ == 0) {
            height_ = heights.back() - heights.front();
        }
        height_ = std::max(height_, 1e-9 * std::max(std::abs(heights.front()), std::abs(heights.back())));
    }

    std::vector<std::vector<CurvePoint>> stretches()
    {
        const auto cuts = find_cuts();
        std::vector<std::vector<CurvePoint>> result;
        std::vector<CurvePoint> current;
        const auto close = [&] {
            if (!current.empty()) {
                result.push_back(refined(current));
            }
            current.clear();
        };
        std::size_t next = 0;
        double resume = lower_;
        const auto cross = [&] {
            const auto &cut = cuts[next++];
            if (cut.left) {
                while (!current.empty() && current.back().x >= cut.left->x) {
                    current.pop_back();
                }
                current.push_back(*cut.left);
            }
            close();
            resume = cut.at;
            if (cut.right) {
                current.push_back(*cut.right);
                resume = cut.right->x;
            }
        };
        for (const auto &point : grid_) {
            while (next < cuts.size() && cuts[next].at <= point.x) {
                cross();
            }
            if (std::isfinite(point.y) && (current.empty() ? point.x >= resume : point.x > current.back().x)) {
                current.push_back(point);
            }
        }
        while (next < cuts.size()) {
            cross();
        }
        close();
        return result;
    }

private:
    const std::function<double(double)> &f_;
    double lower_;
    double upper_;
    double step_;
    double height_ = 0;
    std::vector<CurvePoint> grid_;

    bool finite(std::size_t k) const { return std::isfinite(grid_[k].y); }

    // Toward an asymptote each stage, 32 times closer than the one before,
    // climbs at least as much as that one, and the last step more still. Toward a finite value, even with
    // a vertical tangent such as that of sqrt(x), it climbs less.
    Side approach(double at, double span) const
    {
        const double outer = f_(at + span * far_step);
        const double middle = f_(at + span * mid_step);
        const double inner = f_(at + span * near_step);
        Side side;
        const double climb = inner - middle;
        const double exact = f_(at);
        const bool arrives = std::isfinite(exact) && std::abs(exact - inner) <= std::abs(climb) + 1e-9 * height_;
        side.unbounded = !std::isfinite(middle) || !std::isfinite(inner)
            || (!arrives && std::abs(climb) >= 0.8 * std::abs(middle - outer) && (climb > 0) == (middle > outer)
                && std::abs(climb) > 1e-3 * height_);
        if (side.unbounded) {
            for (double part = mid_step; part < 1 && !side.end; part *= 2) {
                const double x = at + span * part;
                const double y = f_(x);
                if (std::isfinite(y)) {
                    side.end = CurvePoint{x, y};
                }
            }
            return side;
        }
        side.end = arrives ? CurvePoint{at, exact} : CurvePoint{at + span * near_step, inner};
        return side;
    }

    // Below a hundredth of the height it may be rounding noise, such as that
    // of (1 - cos(x))/x**2 near 0.
    bool jumps(double at) const
    {
        const auto gap = [&](double part) {
            return std::abs(f_(at + step_ * part) - f_(at - step_ * part));
        };
        const double near = gap(near_step);
        return near >= 0.8 * gap(mid_step) && near > 1e-2 * height_;
    }

    double edge(double defined, double undefined) const
    {
        for (int k = 0; k < 60; ++k) {
            const double middle = defined + (undefined - defined) / 2;
            (std::isfinite(f_(middle)) ? defined : undefined) = middle;
        }
        return std::abs(defined) < 1e-9 * step_ && std::isfinite(f_(0)) ? 0 : defined;
    }

    std::optional<double> steepest(double lo, double hi) const
    {
        double f_lo = f_(lo);
        double f_hi = f_(hi);
        const double rise = std::abs(f_hi - f_lo);
        for (int k = 0; k < 50; ++k) {
            if (std::abs(f_hi - f_lo) <= 0.5 * rise) {
                return std::nullopt;
            }
            const double middle = lo + (hi - lo) / 2;
            const double f_middle = f_(middle);
            if (!std::isfinite(f_middle)) {
                return middle;
            }
            if (std::abs(f_middle - f_lo) > std::abs(f_hi - f_middle)) {
                hi = middle;
                f_hi = f_middle;
            } else {
                lo = middle;
                f_lo = f_middle;
            }
        }
        return hi;
    }

    double summit(double lo, double hi, double sign) const
    {
        constexpr double golden = 0.6180339887498949;
        double left = hi - golden * (hi - lo);
        double right = lo + golden * (hi - lo);
        double f_left = f_(left);
        double f_right = f_(right);
        for (int k = 0; k < 75; ++k) {
            if (!std::isfinite(f_left)) {
                return left;
            }
            if (!std::isfinite(f_right)) {
                return right;
            }
            if (sign * f_left > sign * f_right) {
                hi = right;
                right = left;
                f_right = f_left;
                left = hi - golden * (hi - lo);
                f_left = f_(left);
            } else {
                lo = left;
                left = right;
                f_left = f_right;
                right = lo + golden * (hi - lo);
                f_right = f_(right);
            }
        }
        return lo + (hi - lo) / 2;
    }

    void consider(double at, std::vector<Cut> &cuts) const
    {
        if (at <= lower_ || at >= upper_
            || std::any_of(cuts.begin(), cuts.end(), [&](const Cut &cut) { return std::abs(cut.at - at) < step_ / 8; })) {
            return;
        }
        const auto left = approach(at, -step_);
        const auto right = approach(at, step_);
        if (left.unbounded || right.unbounded || jumps(at)) {
            cuts.push_back({at, left.end, right.end});
        }
    }

    std::vector<Cut> find_cuts() const
    {
        std::vector<Cut> cuts;
        for (std::size_t from = 0; from < grid_.size(); ++from) {
            if (finite(from)) {
                continue;
            }
            auto to = from;
            while (to + 1 < grid_.size() && !finite(to + 1)) {
                ++to;
            }
            Cut cut{grid_[from].x, std::nullopt, std::nullopt};
            bool unbounded = false;
            double start = grid_[from].x;
            double end = grid_[to].x;
            if (from > 0) {
                start = edge(grid_[from - 1].x, grid_[from].x);
                const auto side = approach(start, -step_);
                cut.left = side.end;
                unbounded = side.unbounded;
            }
            if (to + 1 < grid_.size()) {
                end = edge(grid_[to + 1].x, grid_[to].x);
                const auto side = approach(end, step_);
                cut.right = side.end;
                unbounded = unbounded || side.unbounded;
            }
            // A single missing point, such as x = 1 in (x**2 - 1)/(x - 1),
            // leaves the curve whole wherever the grid falls.
            const bool hole = cut.left && cut.right && !unbounded && end - start < 1e-6 * step_ && !jumps(start);
            if (!hole) {
                cuts.push_back(cut);
            }
            from = to;
        }
        for (std::size_t k = 0; k < grid_.size(); ++k) {
            if (!finite(k)) {
                continue;
            }
            const auto before = k > 0 && finite(k - 1) ? k - 1 : k;
            const auto after = k + 1 < grid_.size() && finite(k + 1) ? k + 1 : k;
            const double y = grid_[k].y;
            const double low = std::min(grid_[before].y, grid_[after].y);
            const double high = std::max(grid_[before].y, grid_[after].y);
            const double least = 1e-6 * height_;
            if (y >= high && y - low > least) {
                consider(summit(grid_[before].x, grid_[after].x, 1), cuts);
            } else if (y <= low && high - y > least) {
                consider(summit(grid_[before].x, grid_[after].x, -1), cuts);
            }
            if (after != k && std::abs(grid_[after].y - y) > least) {
                if (const auto at = steepest(grid_[k].x, grid_[after].x)) {
                    consider(*at, cuts);
                }
            }
        }
        std::sort(cuts.begin(), cuts.end(), [](const Cut &a, const Cut &b) { return a.at < b.at; });
        return cuts;
    }

    // Distances are measured on the drawing, `width` by `height_`, so a
    // nearly vertical branch does not collect points no one can tell apart.
    void bend(const CurvePoint &from, const CurvePoint &to, int depth, std::vector<CurvePoint> &out) const
    {
        const double x = from.x + (to.x - from.x) / 2;
        const CurvePoint middle{x, f_(x)};
        const double across = (to.x - from.x) / (upper_ - lower_);
        const double up = (to.y - from.y) / height_;
        const double off = (middle.y - from.y - (to.y - from.y) / 2) / height_;
        if (depth > 0 && std::isfinite(middle.y)
            && std::abs(off) * across > 1e-3 * std::hypot(across, up)) {
            bend(from, middle, depth - 1, out);
            bend(middle, to, depth - 1, out);
            return;
        }
        out.push_back(to);
    }

    std::vector<CurvePoint> refined(const std::vector<CurvePoint> &points) const
    {
        std::vector<CurvePoint> out{points.front()};
        for (std::size_t k = 1; k < points.size(); ++k) {
            bend(points[k - 1], points[k], 5, out);
        }
        return out;
    }
};

template <class T>
using Compiled = std::function<T(T)>;

template <class T>
Compiled<T> lambert(bool is_lower)
{
    return [is_lower](T z) {
        return std::imag(z) == 0 ? T(lambert_value(std::real(z), is_lower)) : T(std::numeric_limits<double>::quiet_NaN());
    };
}

template <class T>
Compiled<T> elementary(SymEngine::TypeID type)
{
    switch (type) {
    case SymEngine::SYMENGINE_SIN:
        return [](T x) { return std::sin(x); };
    case SymEngine::SYMENGINE_COS:
        return [](T x) { return std::cos(x); };
    case SymEngine::SYMENGINE_TAN:
        return [](T x) { return std::tan(x); };
    case SymEngine::SYMENGINE_COT:
        return [](T x) { return 1.0 / std::tan(x); };
    case SymEngine::SYMENGINE_SEC:
        return [](T x) { return 1.0 / std::cos(x); };
    case SymEngine::SYMENGINE_CSC:
        return [](T x) { return 1.0 / std::sin(x); };
    case SymEngine::SYMENGINE_ASIN:
        return [](T x) { return std::asin(x); };
    case SymEngine::SYMENGINE_LAMBERTW:
        return lambert<T>(false);
    case SymEngine::SYMENGINE_ACOS:
        return [](T x) { return std::acos(x); };
    case SymEngine::SYMENGINE_ATAN:
        return [](T x) { return std::atan(x); };
    case SymEngine::SYMENGINE_SINH:
        return [](T x) { return std::sinh(x); };
    case SymEngine::SYMENGINE_COSH:
        return [](T x) { return std::cosh(x); };
    case SymEngine::SYMENGINE_TANH:
        return [](T x) { return std::tanh(x); };
    case SymEngine::SYMENGINE_LOG:
        return [](T x) { return std::log(x); };
    case SymEngine::SYMENGINE_ABS:
        return [](T x) { return T(std::abs(x)); };
    default:
        break;
    }
    if constexpr (std::is_same_v<T, double>) {
        if (type == SymEngine::SYMENGINE_FLOOR) {
            return [](T x) { return std::floor(x); };
        }
        if (type == SymEngine::SYMENGINE_CEILING) {
            return [](T x) { return std::ceil(x); };
        }
    }
    return nullptr;
}

template <class T>
Compiled<T> compile(const Expr &node, const Var &x)
{
    if (SymEngine::eq(*node, *x)) {
        return [](T at) { return at; };
    }
    if (SymEngine::is_a<SymEngine::Integer>(*node) || SymEngine::is_a<SymEngine::Rational>(*node)
        || SymEngine::is_a<SymEngine::RealDouble>(*node) || SymEngine::is_a<SymEngine::Constant>(*node)) {
        const T value = SymEngine::eval_double(*node);
        return [value](T) { return value; };
    }
    const bool is_power = SymEngine::is_a<SymEngine::Pow>(*node);
    const bool is_sum = SymEngine::is_a<SymEngine::Add>(*node);
    const auto function = is_lower_lambert(*node) ? lambert<T>(true) : elementary<T>(node->get_type_code());
    if (!is_power && !is_sum && !SymEngine::is_a<SymEngine::Mul>(*node) && !function) {
        return nullptr;
    }
    std::vector<Compiled<T>> parts;
    for (const auto &arg : node->get_args()) {
        parts.push_back(compile<T>(arg, x));
        if (!parts.back()) {
            return nullptr;
        }
    }
    if (function) {
        return [function, arg = parts[0]](T at) { return function(arg(at)); };
    }
    if (is_sum) {
        return [parts](T at) {
            T sum = 0;
            for (const auto &part : parts) {
                sum += part(at);
            }
            return sum;
        };
    }
    if (!is_power) {
        return [parts](T at) {
            T product = 1;
            for (const auto &part : parts) {
                product *= part(at);
            }
            return product;
        };
    }
    const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*node);
    if (SymEngine::eq(*power.get_base(), *SymEngine::E)) {
        return [exponent = parts[1]](T at) { return std::exp(exponent(at)); };
    }
    double sign = 0;
    const auto typed = typed_exponent(power.get_exp());
    if (SymEngine::is_a<SymEngine::Rational>(*typed)) {
        const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(*typed);
        if (fraction.get_den()->as_integer_class() % 2 != 0) {
            sign = fraction.get_num()->as_integer_class() % 2 != 0 ? -1 : 1;
        }
    }
    return [sign, base = parts[0], exponent = parts[1]](T at) {
        const T value = base(at);
        const T raised = exponent(at);
        return sign != 0 && std::imag(value) == 0 && std::real(value) < 0
            ? T(sign * std::pow(-std::real(value), std::real(raised)))
            : T(std::pow(value, raised));
    };
}

} // namespace

std::function<double(double)> compiled_function(
    const Expr &f,
    const Var &x,
    const std::function<double(double)> &exact
)
{
    const auto real = compile<double>(f, x);
    if (!real) {
        return exact;
    }
    return [exact, real, complex = compile<std::complex<double>>(f, x)](double point) {
        // A division by zero can still leave a finite value, as in
        // atan(1/floor(x)) from 0 to 1, so the flags are read too.
        constexpr int unusual = FE_DIVBYZERO | FE_INVALID | FE_OVERFLOW;
        std::feclearexcept(unusual);
        const double value = real(point);
        if (std::fetestexcept(unusual) == 0 && std::isfinite(value)) {
            return value;
        }
        if (complex) {
            const auto result = complex(point);
            if (std::isfinite(result.real()) && std::isfinite(result.imag())
                && std::abs(result.imag()) > 1e-6 * std::max(1.0, std::abs(result.real()))) {
                return std::numeric_limits<double>::quiet_NaN();
            }
        }
        return exact(point);
    };
}

std::vector<std::vector<CurvePoint>> sample_curve(
    const std::function<double(double)> &f,
    double lower,
    double upper,
    int count
)
{
    return Sampler(f, lower, upper, count).stretches();
}

} // namespace mathsdk
