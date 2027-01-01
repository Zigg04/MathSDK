#include "mathsdk/math_sdk.h"
#include "steps.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include <symengine/add.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/infinity.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

using SymEngine::has_symbol;
using SymEngine::is_a;

// A null value is one that is not known, or that does not exist.
struct Limit
{
    Expr value;
    std::string steps;

    bool is_infinite() const
    {
        return !value.is_null() && is_a<SymEngine::Infty>(*value);
    }
    bool is_finite() const
    {
        return !value.is_null() && !is_infinite();
    }
    bool is_zero() const
    {
        return is_finite() && equivalent(value, SymEngine::zero);
    }
    // Compared with 1, or nothing when it is not a real number.
    std::optional<int> against_one() const
    {
        static const auto none = SymEngine::symbol("__mathsdk_none");
        return sign_near(SymEngine::sub(SymEngine::abs(value), SymEngine::one), none, {SymEngine::zero});
    }
};

Limit limit_at_infinity(const Expr &f, const Var &n)
{
    char *result = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_limit_steps(str(f).c_str(), str(n).c_str(), "oo", 0, &result, &steps, &error);
    Limit limit;
    if (status == MATHSDK_STATUS_OK) {
        limit = {parse(result), steps == nullptr ? "" : steps};
    }
    std::free(result);
    std::free(steps);
    std::free(error);
    return limit;
}

bool has_factorial(const Expr &expr)
{
    return !SymEngine::atoms<SymEngine::Gamma>(*expr).empty() || str(expr).find("factorial(") != std::string::npos;
}

class Convergence
{
public:
    Convergence(const Expr &term, const TypedDomain &domain, const Var &n, long start, StepTrace *trace)
        : term_(without_factorial_quotients(term)), n_(n), start_(start), trace_(trace)
    {
        check_terms(term, domain);
    }

    std::string run()
    {
        if (is_sum_of_geometric()) {
            return to_json();
        }
        take_sign_out();
        if (!is_geometric() && !tends_away_from_zero() && !is_telescoping()) {
            const auto size = size_converges();
            // A ratio or a root over 1 says that the terms do not go to 0.
            if (!alternates_ || size == true || (size == false && (test_ == "ratio_test" || test_ == "root_test"))) {
                if (!size) {
                    unsupported("no test says whether the series converges");
                }
                kind_ = *size ? "absolute" : "divergent";
            } else if (is_leibniz()) {
                if (!size) {
                    // It converges, and it is not known if it does absolutely.
                    unsupported("no test says whether the series converges absolutely");
                }
                kind_ = "conditional";
            } else {
                unsupported("no test says whether the series converges");
            }
        }
        return to_json();
    }

private:
    std::string to_json() const
    {
        return boost::json::serialize(boost::json::object{
            {"convergence", kind_},
            {"test", test_},
            {"sum", sum_.is_null() ? boost::json::value() : boost::json::value(str(sum_))},
        });
    }

    [[noreturn]] static void unsupported(const char *reason)
    {
        throw SymEngine::NotImplementedError(reason);
    }

    // 2*n + 1 in (-1)**(2*n + 1), as its slope and the value at 0.
    std::optional<std::pair<long long, long long>> whole_line(const Expr &exponent) const
    {
        const auto expanded = SymEngine::expand(exponent);
        const auto slope = SymEngine::diff(expanded, n_);
        const auto at_zero = SymEngine::expand(SymEngine::sub(expanded, SymEngine::mul(slope, n_)));
        long long a = 0;
        long long b = 0;
        if (has_symbol(*slope, *n_) || !small_integer(slope, a) || !small_integer(at_zero, b)) {
            return std::nullopt;
        }
        return std::pair{a, b};
    }

    static bool is_positive_number(const Expr &value)
    {
        const auto rough = SymEngine::free_symbols(*value).empty() ? rough_value(value) : std::nullopt;
        return rough && *rough > 0;
    }

