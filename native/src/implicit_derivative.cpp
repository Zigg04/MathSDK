#include "steps.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <tuple>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/lambda_double.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{

namespace
{

using SymEngine::down_cast;
using SymEngine::eq;
using SymEngine::is_a;

constexpr std::size_t max_length = 2000;

bool is_zero(const Expr &value)
{
    return equivalent(value, SymEngine::zero);
}


std::vector<Expr> terms_of(const Expr &expr)
{
    return is_a<SymEngine::Add>(*expr) ? printed_terms(expr) : std::vector<Expr>{expr};
}

SymEngine::integer_class content_of(const std::vector<Expr> &terms)
{
    SymEngine::integer_class content(0);
    for (const auto &term : terms) {
        const auto coefficient = is_a<SymEngine::Mul>(*term) ? Expr(down_cast<const SymEngine::Mul &>(*term).get_coef())
            : SymEngine::is_a_Number(*term) ? term : Expr(SymEngine::one);
        if (!is_a<SymEngine::Integer>(*coefficient)) {
            return SymEngine::integer_class(1);
        }
        SymEngine::mp_gcd(content, content, down_cast<const SymEngine::Integer &>(*coefficient).as_integer_class());
    }
    return content;
}

// 2 for x in 3*x**2*y, and nothing when it is not a whole number.
std::optional<long long> power_in(const Expr &term, const Expr &letter)
{
    long long power = 0;
    for (const auto &factor : is_a<SymEngine::Mul>(*term) ? term->get_args() : SymEngine::vec_basic{term}) {
        if (eq(*factor, *letter)) {
            power = 1;
        } else if (is_a<SymEngine::Pow>(*factor) && eq(*down_cast<const SymEngine::Pow &>(*factor).get_base(), *letter)
                   && !small_integer(down_cast<const SymEngine::Pow &>(*factor).get_exp(), power)) {
            return std::nullopt;
        }
    }
    return power;
}

// With -(3*u - 1) as 1 - 3*u.
Expr shortest(const Expr &expr)
{
    const auto expanded = SymEngine::expand(expr);
    if (str(expanded).size() < str(expr).size()) {
        return expanded;
    }
    const auto args = expr->get_args();
    return is_a<SymEngine::Mul>(*expr) && args.size() == 2 ? distributed(args.front(), args.back()) : expr;
}

// x**y, which as_numer_denom would turn into x**(-y).
bool has_variable_power(const Expr &expr)
{
    const auto powers = SymEngine::atoms<SymEngine::Pow>(*expr);
    return std::any_of(powers.begin(), powers.end(), [](const Expr &each) {
        const auto &power = down_cast<const SymEngine::Pow &>(*each);
        return !eq(*power.get_base(), *SymEngine::E) && !SymEngine::free_symbols(*power.get_exp()).empty();
    });
}

// Written as in class: (2*y - x**2)/(y**2 - 2*x), where SymEngine changes the signs
// of both parts, and 1/cos(y), where it has cos(y)**(-1).
struct Fraction
{
    Expr top;
    Expr bottom;

    Expr value() const
    {
        return SymEngine::div(top, bottom);
    }

