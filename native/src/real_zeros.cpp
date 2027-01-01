#include "interval.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/real_double.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

double number(const Expr &value)
{
    return SymEngine::eval_double(*value);
}

bool is_rational(const Expr &value)
{
    return SymEngine::is_a<SymEngine::Integer>(*value) || SymEngine::is_a<SymEngine::Rational>(*value);
}

bool has_even_index(const Expr &exponent)
{
    return SymEngine::is_a<SymEngine::Rational>(*exponent)
        && SymEngine::down_cast<const SymEngine::Rational &>(*exponent).get_den()->as_integer_class() % 2 == 0;
}

[[noreturn]] void cannot_prove()
{
    throw SymEngine::NotImplementedError(
        "the equation may have more solutions than can be listed: math_sdk_solve_numeric finds the ones between two "
        "bounds, and math_sdk_solve_trigonometric the ones that repeat"
    );
}

// With tan(x) as sin(x)/cos(x) and cosh(x) as exponentials, whose poles are
// zeros of a denominator.
Expr in_basic_functions(Expr expr)
{
    for (;;) {
        SymEngine::map_basic_basic rewritten;
        for (const auto &each : SymEngine::atoms<SymEngine::TrigFunction, SymEngine::HyperbolicFunction>(*expr)) {
            if (SymEngine::is_a<SymEngine::Sin>(*each) || SymEngine::is_a<SymEngine::Cos>(*each)
                || !SymEngine::is_a_sub<SymEngine::OneArgFunction>(*each)) {
                continue;
            }
            const auto &function = SymEngine::down_cast<const SymEngine::OneArgFunction &>(*each);
            const auto sine = SymEngine::sin(function.get_arg());
            const auto cosine = SymEngine::cos(function.get_arg());
            if (is_hyperbolic(function)) {
                rewritten[each] = in_exponentials(function);
            } else if (SymEngine::is_a<SymEngine::Tan>(function)) {
                rewritten[each] = SymEngine::div(sine, cosine);
            } else if (SymEngine::is_a<SymEngine::Cot>(function)) {
                rewritten[each] = SymEngine::div(cosine, sine);
            } else if (SymEngine::is_a<SymEngine::Sec>(function)) {
                rewritten[each] = SymEngine::div(SymEngine::one, cosine);
            } else if (SymEngine::is_a<SymEngine::Csc>(function)) {
                rewritten[each] = SymEngine::div(SymEngine::one, sine);
            }
        }
        if (rewritten.empty()) {
            return expr;
        }
        expr = SymEngine::subs(expr, rewritten);
    }
}

bool is_supported(const Expr &expr, const Var &x)
{
    if (!SymEngine::has_symbol(*expr, *x)) {
        try {
            return SymEngine::free_symbols(*expr).empty() && std::isfinite(interval_of(expr).lower);
        } catch (const SymEngine::SymEngineException &) {
            return false;
        }
    }
    const auto args = expr->get_args();
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const bool allowed = SymEngine::has_symbol(*args.back(), *x)
            ? !SymEngine::has_symbol(*args.front(), *x) && is_supported(args.front(), x) && number(args.front()) > 0
            : is_rational(args.back());
        if (!allowed) {
            return false;
        }
    } else if (!SymEngine::is_a<SymEngine::Add>(*expr) && !SymEngine::is_a<SymEngine::Mul>(*expr)
               && !SymEngine::is_a<SymEngine::Log>(*expr) && !SymEngine::is_a<SymEngine::Abs>(*expr)
               && !SymEngine::is_a<SymEngine::Sin>(*expr) && !SymEngine::is_a<SymEngine::Cos>(*expr)
               && !SymEngine::is_a<SymEngine::ASin>(*expr) && !SymEngine::is_a<SymEngine::ACos>(*expr)
               && !SymEngine::is_a<SymEngine::ATan>(*expr)) {
        return SymEngine::eq(*expr, *x);
    }
    return std::all_of(args.begin(), args.end(), [&](const auto &arg) { return is_supported(arg, x); });
}

// What happens next to a zero of something in the expression. On either side of
// it the expression has derivatives; at it, only when it is `smooth`, and at a
// `pole` it has no value.
enum class Kind { smooth, branch, pole };