    // (-1)**n, (-2)**n and cos(n*pi) as a sign that alternates and a size.
    void take_sign_out()
    {
        SymEngine::map_basic_basic plain;
        for (const auto &each : SymEngine::atoms<SymEngine::Cos>(*term_)) {
            const auto line = whole_line(SymEngine::div(each->get_args().front(), SymEngine::pi));
            if (line) {
                plain[each] = SymEngine::pow(SymEngine::minus_one, SymEngine::div(each->get_args().front(), SymEngine::pi));
            }
        }
        const auto written = plain.empty() ? term_ : SymEngine::xreplace(term_, plain);
        size_ = SymEngine::one;
        long long turns = 0;
        for (const auto &factor : is_a<SymEngine::Mul>(*written) ? written->get_args() : SymEngine::vec_basic{written}) {
            if (!is_a<SymEngine::Pow>(*factor) || !has_symbol(*factor->get_args().back(), *n_)
                || has_symbol(*factor->get_args().front(), *n_)) {
                size_ = SymEngine::mul(size_, factor);
                continue;
            }
            const auto base = factor->get_args().front();
            const auto exponent = factor->get_args().back();
            if (is_positive_number(base)) {
                size_ = SymEngine::mul(size_, factor);
                continue;
            }
            const auto line = whole_line(exponent);
            if (!line || !is_positive_number(SymEngine::neg(base))) {
                unsupported("the series has a power that is not supported");
            }
            turns += line->first;
            size_ = SymEngine::mul(size_, SymEngine::pow(SymEngine::neg(base), exponent));
            if (line->second % 2 != 0) {
                size_ = SymEngine::neg(size_);
            }
        }
        alternates_ = turns % 2 != 0;
        for (const auto &each : SymEngine::atoms<SymEngine::Pow>(*size_)) {
            const auto args = each->get_args();
            if (has_symbol(*args.back(), *n_) && !has_symbol(*args.front(), *n_) && !is_positive_number(args.front())) {
                unsupported("the series has an alternating sign inside a sum");
            }
        }
    }

    Expr at(const Expr &f, const Expr &n) const
    {
        return substitute_real(f, {{n_, n}});
    }

    static std::optional<double> number(const Expr &value)
    {
        return is_finite_value(value) && SymEngine::free_symbols(*value).empty() ? rough_value(value) : std::nullopt;
    }

    // What has a sign that matters: a factorial and a positive number to any power are never 0.
    void collect_changing(const Expr &expr, std::vector<Expr> &changing) const
    {
        for (const auto &factor : is_a<SymEngine::Mul>(*expr) ? expr->get_args() : SymEngine::vec_basic{expr}) {
            const bool is_power = is_a<SymEngine::Pow>(*factor) && has_symbol(*factor->get_args().back(), *n_);
            const auto base = is_power ? factor->get_args().front() : factor;
            if (!has_symbol(*base, *n_) || has_factorial(factor)) {
                continue;
            }
            if (!is_known_to_real_zeros(base, n_)) {
                unsupported("it is not known where the terms have a value");
            }
            changing.push_back(base);
        }
    }

    // Every whole number from the first one needs a value. Past the last one where
    // something is 0 nothing changes, and the ones before are looked at one by one.
    void check_terms(const Expr &term, const TypedDomain &domain) const
    {
        for (const auto &gamma : SymEngine::atoms<SymEngine::Gamma>(*term)) {
            const auto line = whole_line(gamma->get_args().front());
            if (!line || line->first < 0) {
                unsupported("it is not known where the terms have a value");
            }
        }
        std::vector<Expr> others;
        SymEngine::vec_basic powers;
        for (const auto &each : domain.others) {
            if (is_a<SymEngine::Pow>(*each)) {
                powers.push_back(each);
            } else if (!is_about_factorial(each, term)) {
                others.push_back(each);
            }
        }
        const auto check_from = [&](long first, long last) {
            for (auto k = first; k <= last; ++k) {
                if (!has_value(k, term, domain, others, powers)) {
                    throw SymEngine::DomainError("the term of " + str(n_) + " = " + std::to_string(k) + " has no value");
                }
            }
        };
        check_from(start_, start_);
        std::vector<Expr> changing;
        for (const auto *list : {&domain.denominators, &domain.radicands, &domain.logarithms, &domain.poles}) {
            for (const auto &each : *list) {
                collect_changing(each, changing);
            }
        }
        for (const auto &each : others) {
            collect_changing(each, changing);
        }
        for (const auto &each : powers) {
            collect_changing(each, changing);
        }
        long last = start_;
        if (!changing.empty()) {
            const auto chart = sign_chart(SymEngine::one, TypedDomain{changing, {}, {}, {}, {}, {}, {}}, n_, Expr());
            if (!chart.points.empty()) {
                const auto place = SymEngine::eval_double(*chart.points.back().place.value);
                if (place > start_ + 1000.0) {
                    unsupported("it is not known where the terms have a value");
                }
                last = std::max(last, static_cast<long>(std::floor(place)) + 1);
            }
        }
        check_from(start_ + 1, last);
    }