    std::string text() const
    {
        if (eq(*bottom, *SymEngine::one) || SymEngine::is_a_Number(*value())) {
            return str(value());
        }
        const bool is_sum = is_a<SymEngine::Add>(*top);
        const auto terms = terms_of(top);
        const bool is_negative = is_sum && std::all_of(terms.begin(), terms.end(), [](const Expr &term) {
            return SymEngine::could_extract_minus(*term);
        });
        const auto over = is_negative ? "-(" + str(SymEngine::expand(SymEngine::neg(top))) + ")"
            : is_sum ? "(" + str(top) + ")" : str(top);
        const bool is_one_piece = !is_a<SymEngine::Add>(*bottom) && !is_a<SymEngine::Mul>(*bottom);
        return over + "/" + (is_one_piece ? str(bottom) : "(" + str(bottom) + ")");
    }
};

Fraction parts_of(const Expr &value)
{
    Fraction parts;
    SymEngine::as_numer_denom(value, SymEngine::outArg(parts.top), SymEngine::outArg(parts.bottom));
    return parts;
}

// Without the numbers and the powers of a letter that both parts have.
Fraction reduced_fraction(const Expr &value)
{
    auto [top, bottom] = parts_of(in_school_form(value));
    top = SymEngine::expand(top);
    bottom = SymEngine::expand(bottom);
    if (eq(*top, *SymEngine::zero)) {
        return {top, SymEngine::one};
    }
    auto terms = terms_of(top);
    const auto below = terms_of(bottom);
    terms.insert(terms.end(), below.begin(), below.end());
    Expr common = SymEngine::integer(content_of(terms));
    for (const auto &letter : SymEngine::free_symbols(*SymEngine::mul(top, bottom))) {
        std::optional<long long> lowest;
        for (const auto &term : terms) {
            const auto power = power_in(term, letter);
            lowest = power ? std::min(lowest.value_or(*power), *power) : 0;
            if (*lowest <= 0) {
                break;
            }
        }
        if (lowest.value_or(0) > 0) {
            common = SymEngine::mul(common, SymEngine::pow(letter, SymEngine::integer(static_cast<long>(*lowest))));
        }
    }
    if (is_a<SymEngine::Add>(*bottom) ? starts_negative(bottom) : SymEngine::could_extract_minus(*bottom)) {
        common = SymEngine::neg(common);
    }
    return {SymEngine::expand(SymEngine::div(top, common)), SymEngine::expand(SymEngine::div(bottom, common))};
}

// a = factor*b, or null.
Expr factor_between(const Expr &a, const Expr &b)
{
    const auto first = terms_of(a).front();
    for (const auto &term : terms_of(b)) {
        const auto factor = SymEngine::div(first, term);
        if (is_zero(SymEngine::expand(SymEngine::sub(a, SymEngine::mul(factor, b))))) {
            return factor;
        }
    }
    return Expr();
}

// 3*(x + y)**2 is not longer expanded in the result, and neither is a power of `base`.
Fraction simplest(const Expr &value, const Expr &base = SymEngine::one)
{
    auto best = reduced_fraction(value);
    if (is_a<SymEngine::Add>(*base) && is_a<SymEngine::Add>(*best.bottom)) {
        for (int power = 3; power > 1; --power) {
            const auto raised = SymEngine::pow(base, SymEngine::integer(power));
            const auto factor = factor_between(best.bottom, SymEngine::expand(raised));
            if (!factor.is_null() && SymEngine::is_a_Number(*factor)) {
                best.bottom = SymEngine::mul(factor, raised);
                break;
            }
        }
    }
    const auto plain = parts_of(in_school_form(value));
    const Fraction folded{shortest(plain.top), shortest(plain.bottom)};
    return folded.text().size() < best.text().size() ? folded : best;
}

// The equation and its derivatives at a point, with a number for each letter.
class CurveSearch
{
public:
    CurveSearch(
        const Expr &f,
        const Expr &by_x,
        const Expr &by_y,
        const TypedDomain &domain,
        const Var &x,
        const Var &y,
        const std::vector<Expr> &values
    )
    {
        inputs_ = {x, y};
        for (const auto &letter : SymEngine::free_symbols(*f)) {
            if (!eq(*letter, *x) && !eq(*letter, *y)) {
                inputs_.push_back(letter);
            }
        }
        SymEngine::vec_basic outputs{f, by_x, by_y};
        outputs.insert(outputs.end(), values.begin(), values.end());
        first_condition_ = outputs.size();
        for (const auto *each : {&domain.radicands, &domain.logarithms}) {
            outputs.insert(outputs.end(), each->begin(), each->end());
        }
        first_nonzero_ = outputs.size();
        for (const auto *each : {&domain.denominators, &domain.poles, &domain.others}) {
            outputs.insert(outputs.end(), each->begin(), each->end());
        }
        out_.resize(outputs.size());
        evaluate_.init(inputs_, outputs, true);
    }

    // The values at a point where the curve crosses from f < 0 to f > 0 and is not
    // vertical. x**2 + y**2 = -1 has no point, and x**2 + y**2 = 0 only one, where
    // f does not cross.
    std::optional<std::vector<double>> values_on_curve()
    {
        const std::array<double, 8> starts{1.37, 0.43, 2.71, -1.19, 5.83, -3.37, 0.11, 14.3};
        for (const int signs : {0, 1, 2, 3}) {
            for (const auto x : starts) {
                for (const auto y : starts) {
                    std::vector<double> at{x, y * 1.13};
                    for (std::size_t i = 2; i < inputs_.size(); ++i) {
                        const double size = 1.61 + 0.83 * static_cast<double>(i - 2);
                        at.push_back((signs >> ((i - 2) % 2)) & 1 ? -size : size);
                    }
                    if (reaches_curve(at)) {
                        return std::vector<double>(out_.begin() + 3, out_.begin() + first_condition_);
                    }
                }
            }
            if (inputs_.size() == 2) {
                break;
            }
        }
        return std::nullopt;
    }

private:
    bool evaluate(const std::vector<double> &at)
    {
        evaluate_.call(out_.data(), at.data());
        return std::isfinite(out_[0]) && std::isfinite(out_[1]) && std::isfinite(out_[2]);
    }