using Bases = std::map<Expr, Kind, SymEngine::RCPBasicKeyLess>;

void collect_bases(const Expr &expr, const Var &x, Bases &bases, TypedDomain &domain)
{
    if (!SymEngine::has_symbol(*expr, *x)) {
        return;
    }
    const auto args = expr->get_args();
    const auto add = [&](const Expr &base, Kind kind) {
        auto &found = bases.emplace(base, kind).first->second;
        found = std::max(found, kind);
    };
    if (SymEngine::is_a<SymEngine::Pow>(*expr) && !SymEngine::has_symbol(*args.back(), *x)) {
        const auto sign = rough_value(args.back());
        const bool is_negative = sign && *sign < 0;
        if (!SymEngine::is_a_Number(*args.back())) {
            // x**pi
            (is_negative ? domain.logarithms : domain.radicands).push_back(args.front());
        } else if (is_negative) {
            domain.denominators.push_back(args.front());
        }
        if (has_even_index(args.back())) {
            domain.radicands.push_back(args.front());
        }
        if (is_negative || SymEngine::is_a<SymEngine::Rational>(*args.back())) {
            add(args.front(), is_negative ? Kind::pole : Kind::branch);
        }
    } else if (SymEngine::is_a<SymEngine::Log>(*expr)) {
        domain.logarithms.push_back(args.front());
        add(args.front(), Kind::pole);
    } else if (SymEngine::is_a<SymEngine::Abs>(*expr)) {
        add(args.front(), Kind::smooth);
    } else if (SymEngine::is_a<SymEngine::ASin>(*expr) || SymEngine::is_a<SymEngine::ACos>(*expr)) {
        const auto inside = SymEngine::expand(
            SymEngine::sub(SymEngine::one, SymEngine::pow(args.front(), SymEngine::integer(2)))
        );
        domain.radicands.push_back(inside);
        add(inside, Kind::branch);
    }
    for (const auto &arg : args) {
        collect_bases(arg, x, bases, domain);
    }
}

struct Cut
{
    RealPoint at;
    Kind kind = Kind::smooth;
    double value = 0;
};

Cut cut_at(const RealPoint &at, Kind kind = Kind::smooth)
{
    return {at, kind, number(at.value)};
}

// The expressions of f and its derivatives, each one computed once for all the
// x of an interval.
class Program
{
public:
    // Between two breakpoints no base changes sign, so its sign at `middle` is
    // the one it has all along.
    Program(const Var &x, const Expr &middle)
        : x_(x)
        , middle_(middle)
    {
    }

    std::size_t add(const Expr &expr)
    {
        const auto known = index_.find(expr);
        if (known != index_.end()) {
            return known->second;
        }
        Node node{Operation::constant, {}, point(0), 0, 0};
        if (!SymEngine::has_symbol(*expr, *x_)) {
            node.value = interval_of(expr);
        } else if (SymEngine::eq(*expr, *x_)) {
            node.operation = Operation::variable;
        } else {
            const auto args = expr->get_args();
            if (SymEngine::is_a<SymEngine::Pow>(*expr) && !SymEngine::has_symbol(*args.back(), *x_)) {
                node.args = {add(args.front())};
                node.exponent = number(args.back());
                const bool is_whole = SymEngine::is_a<SymEngine::Integer>(*args.back());
                node.operation = is_whole ? Operation::whole_power : Operation::real_power;
                node.sign = !is_whole || node.exponent < 0 ? sign_near(args.front(), x_, {middle_}).value_or(0) : 0;
            } else if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
                node.args = {add(SymEngine::mul(args.back(), SymEngine::log(args.front())))};
                node.operation = Operation::exponential;
            } else {
                for (const auto &arg : args) {
                    node.args.push_back(add(arg));
                }
                node.operation = operation_of(*expr);
                node.sign = node.operation == Operation::logarithm ? 1 : 0;
            }
        }
        constexpr std::size_t most = 4000;
        if (nodes_.size() >= most) {
            cannot_prove();
        }
        nodes_.push_back(node);
        index_[expr] = nodes_.size() - 1;
        return nodes_.size() - 1;
    }

    void start(const Interval &x)
    {
        x_values_ = x;
        values_.clear();
    }

    Interval value(std::size_t index)
    {
        for (auto i = values_.size(); i <= index; ++i) {
            values_.push_back(compute(nodes_[i]));
        }
        return values_[index];
    }