    static bool is_about_factorial(const Expr &condition, const Expr &term)
    {
        const auto waves = SymEngine::atoms<SymEngine::Sin>(*condition);
        const auto gammas = SymEngine::atoms<SymEngine::Gamma>(*term);
        return std::any_of(waves.begin(), waves.end(), [&](const auto &wave) {
            return std::any_of(gammas.begin(), gammas.end(), [&](const auto &gamma) {
                return equivalent(wave, SymEngine::sin(SymEngine::mul(SymEngine::pi, gamma->get_args().front())));
            });
        });
    }

    bool has_value(
        long k, const Expr &term, const TypedDomain &domain, const std::vector<Expr> &others, const SymEngine::vec_basic &powers
    ) const
    {
        const auto whole = SymEngine::integer(k);
        const auto all = [&](const std::vector<Expr> &list, const auto &is_right) {
            return std::all_of(list.begin(), list.end(), [&](const Expr &each) {
                const auto value = at(each, whole);
                if (!is_finite_value(value)) {
                    return false;
                }
                const auto rough = equivalent(value, SymEngine::zero) ? std::optional<double>(0) : number(value);
                return rough && is_right(*rough);
            });
        };
        const auto is_not_zero = [](double value) { return value != 0; };
        try {
            for (const auto &gamma : SymEngine::atoms<SymEngine::Gamma>(*term)) {
                long long argument = 0;
                if (!small_integer(at(gamma->get_args().front(), whole), argument) || argument < 1) {
                    return false;
                }
            }
            for (const auto &power : powers) {
                const auto base = at(power->get_args().front(), whole);
                const auto exponent = at(power->get_args().back(), whole);
                const auto rough = equivalent(base, SymEngine::zero) ? std::optional<double>(0) : number(base);
                // The condition is the one of 1/f**g.
                if (!rough || !number(exponent) || (*rough == 0 && *number(exponent) >= 0)
                    || (*rough < 0 && !is_a<SymEngine::Integer>(*SymEngine::expand(exponent)))) {
                    return false;
                }
            }
            return all(domain.denominators, is_not_zero) && all(domain.poles, is_not_zero) && all(others, is_not_zero)
                && all(domain.radicands, [](double value) { return value >= 0; })
                && all(domain.logarithms, [](double value) { return value > 0; }) && is_finite_value(at(term, whole));
        } catch (const SymEngine::SymEngineException &) {
            return false;
        }
    }

    std::string sum_of(const Expr &f) const
    {
        return "Sum(" + str(f) + ", " + str(n_) + ", " + std::to_string(start_) + ", oo)";
    }

    // The step of a test: what it looks at, and what it gives.
    void tested(
        const char *test, const std::string &before, const std::string &after, bool converges,
        boost::json::object data = {}, const std::string &inner = ""
    )
    {
        test_ = test;
        if (trace_ == nullptr) {
            return;
        }
        append(inner);
        trace_->add(test, before, after, true);
        data["converges"] = converges;
        trace_->set_data(trace_->size() - 1, std::move(data));
    }