    bool reaches_curve(std::vector<double> &at)
    {
        double step = 1;
        for (int i = 0; i < 60; ++i) {
            if (!evaluate(at)) {
                return false;
            }
            const double slope = out_[1] * out_[1] + out_[2] * out_[2];
            if (!(slope > 0)) {
                return false;
            }
            step = std::abs(out_[0]) / std::sqrt(slope);
            at[0] -= out_[0] * out_[1] / slope;
            at[1] -= out_[0] * out_[2] / slope;
            if (step < 1e-13 * (1 + std::abs(at[0]) + std::abs(at[1]))) {
                break;
            }
        }
        const double size = 1 + std::abs(at[0]) + std::abs(at[1]);
        if (!(step < 1e-10 * size) || !evaluate(at)) {
            return false;
        }
        const double by_x = out_[1];
        const double by_y = out_[2];
        const double slope = std::hypot(by_x, by_y);
        if (!(std::abs(by_y) > 1e-4 * slope) || !(std::abs(by_x) > 1e-6 * slope || by_x == 0)) {
            return false;
        }
        for (const double side : {-1e-5, 1e-5}) {
            auto beside = at;
            beside[0] += side * size * by_x / slope;
            beside[1] += side * size * by_y / slope;
            if (!evaluate(beside) || std::abs(out_[0] / (side * size * slope) - 1) > 0.05) {
                return false;
            }
        }
        if (!evaluate(at)) {
            return false;
        }
        for (std::size_t i = 3; i < out_.size(); ++i) {
            if (!std::isfinite(out_[i]) || (i >= first_condition_ && i < first_nonzero_ && !(out_[i] > 0))
                || (i >= first_nonzero_ && std::abs(out_[i]) < 1e-9)) {
                return false;
            }
        }
        return true;
    }

    SymEngine::vec_basic inputs_;
    SymEngine::LambdaRealDoubleVisitor evaluate_;
    std::vector<double> out_;
    std::size_t first_condition_ = 0;
    std::size_t first_nonzero_ = 0;
};

class ImplicitDerivative
{
public:
    ImplicitDerivative(const std::string &equation, const Var &x, const Var &y, StepTrace *trace)
        : typed_(equation), text_(decimals_as_fractions(equation)), x_(x), y_(y),
          curve_(SymEngine::function_symbol(y->get_name(), x)), slope_curve_(SymEngine::diff(curve_, x)),
          slope_(SymEngine::symbol("Derivative(" + y->get_name() + ", " + x->get_name() + ")")),
          second_("Derivative(" + y->get_name() + ", " + x->get_name() + ", " + x->get_name() + ")"),
          trace_(trace)
    {
        std::tie(lhs_, rhs_) = sides(text_);
    }

    std::string solve(int order)
    {
        const auto domain = typed_domain(text_, {x_, y_});
        const auto f = SymEngine::sub(lhs_, rhs_);
        const auto by_x = derivative_of(f, x_);
        const auto by_y = derivative_of(f, y_);
        if (is_zero(by_y)) {
            throw SymEngine::DomainError("the equation does not depend on " + y_->get_name());
        }
        const auto raw = SymEngine::neg(SymEngine::div(by_x, by_y));
        check_length(str(raw));
        const auto fraction = is_zero(by_x) ? Fraction{SymEngine::zero, SymEngine::one}
            : has_variable_power(raw) ? Fraction{SymEngine::expand(SymEngine::neg(by_x)), by_y} : simplest(raw);
        const auto first = fraction.value();
        if (!has_variable_power(raw)) {
            check_equal(first, raw);
        }

        std::vector<Expr> values{first, raw};
        Expr substituted;
        Fraction second;
        Fraction simplified;
        if (order == 2) {
            substituted = SymEngine::subs(total_derivative(first), {{slope_, first}});
            check_length(str(substituted));
            second = is_zero(substituted) ? Fraction{SymEngine::zero, SymEngine::one}
                : has_variable_power(substituted) ? Fraction{substituted, SymEngine::one} : simplest(substituted, fraction.bottom);
            check_equal(second.value(), substituted);
            simplified = has_variable_power(substituted) ? second : with_equation(second, fraction.bottom);
            values.insert(values.end(), {substituted, simplified.value()});
        }
        const auto found = CurveSearch(f, by_x, by_y, domain, x_, y_, values).values_on_curve();
        if (!found) {
            throw SymEngine::NotImplementedError(
                "no point of the curve was found where " + y_->get_name() + " has a derivative"
            );
        }
        for (std::size_t i = 0; i < found->size(); i += 2) {
            if (std::abs((*found)[i] - (*found)[i + 1]) > 1e-6 * (1 + std::abs((*found)[i]))) {
                throw std::runtime_error("the derivative does not agree on the curve");
            }
        }
        const auto result = (order == 2 ? simplified : fraction).text();
        check_length(result);
        if (trace_ != nullptr) {
            try {
                trace_first(fraction.text());
                if (order == 2) {
                    trace_second(fraction, substituted, second.text(), result);
                }
            } catch (...) {
                trace_->clear();
            }
        }
        return result;
    }

private:
    static void check_equal(const Expr &a, const Expr &b)
    {
        if (!equivalent(a, b)) {
            throw SymEngine::NotImplementedError("the derivative could not be simplified safely");
        }
    }