private:
    enum class Operation {
        constant, variable, sum, product, whole_power, real_power,
        exponential, logarithm, sine, cosine, arctangent, arcsine, arccosine
    };

    struct Node
    {
        Operation operation;
        std::vector<std::size_t> args;
        Interval value;
        double exponent;
        int sign;
    };

    static Operation operation_of(const SymEngine::Basic &expr)
    {
        switch (expr.get_type_code()) {
        case SymEngine::SYMENGINE_ADD:
            return Operation::sum;
        case SymEngine::SYMENGINE_MUL:
            return Operation::product;
        case SymEngine::SYMENGINE_LOG:
            return Operation::logarithm;
        case SymEngine::SYMENGINE_SIN:
            return Operation::sine;
        case SymEngine::SYMENGINE_COS:
            return Operation::cosine;
        case SymEngine::SYMENGINE_ATAN:
            return Operation::arctangent;
        case SymEngine::SYMENGINE_ASIN:
            return Operation::arcsine;
        case SymEngine::SYMENGINE_ACOS:
            return Operation::arccosine;
        default:
            throw SymEngine::NotImplementedError(expr.__str__() + " is not supported in this equation");
        }
    }

    Interval compute(const Node &node) const
    {
        constexpr double infinity = std::numeric_limits<double>::infinity();
        const auto arg = [&] {
            const auto value = values_[node.args.front()];
            return node.sign == 0 ? value
                : node.sign > 0   ? intersection(value, {0, infinity})
                                  : intersection(value, {-infinity, 0});
        };
        switch (node.operation) {
        case Operation::constant:
            return node.value;
        case Operation::variable:
            return x_values_;
        case Operation::sum: {
            auto sum = point(0);
            for (const auto each : node.args) {
                sum = sum + values_[each];
            }
            return sum;
        }
        case Operation::product: {
            auto product = point(1);
            for (const auto each : node.args) {
                product = product * values_[each];
            }
            return product;
        }
        case Operation::whole_power:
            return whole_power(arg(), static_cast<long>(node.exponent));
        case Operation::real_power:
            return real_power(arg(), node.exponent);
        case Operation::exponential:
            return exponential(arg());
        case Operation::logarithm:
            return natural_logarithm(arg());
        case Operation::sine:
            return sine(arg());
        case Operation::cosine:
            return cosine(arg());
        case Operation::arctangent:
            return arctangent(arg());
        case Operation::arcsine:
            return arcsine(arg());
        case Operation::arccosine:
            return arccosine(arg());
        }
        return {-infinity, infinity};
    }

    Var x_;
    Expr middle_;
    Interval x_values_{0, 0};
    std::vector<Node> nodes_;
    std::vector<Interval> values_;
    std::map<Expr, std::size_t, SymEngine::RCPBasicKeyLess> index_;
};

// The zeros between two breakpoints. An interval is settled when f is not 0 in
// it, or when a derivative is not: the one before it is then 0 at most once, and
// the zeros of each derivative are the turning points of the one before.
class Stretch
{
public:
    Stretch(const Expr &f, const Var &x, const Expr &middle, int &budget)
        : x_(x)
        , program_(x, middle)
        , budget_(budget)
    {
        derivatives_.push_back(f);
        indices_.push_back(program_.add(f));
    }