    void append(const std::string &json)
    {
        if (trace_ == nullptr || json.empty()) {
            return;
        }
        const auto parsed = boost::json::parse(json);
        for (const auto &each : parsed.as_array()) {
            const auto &step = each.as_object();
            const auto text = [&](const char *key) {
                const auto *value = step.if_contains(key);
                return value != nullptr && value->is_string() ? std::string(value->as_string()) : std::string();
            };
            if (step.contains("operand")) {
                trace_->operation(text("rule"), text("before"), text("after"), text("operand"));
            } else {
                trace_->add(text("rule"), text("before"), text("after"), true);
            }
            if (const auto *data = step.if_contains("data")) {
                trace_->set_data(trace_->size() - 1, data->as_object());
            }
        }
    }

    std::string limit_text(const std::string &f) const
    {
        return limit_str(f, n_, SymEngine::Inf);
    }

    // 5**(n - (n + 1)) stays as it is without this.
    static Expr with_simple_exponents(const Expr &expr)
    {
        SymEngine::map_basic_basic simple;
        for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*expr)) {
            const auto args = power->get_args();
            const auto exponent = SymEngine::expand(args.back());
            if (!SymEngine::eq(*exponent, *args.back())) {
                simple[power] = SymEngine::pow(args.front(), exponent);
            }
        }
        return simple.empty() ? expr : SymEngine::xreplace(expr, simple);
    }

    Expr ratio() const
    {
        const auto next = at(size_, SymEngine::add(n_, SymEngine::one));
        return with_simple_exponents(without_factorial_quotients(SymEngine::div(next, size_)));
    }

    bool is_geometric()
    {
        if (equivalent(size_, SymEngine::zero)) {
            kind_ = "absolute";
            sum_ = SymEngine::zero;
            tested("geometric_series", sum_of(term_), "0", true, {{"ratio", "0"}, {"first", "0"}});
            return true;
        }
        if (has_factorial(size_)) {
            return false;
        }
        const auto later = SymEngine::expand(at(ratio(), SymEngine::integer(start_ + 1)));
        if (!is_finite_value(later) || !equivalent(ratio(), later)) {
            return false;
        }
        const auto common = alternates_ ? SymEngine::neg(later) : later;
        const auto first = SymEngine::expand(at(term_, SymEngine::integer(start_)));
        const auto side = Limit{later, ""}.against_one();
        if (!side) {
            return false;
        }
        const bool converges = *side < 0;
        kind_ = converges ? "absolute" : "divergent";
        boost::json::object data{{"ratio", str(common)}, {"first", str(first)}};
        if (converges) {
            sum_ = in_school_form(SymEngine::expand(SymEngine::div(first, SymEngine::sub(SymEngine::one, common))));
            data["sum"] = str(sum_);
        }
        tested("geometric_series", sum_of(term_), "r = " + str(common), converges, data);
        return true;
    }

    // 1/4**n + 1/3**n, whose sum is the sum of both.
    bool is_sum_of_geometric()
    {
        const auto expanded = SymEngine::expand(term_);
        if (!is_a<SymEngine::Add>(*expanded) || has_factorial(expanded) || expanded->get_args().size() > 8) {
            return false;
        }
        const auto steps = trace_ == nullptr ? 0 : trace_->size();
        std::string sums;
        std::string numbers;
        Expr total = SymEngine::zero;
        if (trace_ != nullptr) {
            trace_->add("split_series", sum_of(term_), "", true);
        }
        try {
            for (const auto &part : expanded->get_args()) {
                Convergence one(part, {}, n_, start_, trace_);
                one.take_sign_out();
                if (!one.is_geometric() || one.sum_.is_null()) {
                    total = Expr();
                    break;
                }
                total = SymEngine::add(total, one.sum_);
                sums += (sums.empty() ? "" : " + ") + sum_of(part);
                numbers += (numbers.empty() ? "" : " + ") + wrap(str(one.sum_));
            }
        } catch (const SymEngine::SymEngineException &) {
            total = Expr();
        }
        if (total.is_null()) {
            if (trace_ != nullptr) {
                trace_->truncate(steps);
            }
            return false;
        }
        kind_ = "absolute";
        sum_ = in_school_form(SymEngine::expand(total));
        if (trace_ != nullptr) {
            trace_->set_after(steps, sums);
        }
        tested("sum_of_series", numbers, str(sum_), true, {{"sum", str(sum_)}});
        return true;
    }

    // 1/(n*(n + 1)) = 1/n - 1/(n + 1), where each term takes away part of the one before.
    bool is_telescoping()
    {
        if (alternates_ || has_factorial(size_) || has_powers_of_n(false)) {
            return false;
        }
        StepTrace steps;
        try {
            Expr numerator;
            Expr denominator;
            SymEngine::as_numer_denom(size_, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
            const auto factored = factorization(denominator, n_);
            if (!factored || factored->factors.size() < 2) {
                return false;
            }
            for (const auto &factor : factored->factors) {
                if (factor.exponent != 1 || has_symbol(*SymEngine::diff(factor.base, n_), *n_)) {
                    return false;
                }
            }
            const auto parts = partial_fractions(numerator, *factored, n_, &steps);
            std::vector<std::pair<Expr, Expr>> shifted;
            Expr whole = SymEngine::zero;
            Expr all = SymEngine::zero;
            for (const auto &factor : factored->factors) {
                const auto slope = SymEngine::diff(factor.base, n_);
                const auto shift = SymEngine::expand(SymEngine::sub(SymEngine::div(factor.base, slope), n_));
                // What is left of f*(n + shift) where n + shift is 0.
                const auto times = SymEngine::div(
                    at(numerator, SymEngine::neg(shift)),
                    at(SymEngine::diff(denominator, n_), SymEngine::neg(shift))
                );
                shifted.push_back({times, shift});
                whole = SymEngine::add(whole, times);
                all = SymEngine::add(all, SymEngine::div(times, SymEngine::add(n_, shift)));
            }
            if (!equivalent(whole, SymEngine::zero) || !equivalent(all, size_)) {
                return false;
            }
            std::vector<long long> ahead;
            for (const auto &[times, shift] : shifted) {
                long long distance = 0;
                if (!small_integer(SymEngine::sub(shift, shifted.front().second), distance) || std::abs(distance) > 50) {
                    return false;
                }
                ahead.push_back(distance);
            }
            const auto last = *std::max_element(ahead.begin(), ahead.end());
            sum_ = SymEngine::zero;
            for (std::size_t i = 0; i < shifted.size(); ++i) {
                for (auto k = 0LL; k < last - ahead[i]; ++k) {
                    const auto place = SymEngine::add(shifted[i].second, SymEngine::integer(static_cast<long>(start_ + k)));
                    sum_ = SymEngine::add(sum_, SymEngine::div(shifted[i].first, place));
                }
            }
            kind_ = "absolute";
            if (trace_ != nullptr) {
                trace_->append(steps);
            }
            tested("telescoping_series", sum_of(parts), str(sum_), true, {{"sum", str(sum_)}});
            return true;
        } catch (const SymEngine::SymEngineException &) {
            sum_ = Expr();
            return false;
        }
    }

    bool tends_away_from_zero()
    {
        to_zero_ = limit_at_infinity(size_, n_);
        if (to_zero_.value.is_null() || to_zero_.is_zero()) {
            return false;
        }
        kind_ = "divergent";
        tested(
            "nth_term_test", limit_text(str(size_)), str(to_zero_.value), false, {{"alternates", alternates_}}, to_zero_.steps
        );
        return true;
    }

    // Whether the sum of the sizes converges, or nothing when no test says it.
    std::optional<bool> size_converges()
    {
        for (const auto test : {
                 &Convergence::by_p_series, &Convergence::by_root, &Convergence::by_ratio, &Convergence::by_comparison,
                 &Convergence::by_integral, &Convergence::by_bounded_factor
             }) {
            try {
                if (const auto converges = (this->*test)()) {
                    return converges;
                }
            } catch (const SymEngine::SymEngineException &) {
                // It does not apply.
            }
        }
        return std::nullopt;
    }

    // c/(n + b)**p.
    std::optional<bool> by_p_series()
    {
        Expr power;
        Expr times = SymEngine::one;
        for (const auto &factor : is_a<SymEngine::Mul>(*size_) ? size_->get_args() : SymEngine::vec_basic{size_}) {
            if (!has_symbol(*factor, *n_)) {
                times = SymEngine::mul(times, factor);
                continue;
            }
            if (!power.is_null() || !is_a<SymEngine::Pow>(*factor) || has_symbol(*factor->get_args().back(), *n_)
                || !SymEngine::eq(*SymEngine::diff(factor->get_args().front(), n_), *SymEngine::one)) {
                return std::nullopt;
            }
            power = factor;
        }
        if (power.is_null()) {
            return std::nullopt;
        }
        const auto p = SymEngine::neg(power->get_args().back());
        if (!is_positive_number(p)) {
            return std::nullopt;
        }
        const auto side = Limit{p, ""}.against_one();
        if (!side) {
            return std::nullopt;
        }
        tested("p_series", sum_of(absolute()), "p = " + str(p), *side > 0, {{"p", str(p)}});
        return *side > 0;
    }

    Expr absolute() const
    {
        return starts_with_minus(size_) ? SymEngine::neg(size_) : size_;
    }

    static bool starts_with_minus(const Expr &expr)
    {
        return !is_a<SymEngine::Add>(*expr) && str(expr)[0] == '-';
    }

    bool has_powers_of_n(bool with_base) const
    {
        const auto powers = SymEngine::atoms<SymEngine::Pow>(*size_);
        return std::any_of(powers.begin(), powers.end(), [&](const auto &each) {
            return has_symbol(*each->get_args().back(), *n_) && (!with_base || has_symbol(*each->get_args().front(), *n_));
        });
    }

    std::optional<bool> by_limit(const char *test, const std::string &text, const Expr &value)
    {
        const auto limit = limit_at_infinity(value, n_);
        if (limit.value.is_null()) {
            return std::nullopt;
        }
        const auto side = limit.is_infinite() ? std::optional<int>(1) : limit.against_one();
        if (!side || *side == 0) {
            return std::nullopt;
        }
        const auto size = limit.is_infinite() ? Expr(SymEngine::Inf) : starts_with_minus(limit.value) ? SymEngine::neg(limit.value) : limit.value;
        tested(test, limit_text(text), str(size), *side < 0, {{"limit", str(size)}}, limit.steps);
        return *side < 0;
    }

    std::optional<bool> by_root()
    {
        if (!has_powers_of_n(true) || has_factorial(size_)) {
            return std::nullopt;
        }
        Expr root = SymEngine::one;
        const auto positive = absolute();
        for (const auto &factor : is_a<SymEngine::Mul>(*positive) ? positive->get_args() : SymEngine::vec_basic{positive}) {
            if (is_a<SymEngine::Pow>(*factor) && has_symbol(*factor->get_args().back(), *n_)) {
                const auto exponent = SymEngine::expand(SymEngine::div(factor->get_args().back(), n_));
                root = SymEngine::mul(root, SymEngine::pow(factor->get_args().front(), exponent));
            } else {
                root = SymEngine::mul(root, SymEngine::pow(factor, SymEngine::div(SymEngine::one, n_)));
            }
        }
        return by_limit("root_test", wrap(str(positive)) + "**(1/" + str(n_) + ")", root);
    }

    std::optional<bool> by_ratio()
    {
        if (!has_factorial(size_) && !has_powers_of_n(false)) {
            return std::nullopt;
        }
        const auto quotient = ratio();
        const auto next = str(at(absolute(), SymEngine::add(n_, SymEngine::one)));
        return by_limit("ratio_test", wrap(next) + "/" + wrap(str(absolute())), quotient);
    }

    // The sign of f from some number on, and that number.
    std::pair<std::optional<int>, double> sign_far_away(const Expr &f) const
    {
        const auto chart = sign_chart(f, {}, n_, Expr());
        return {chart.gaps.back(), chart.points.empty() ? 0 : SymEngine::eval_double(*chart.points.back().place.value)};
    }

    // n*f'/f, which is -p for c/n**p. When it is under 0 the size decreases.
    Limit slope_in_logarithms() const
    {
        return limit_at_infinity(SymEngine::div(SymEngine::mul(n_, derivative_of(size_, n_)), size_), n_);
    }

    // With 1/n**p, where p is what the slope in logarithms tends to.
    std::optional<bool> by_comparison()
    {
        if (has_factorial(size_)) {
            return std::nullopt;
        }
        const auto positive = absolute();
        const auto slope = slope_in_logarithms();
        if (slope.value.is_null()) {
            return std::nullopt;
        }
        const auto compared = [&](const Expr &p) {
            return limit_at_infinity(SymEngine::mul(positive, SymEngine::pow(n_, p)), n_);
        };
        const auto tell = [&](const Expr &p, const Limit &limit, bool converges) {
            tested(
                "limit_comparison_test",
                limit_text(wrap(str(positive)) + "/" + wrap(str(SymEngine::pow(n_, SymEngine::neg(p))))),
                str(limit.value), converges, {{"with", str(SymEngine::pow(n_, SymEngine::neg(p)))}, {"p", str(p)}}, limit.steps
            );
            return converges;
        };
        if (slope.is_infinite()) {
            const auto two = SymEngine::integer(2);
            const auto limit = compared(two);
            return limit.is_zero() ? std::optional<bool>(tell(two, limit, true)) : std::nullopt;
        }
        const auto p = SymEngine::neg(slope.value);
        if (!is_a<SymEngine::Integer>(*p) && !is_a<SymEngine::Rational>(*p)) {
            return std::nullopt;
        }
        const bool above_one = SymEngine::down_cast<const SymEngine::Number &>(*SymEngine::sub(p, SymEngine::one)).is_positive();
        const bool is_one = SymEngine::eq(*p, *SymEngine::one);
        const auto exact = compared(p);
        if (exact.is_finite() && !exact.is_zero()) {
            return tell(p, exact, above_one);
        }
        if (is_one) {
            return std::nullopt;
        }
        const auto between = above_one ? SymEngine::div(SymEngine::add(p, SymEngine::one), SymEngine::integer(2)) : Expr(SymEngine::one);
        const auto limit = compared(between);
        if (above_one ? limit.is_zero() : limit.is_infinite()) {
            return tell(between, limit, above_one);
        }
        return std::nullopt;
    }

    std::optional<double> decreases_from(const Expr &positive) const
    {
        const auto [sign, from] = sign_far_away(positive);
        const auto [slope, later] = sign_far_away(derivative_of(positive, n_));
        if (sign != 1 || slope != -1) {
            return std::nullopt;
        }
        return std::max({from, later, static_cast<double>(start_)});
    }

    std::optional<bool> by_integral()
    {
        if (has_factorial(size_)) {
            return std::nullopt;
        }
        auto positive = size_;
        auto from = decreases_from(positive);
        if (!from) {
            positive = SymEngine::neg(size_);
            from = decreases_from(positive);
        }
        if (!from) {
            return std::nullopt;
        }
        // The point itself may be a pole of f.
        const auto lower = std::to_string(static_cast<long>(std::floor(*from + 1e-9)) + (*from > start_ ? 1 : 0));
        char *result = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        const auto status = math_sdk_integral_steps(
            str(positive).c_str(), str(n_).c_str(), lower.c_str(), "oo", &result, &steps, &error
        );
        const std::string value = result == nullptr ? "oo" : result;
        const std::string inner = steps == nullptr ? "" : steps;
        std::free(result);
        std::free(steps);
        std::free(error);
        if (status != MATHSDK_STATUS_OK && status != MATHSDK_STATUS_DOMAIN_ERROR) {
            return std::nullopt;
        }
        const bool converges = status == MATHSDK_STATUS_OK;
        tested(
            "integral_test", "Integral(" + str(positive) + ", " + str(n_) + ", " + lower + ", oo)", value, converges,
            {{"from", lower}}, inner
        );
        return converges;
    }

    // The most that abs(f) is, or null: 4 for 3 + sin(n).
    Expr bound_of(const Expr &f) const
    {
        if (!has_symbol(*f, *n_)) {
            return SymEngine::abs(f);
        }
        if (is_a<SymEngine::Sin>(*f) || is_a<SymEngine::Cos>(*f)) {
            return SymEngine::one;
        }
        const auto args = f->get_args();
        if (is_a<SymEngine::Abs>(*f)) {
            return bound_of(args.front());
        }
        if (is_a<SymEngine::Pow>(*f)) {
            long long power = 0;
            const auto base = small_integer(args.back(), power) && power > 0 ? bound_of(args.front()) : Expr();
            return base.is_null() ? base : SymEngine::pow(base, args.back());
        }
        if (!is_a<SymEngine::Add>(*f) && !is_a<SymEngine::Mul>(*f)) {
            return Expr();
        }
        const bool is_sum = is_a<SymEngine::Add>(*f);
        Expr bound = is_sum ? SymEngine::zero : SymEngine::one;
        for (const auto &arg : args) {
            const auto each = bound_of(arg);
            if (each.is_null()) {
                return each;
            }
            bound = is_sum ? SymEngine::add(bound, each) : SymEngine::mul(bound, each);
        }
        return bound;
    }

    // abs(3 + sin(n))/n**2 <= 4/n**2.
    std::optional<bool> by_bounded_factor()
    {
        Expr rest = SymEngine::one;
        bool is_bounded = false;
        for (const auto &factor : is_a<SymEngine::Mul>(*size_) ? size_->get_args() : SymEngine::vec_basic{size_}) {
            const auto bound = has_symbol(*factor, *n_) ? bound_of(factor) : Expr();
            is_bounded = is_bounded || !bound.is_null();
            rest = SymEngine::mul(rest, bound.is_null() ? factor : bound);
        }
        if (!is_bounded) {
            return std::nullopt;
        }
        const auto steps = trace_ == nullptr ? 0 : trace_->size();
        Convergence larger(rest, {}, n_, start_, trace_);
        larger.take_sign_out();
        if (larger.is_geometric() ? larger.kind_ != "absolute" : larger.size_converges() != true) {
            if (trace_ != nullptr) {
                trace_->truncate(steps);
            }
            return std::nullopt;
        }
        tested(
            "comparison_test", "abs(" + str(size_) + ")", str(larger.absolute()), true, {{"with", str(larger.absolute())}}
        );
        return true;
    }

    bool is_leibniz()
    {
        if (!to_zero_.is_zero() || has_factorial(size_)) {
            return false;
        }
        auto positive = absolute();
        boost::json::object data;
        try {
            if (const auto from = decreases_from(size_)) {
                positive = size_;
                data["decreases_from"] = std::to_string(static_cast<long>(std::ceil(*from - 1e-9)));
            } else if (const auto below = decreases_from(SymEngine::neg(size_))) {
                positive = SymEngine::neg(size_);
                data["decreases_from"] = std::to_string(static_cast<long>(std::ceil(*below - 1e-9)));
            }
        } catch (const SymEngine::SymEngineException &) {
            // The number may not be known, and that it decreases from some on be.
        }
        if (data.empty()) {
            const auto slope = slope_in_logarithms();
            if (slope.value.is_null() || slope.is_zero() || str(slope.value)[0] != '-') {
                return false;
            }
        }
        tested("alternating_series_test", limit_text(str(positive)), "0", true, std::move(data), to_zero_.steps);
        return true;
    }

    Expr term_;
    Var n_;
    long start_;
    StepTrace *trace_;
    Expr size_;
    bool alternates_ = false;
    Limit to_zero_;
    std::string kind_;
    std::string test_;
    Expr sum_;
};

} // namespace

std::string series_convergence(const Expr &term, const TypedDomain &domain, const Var &n, long start, StepTrace *trace)
{
    return Convergence(term, domain, n, start, trace).run();
}

} // namespace mathsdk