    static void check_length(const std::string &text)
    {
        if (text.size() > max_length) {
            throw SymEngine::NotImplementedError("the derivative is too long to be read");
        }
    }

    // In terms of x, y and dy/dx.
    Expr total_derivative(const Expr &f) const
    {
        const auto derived = derivative_of(SymEngine::subs(f, {{y_, curve_}}), x_);
        return SymEngine::subs(derived->xreplace({{slope_curve_, slope_}}), {{curve_, y_}});
    }

    // -(x**2 + y**2)/y**3 is -1/y**3 on x**2 + y**2 = 1.
    Fraction with_equation(const Fraction &value, const Expr &base) const
    {
        const auto f = SymEngine::expand(SymEngine::sub(lhs_, rhs_));
        auto best = value;
        const auto consider = [&](const Expr &top) {
            const auto other = is_zero(top) ? Fraction{SymEngine::zero, SymEngine::one}
                                            : simplest(SymEngine::div(top, value.bottom), base);
            if (other.text().size() < best.text().size()) {
                best = other;
            }
        };
        Expr constant = SymEngine::zero;
        for (const auto &term : terms_of(f)) {
            if (!SymEngine::has_symbol(*term, *x_) && !SymEngine::has_symbol(*term, *y_)) {
                constant = SymEngine::sub(constant, term);
            }
        }
        const auto top = SymEngine::expand(value.top);
        const auto factor = factor_between(top, SymEngine::expand(SymEngine::add(f, constant)));
        // On cos(x*y) = 0 the factor 1/cos(x*y) would be 0/0.
        const auto below = factor.is_null() ? factor : parts_of(factor).bottom;
        if (!factor.is_null() && (!eq(*constant, *SymEngine::zero)
                || (!SymEngine::has_symbol(*below, *x_) && !SymEngine::has_symbol(*below, *y_)))) {
            consider(SymEngine::mul(factor, constant));
        }
        const SymEngine::set_basic letters{x_, y_};
        if (!SymEngine::is_polynomial(*top, letters) || !SymEngine::is_polynomial(*f, letters)) {
            return best;
        }
        for (const auto &letter : {x_, y_}) {
            const auto rest = remainder(top, f, letter);
            if (!rest.is_null()) {
                consider(rest);
            }
        }
        return best;
    }

    // Null when the highest power of f has x or y next to it.
    Expr remainder(Expr top, const Expr &f, const Var &letter) const
    {
        const auto divisor = coefficients_of(f, letter);
        if (divisor.size() < 2 || is_a<SymEngine::Add>(*divisor.back()) || SymEngine::has_symbol(*divisor.back(), *x_) || SymEngine::has_symbol(*divisor.back(), *y_)) {
            return Expr();
        }
        auto left = coefficients_of(top, letter);
        while (left.size() >= divisor.size()) {
            const auto power = SymEngine::integer(static_cast<long>(left.size() - divisor.size()));
            const auto times = SymEngine::mul(SymEngine::div(left.back(), divisor.back()), SymEngine::pow(letter, power));
            top = SymEngine::expand(SymEngine::sub(top, SymEngine::mul(times, f)));
            const auto size = left.size();
            left = coefficients_of(top, letter);
            if (left.size() >= size) {
                return Expr();
            }
        }
        return top;
    }

    std::string text_of(const Expr &side) const
    {
        return "Derivative(" + str(side) + ", " + x_->get_name() + ")";
    }

    // The derivatives of the sides, one step for each rule, and the equation they make.
    void trace_sides(const std::string &before, const std::string &unfolded, const std::vector<Expr> &sides,
                     const std::string &after)
    {
        trace_->add("differentiate_both_sides", before, unfolded, true);
        std::vector<std::size_t> parts;
        for (const auto &side : sides) {
            const auto size = trace_->size();
            StepTrace steps;
            trace_derivative(SymEngine::subs(side, {{y_, curve_}}), x_, 1, steps);
            steps.replace_text(str(curve_), y_->get_name());
            trace_->append(steps);
            if (trace_->size() > size) {
                parts.push_back(trace_->size() - 1);
            }
        }
        trace_->add("differentiated_sides", unfolded, after, true);
        if (!parts.empty()) {
            trace_->set_parts(trace_->size() - 1, parts);
        }
    }