    void search(const Cut &a, const Cut &b, std::vector<RealPoint> &zeros)
    {
        constexpr std::size_t highest_order = 8;
        if (--budget_ < 0) {
            cannot_prove();
        }
        program_.start({around(a).lower, around(b).upper});
        if (!program_.value(indices_.front()).has_zero()) {
            return;
        }
        for (std::size_t order = 1; order <= highest_order; ++order) {
            if (order == derivatives_.size()) {
                derivatives_.push_back(SymEngine::diff(derivatives_.back(), x_));
                indices_.push_back(program_.add(derivatives_.back()));
            }
            if (program_.value(indices_[order]).has_zero()) {
                continue;
            }
            if (const auto found = zeros_of_derivative(0, order, a, b)) {
                zeros.insert(zeros.end(), found->begin(), found->end());
                return;
            }
            break;
        }
        if ((a.kind != Kind::smooth && is_nonzero_next_to(a, b, 1))
            || (b.kind != Kind::smooth && is_nonzero_next_to(b, a, -1))) {
            return;
        }
        const double width = b.value - a.value;
        if (width <= 1e-11 * (1 + std::abs(a.value))) {
            cannot_prove();
        }
        const auto middle = cut_at({typed_fraction(a.value + 0.4871 * width)});
        if (sign_at(0, middle) == 0) {
            zeros.push_back(middle.at);
        }
        search(a, middle, zeros);
        search(middle, b, zeros);
    }

private:
    static Interval around(const Cut &cut)
    {
        const double error = cut.value == 0 && !cut.at.rounded ? 0 : std::abs(cut.value) * 1e-15 + 1e-300;
        return {cut.value - error, cut.value + error};
    }

    // The sign of a derivative, in doubles when they are enough. Nothing at a
    // cut where it may have no value.
    std::optional<int> sign_at(std::size_t order, const Cut &cut)
    {
        if (cut.kind == Kind::pole || (cut.kind == Kind::branch && order > 0)) {
            return std::nullopt;
        }
        program_.start(around(cut));
        const auto value = program_.value(indices_[order]);
        return !value.has_zero() ? (value.lower > 0 ? 1 : -1)
                                 : sign_near(derivatives_[order], x_, cut.at, cut.kind == Kind::branch);
    }

    // The zeros of the derivative of this order between a and b, where the one
    // of order `monotone` has none.
    std::optional<std::vector<RealPoint>> zeros_of_derivative(
        std::size_t order,
        std::size_t monotone,
        const Cut &a,
        const Cut &b
    )
    {
        std::vector<RealPoint> zeros;
        if (order == monotone) {
            return zeros;
        }
        const auto turning = zeros_of_derivative(order + 1, monotone, a, b);
        const auto first = sign_at(order, a);
        const auto last = sign_at(order, b);
        if (!turning || !first || !last) {
            return std::nullopt;
        }
        auto points = *turning;
        points.push_back(b.at);
        auto from = a.at;
        int before = *first;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto &to = points[i];
            const bool is_end = i + 1 == points.size();
            const auto after = is_end ? last : sign_at(order, cut_at(to));
            if (!after) {
                return std::nullopt;
            }
            if (before * *after < 0) {
                budget_ -= 20;
                const auto zero = precise_zero(
                    derivatives_[order], derivatives_[order + 1], x_, from.value, to.value, before < 0
                );
                auto exact = exact_form(zero);
                if (!exact.is_null() && hides_small_term(derivatives_[order], x_, exact)) {
                    exact = Expr();
                }
                zeros.push_back(exact.is_null() ? RealPoint{zero, true} : RealPoint{exact});
            } else if (*after == 0 && !is_end) {
                zeros.push_back(to);
            }
            from = to;
            before = *after;
        }
        return zeros;
    }

    // Next to 0, sqrt(x)*sin(x) - x**2 has no derivative to count its zeros
    // with, but it is larger than half of x**(3/2).
    bool is_nonzero_next_to(const Cut &end, const Cut &other, int side) const
    {
        const double width = std::abs(other.value - end.value);
        if (end.at.rounded || width > 1.0 / 3) {
            return false;
        }
        static const auto y = SymEngine::symbol("__mathsdk_y");
        const auto near = SymEngine::add(end.at.value, SymEngine::div(SymEngine::integer(side), y));
        return has_no_zero_beyond(
            SymEngine::subs(derivatives_.front(), {{x_, near}}), y, (1 - 1e-9) / (width + 1e-15 * std::abs(end.value))
        );
    }

    Var x_;
    std::vector<Expr> derivatives_;
    std::vector<std::size_t> indices_;
    Program program_;
    int &budget_;
};