    void trace_first(const std::string &result)
    {
        if (text_ != typed_) {
            const auto [left, right] = sides(typed_);
            trace_->add("decimals_to_fractions", equation_str(left, right), equation_str(lhs_, rhs_));
        }
        auto left = total_derivative(lhs_);
        auto right = total_derivative(rhs_);
        auto equation = equation_str(left, right);
        trace_sides(equation_str(lhs_, rhs_), text_of(lhs_) + " = " + text_of(rhs_), {lhs_, rhs_}, equation);

        const auto slope_in = [&](const Expr &side) { return SymEngine::diff(side, slope_); };
        const auto rest_of = [&](const Expr &side) { return SymEngine::subs(side, {{slope_, SymEngine::zero}}); };
        const auto become = [&](const std::string &rule, const std::string &next) {
            trace_->add(rule, equation, next);
            equation = next;
        };
        const auto times_slope = [&](const Expr &sum) {
            Expr all = SymEngine::zero;
            for (const auto &term : terms_of(sum)) {
                all = SymEngine::add(all, SymEngine::mul(term, slope_));
            }
            return all;
        };
        const auto apart = [&](const Expr &side) {
            return SymEngine::add(times_slope(shortest(slope_in(side))), shortest(rest_of(side)));
        };
        const auto name = str(slope_);
        const auto answer = name + " = " + result;
        if (is_product(left) || is_product(right)) {
            left = apart(left);
            right = apart(right);
            become("expand", equation_str(left, right));
        }
        if (!SymEngine::has_symbol(*left, *slope_)) {
            std::swap(left, right);
        }
        const auto slope = shortest(SymEngine::sub(slope_in(left), slope_in(right)));
        const auto rest = shortest(SymEngine::sub(rest_of(right), rest_of(left)));
        become("gather_derivative", equation_str(times_slope(slope), rest));
        if (is_a<SymEngine::Add>(*slope)) {
            become("common_factor", name + "*(" + str(slope) + ") = " + str(rest));
        }
        if (!eq(*slope, *SymEngine::one)) {
            const auto divided = name + " = " + (is_a<SymEngine::Add>(*rest) ? "(" + str(rest) + ")" : str(rest)) + "/"
                + wrap(str(slope));
            trace_->operation("divide_both_sides", equation, divided, str(slope));
            equation = divided;
        }
        become("simplify", answer);
    }

    // y*(1 + dy/dx), where dy/dx is inside a parenthesis.
    bool is_product(const Expr &side) const
    {
        for (const auto &term : terms_of(side)) {
            if (!SymEngine::has_symbol(*term, *slope_) || eq(*term, *slope_)) {
                continue;
            }
            if (!is_a<SymEngine::Mul>(*term)) {
                return true;
            }
            const auto factors = term->get_args();
            if (std::none_of(factors.begin(), factors.end(), [&](const Expr &factor) { return eq(*factor, *slope_); })) {
                return true;
            }
        }
        return false;
    }

    void trace_second(const Fraction &first, const Expr &substituted, const std::string &second, const std::string &result)
    {
        const auto derived = total_derivative(first.value());
        const auto known = str(slope_) + " = " + first.text();
        const auto with = [&](const std::string &value) { return second_ + " = " + value; };
        trace_sides(known, with("Derivative(" + first.text() + ", " + x_->get_name() + ")"), {first.value()}, with(str(derived)));
        if (SymEngine::has_symbol(*derived, *slope_)) {
            trace_->operation("substitute_derivative", with(str(derived)), with(str(substituted)), known);
        }
        trace_->add("simplify", with(str(substituted)), with(second));
        if (second != result) {
            trace_->operation("use_equation", with(second), with(result), equation_str(lhs_, rhs_));
        }
    }

    std::string typed_;
    std::string text_;
    Var x_;
    Var y_;
    Expr curve_;
    Expr slope_curve_;
    Var slope_;
    std::string second_;
    StepTrace *trace_;
    Expr lhs_;
    Expr rhs_;
};

} // namespace

std::string implicit_derivative(const std::string &equation, const Var &x, const Var &y, int order, StepTrace *trace)
{
    return ImplicitDerivative(equation, x, y, trace).solve(order);
}

} // namespace mathsdk