std::vector<RealPoint> zeros_of_polynomial(const Expr &poly, const Var &x)
{
    std::vector<RealPoint> zeros;
    std::vector<Expr> precise;
    for (const auto &root : readable_roots(poly, x)) {
        if (!SymEngine::is_a<SymEngine::RealDouble>(*root)) {
            zeros.push_back({root});
            continue;
        }
        if (precise.empty()) {
            precise = precise_roots(poly, x);
        }
        zeros.push_back({
            *std::min_element(precise.begin(), precise.end(), [&](const auto &a, const auto &b) {
                return std::abs(number(a) - number(root)) < std::abs(number(b) - number(root));
            }),
            true,
        });
    }
    return zeros;
}

class Finder
{
public:
    Finder(const Var &x, int budget)
        : x_(x)
        , budget_(budget)
    {
    }

    std::vector<Cut> breakpoints(const Expr &f, double lower, double upper, TypedDomain &domain)
    {
        Bases bases;
        collect_bases(f, x_, bases, domain);
        std::vector<Cut> cuts;
        for (const auto &[base, kind] : bases) {
            for (const auto &zero : between(base, lower, upper).zeros) {
                cuts.push_back(cut_at(zero, kind));
            }
        }
        std::sort(cuts.begin(), cuts.end(), [](const auto &a, const auto &b) { return a.value < b.value; });
        std::vector<Cut> distinct;
        for (const auto &cut : cuts) {
            if (distinct.empty() || cut.value - distinct.back().value > 1e-10 * (1 + std::abs(cut.value))) {
                distinct.push_back(cut);
                continue;
            }
            auto &same = distinct.back();
            const auto distance = SymEngine::sub(cut.at.value, same.at.value);
            if (!is_zero_to_100_digits(distance)) {
                cannot_prove();
            }
            same = {same.at.rounded ? cut.at : same.at, std::max(same.kind, cut.kind), same.value};
        }
        return distinct;
    }

    // The zeros of f from lower to upper.
    RealZeros between(const Expr &f, double lower, double upper)
    {
        RealZeros found;
        const auto inside = [&](const RealPoint &zero) {
            const double value = number(zero.value);
            return value >= lower && value <= upper;
        };
        if (!SymEngine::has_symbol(*f, *x_)) {
            if (is_zero_to_100_digits(f)) {
                throw SymEngine::NotImplementedError(fills_an_interval);
            }
            return found;
        }
        if (const auto poly = without_hidden_zeros(SymEngine::expand(f), x_); SymEngine::is_polynomial(*poly, {x_})) {
            const auto zeros = zeros_of_polynomial(poly, x_);
            if (zeros.empty() && sign_near(f, x_, {SymEngine::rational(1, 3)}) == 0) {
                throw SymEngine::NotImplementedError(fills_an_interval);
            }
            std::copy_if(zeros.begin(), zeros.end(), std::back_inserter(found.zeros), inside);
            return found;
        }
        TypedDomain domain;
        auto cuts = breakpoints(f, lower, upper, domain);
        for (const auto &cut : cuts) {
            found.breakpoints.push_back(cut.at);
        }
        for (const double end : {lower, upper}) {
            const bool exists = std::any_of(cuts.begin(), cuts.end(), [&](const auto &cut) {
                return std::abs(cut.value - end) <= 1e-10 * (1 + std::abs(end));
            });
            if (!exists) {
                cuts.insert(end == lower ? cuts.begin() : cuts.end(), cut_at({typed_fraction(end)}));
            }
        }
        for (const auto &cut : cuts) {
            if (is_defined_at(domain, x_, cut.at.value, cut.at.rounded)
                && sign_near(f, x_, cut.at, cut.kind != Kind::smooth) == 0) {
                found.zeros.push_back(cut.at);
            }
        }
        for (std::size_t i = 1; i < cuts.size(); ++i) {
            const auto &a = cuts[i - 1];
            const auto &b = cuts[i];
            const auto part = [&](double fraction) { return typed_fraction(a.value + fraction * (b.value - a.value)); };
            const auto middle = part(0.4871);
            if (!is_defined_at(domain, x_, middle)) {
                continue;
            }
            found.lower = found.lower.is_null() ? a.at.value : found.lower;
            found.upper = b.at.value;
            const auto here = without_signs(f, x_, middle);
            const auto is_zero_in = [&](const Expr &place) { return sign_near(here, x_, {place}) == 0; };
            const bool is_constant = !SymEngine::has_symbol(*SymEngine::expand(here), *x_);
            if (is_zero_in(middle) && (is_constant || (is_zero_in(part(0.3719)) && is_zero_in(part(0.6143))))) {
                throw SymEngine::NotImplementedError(fills_an_interval);
            }
            if (is_constant) {
                continue;
            }
            Stretch(here, x_, middle, budget_).search(a, b, found.zeros);
        }
        std::sort(found.zeros.begin(), found.zeros.end(), [](const auto &a, const auto &b) {
            return number(a.value) < number(b.value);
        });
        return found;
    }

    // From what number on f is not 0 any more, to the right or to the left.
    double last_place(const Expr &f, int side) const
    {
        static const auto y = SymEngine::symbol("__mathsdk_y");
        const auto toward = SymEngine::subs(f, {{x_, side > 0 ? Expr(y) : SymEngine::neg(y)}});
        for (double size = 1; size <= 1e12; size *= 10) {
            for (const double step : {1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0}) {
                if (step * size >= 3 && has_no_zero_beyond(toward, y, step * size)) {
                    return side * step * size;
                }
            }
        }
        cannot_prove();
    }

private:
    Var x_;
    int budget_;
};

} // namespace

Expr without_signs(Expr f, const Var &x, const Expr &middle)
{
    for (;;) {
        SymEngine::map_basic_basic rewritten;
        Bases bases;
        for (const auto &each : SymEngine::atoms<SymEngine::Abs, SymEngine::Pow>(*f)) {
            const auto args = each->get_args();
            const bool is_absolute = SymEngine::is_a<SymEngine::Abs>(*each);
            if (!is_root_of(each, x) || (!is_absolute && has_even_index(args.back()))) {
                continue;
            }
            const bool is_negative = sign_near(args.front(), x, {middle}).value_or(1) < 0;
            const auto positive = is_negative ? SymEngine::expand(SymEngine::neg(args.front())) : args.front();
            if (is_absolute) {
                rewritten[each] = positive;
            } else if (is_negative) {
                const auto &index = SymEngine::down_cast<const SymEngine::Rational &>(*args.back());
                const auto root = SymEngine::pow(positive, args.back());
                rewritten[each] = index.get_num()->as_integer_class() % 2 != 0 ? SymEngine::neg(root) : root;
            }
        }
        if (rewritten.empty()) {
            return f;
        }
        // One at a time, because one may be inside another. subs() would also
        // write x**3 with the root of x that is replaced.
        f = SymEngine::xreplace(f, {*rewritten.begin()});
    }
}

TypedDomain domain_of(const Expr &expr)
{
    TypedDomain domain;
    Bases bases;
    for (const auto &symbol : SymEngine::free_symbols(*expr)) {
        collect_bases(expr, SymEngine::rcp_static_cast<const SymEngine::Symbol>(symbol), bases, domain);
    }
    return domain;
}

namespace
{

bool has_rational_coefficients(const Expr &poly, const Var &x)
{
    const auto coefficients = coefficients_of(poly, x);
    return std::all_of(coefficients.begin(), coefficients.end(), [](const auto &each) {
        return SymEngine::is_a<SymEngine::Integer>(*each) || SymEngine::is_a<SymEngine::Rational>(*each);
    });
}

// The zeros of p + q*sqrt(r), with polynomials, are among the ones of
// p**2 - q**2*r. An absolute value is tried with both signs. Nothing for any
// other function.
std::optional<RealZeros> zeros_by_squaring(const Expr &f, const Var &x)
{
    static const auto root = SymEngine::symbol("__mathsdk_root");
    constexpr std::size_t max_absolutes = 3;
    Expr inside;
    SymEngine::map_basic_basic hidden;
    std::vector<Expr> absolutes;
    for (const auto &each : SymEngine::atoms<SymEngine::Abs, SymEngine::Pow>(*f)) {
        if (!is_root_of(each, x)) {
            continue;
        }
        const auto args = each->get_args();
        if (!SymEngine::is_polynomial(*args.front(), {x}) || !has_rational_coefficients(args.front(), x)) {
            return std::nullopt;
        }
        if (SymEngine::is_a<SymEngine::Abs>(*each)) {
            absolutes.push_back(each);
            continue;
        }
        const auto twice = SymEngine::mul(SymEngine::integer(2), args.back());
        const bool is_other = !inside.is_null() && !SymEngine::eq(*inside, *args.front());
        if (is_other || !SymEngine::is_a<SymEngine::Integer>(*twice)) {
            return std::nullopt;
        }
        inside = args.front();
        hidden[each] = SymEngine::pow(root, twice);
    }
    if (absolutes.size() > max_absolutes) {
        return std::nullopt;
    }

    RealZeros found;
    std::vector<RealPoint> candidates;
    for (std::size_t signs = 0; signs < (std::size_t{1} << absolutes.size()); ++signs) {
        auto replaced = hidden;
        for (std::size_t i = 0; i < absolutes.size(); ++i) {
            const auto positive = absolutes[i]->get_args().front();
            replaced[absolutes[i]] = (signs >> i & 1) != 0 ? SymEngine::neg(positive) : positive;
        }
        const auto in_root = SymEngine::expand(SymEngine::xreplace(f, replaced));
        if (!SymEngine::is_polynomial(*in_root, {x, root})) {
            return std::nullopt;
        }
        Expr plain = SymEngine::zero;
        Expr with_root = SymEngine::zero;
        const auto by_root = coefficients_of(in_root, root);
        for (std::size_t power = 0; power < by_root.size(); ++power) {
            auto &sum = power % 2 == 0 ? plain : with_root;
            const auto times = power < 2 ? Expr(SymEngine::one) : SymEngine::pow(inside, SymEngine::integer(static_cast<long>(power / 2)));
            sum = SymEngine::add(sum, SymEngine::mul(by_root[power], times));
        }
        const auto squared = SymEngine::expand(SymEngine::sub(
            SymEngine::mul(plain, plain),
            inside.is_null() ? Expr(SymEngine::zero) : SymEngine::mul({with_root, with_root, inside})
        ));
        if (!SymEngine::has_symbol(*squared, *x)) {
            if (SymEngine::eq(*squared, *SymEngine::zero)) {
                return std::nullopt;
            }
            continue;
        }
        if (!has_rational_coefficients(squared, x)) {
            return std::nullopt;
        }
        const auto zeros = zeros_of_polynomial(squared, x);
        candidates.insert(candidates.end(), zeros.begin(), zeros.end());
    }
    if (!inside.is_null()) {
        absolutes.push_back(SymEngine::abs(inside));
    }
    for (const auto &each : absolutes) {
        const auto zeros = zeros_of_polynomial(each->get_args().front(), x);
        found.breakpoints.insert(found.breakpoints.end(), zeros.begin(), zeros.end());
    }
    const auto domain = domain_of(f);
    for (const auto &each : candidates) {
        if (is_defined_at(domain, x, each.value, each.rounded) && sign_near(f, x, each, true) == 0) {
            found.zeros.push_back(each);
        }
    }
    return found;
}

} // namespace

RealZeros zeros_and_breakpoints(const Expr &f, const Var &x)
{
    constexpr int short_budget = 400;
    const auto quick = zeros_by_squaring(f, x);
    return quick ? *quick : real_zeros(f, x, short_budget);
}

bool is_known_to_real_zeros(const Expr &f, const Var &x)
{
    return is_supported(in_basic_functions(f), x);
}

RealZeros real_zeros(const Expr &f, const Var &x, int budget)
{
    const auto basic = in_basic_functions(f);
    if (!is_supported(basic, x)) {
        throw SymEngine::NotImplementedError("the equation has a function or a power that is not supported");
    }
    Finder finder(x, budget);
    constexpr double infinity = std::numeric_limits<double>::infinity();
    if (SymEngine::is_polynomial(*without_hidden_zeros(SymEngine::expand(basic), x), {x})) {
        return finder.between(basic, -infinity, infinity);
    }
    const double lower = finder.last_place(basic, -1);
    return finder.between(basic, lower, finder.last_place(basic, 1));
}

} // namespace mathsdk
