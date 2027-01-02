#include "steps.h"

#include <algorithm>
#include <exception>
#include <map>
#include <stdexcept>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/functions.h>
#include <symengine/infinity.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/subs.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

using SymEngine::eq;
using SymEngine::is_a;

struct OutOfBudget : std::runtime_error
{
    OutOfBudget() : std::runtime_error("the limit needs too many steps") {}
};

// Where a part goes. `infinite` may have a different sign on each side.
enum class Kind { unknown, zero, finite, infinite };

struct Toward
{
    Kind kind = Kind::unknown;
    Expr value;
};

struct Quotient
{
    Expr numerator;
    Expr denominator;
};

bool is_infinite(const Expr &value)
{
    return SymEngine::is_a_sub<SymEngine::Infty>(*value);
}

bool is_one(const Expr &value)
{
    return eq(*value, *SymEngine::one);
}

Expr reciprocal(const Expr &value)
{
    return SymEngine::div(SymEngine::one, value);
}

Expr product_of(const SymEngine::vec_basic &factors)
{
    return SymEngine::mul(factors);
}

SymEngine::vec_basic factors_of(const Expr &f)
{
    return is_a<SymEngine::Mul>(*f) ? f->get_args() : SymEngine::vec_basic{f};
}

SymEngine::vec_basic terms_of(const Expr &f)
{
    return is_a<SymEngine::Add>(*f) ? printed_terms(f) : SymEngine::vec_basic{f};
}

bool divides(const Expr &factor)
{
    if (!is_a<SymEngine::Pow>(*factor)) {
        return false;
    }
    const auto exponent = factor->get_args().back();
    return SymEngine::is_a_Number(*exponent)
        ? SymEngine::down_cast<const SymEngine::Number &>(*exponent).is_negative() : SymEngine::could_extract_minus(*exponent);
}

// exp(-x)*x as x over exp(x), as it is written on paper.
Quotient as_quotient(const Expr &f)
{
    Quotient out{SymEngine::one, SymEngine::one};
    for (const auto &factor : factors_of(f)) {
        if (is_a<SymEngine::Rational>(*factor)) {
            const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(*factor);
            out.numerator = SymEngine::mul(out.numerator, fraction.get_num());
            out.denominator = SymEngine::mul(out.denominator, fraction.get_den());
        } else if (divides(factor)) {
            out.denominator = SymEngine::mul(out.denominator, reciprocal(factor));
        } else {
            out.numerator = SymEngine::mul(out.numerator, factor);
        }
    }
    return out;
}

class LimitExplainer
{
public:
    LimitExplainer(const Var &x, const Expr &target, int side, int told_side, StepTrace &trace, LimitMethod method)
        : x_(x)
        , target_(target)
        , side_(side)
        , told_side_(told_side)
        , trace_(trace)
        , method_(method)
        , at_target_{{x, target}}
    {
    }

    // The steps from `shown`, a way to write Limit(f), to `goal`. Nothing is
    // left in the trace when there is no way.
    bool reach(const Expr &f, const std::string &shown, const Expr &goal, int depth = 0)
    {
        if (depth > max_depth) {
            return false;
        }
        if (++tried_ > max_tried) {
            throw OutOfBudget();
        }
        const auto kept = trace_.size();
        const auto attempts = {
            &LimitExplainer::directly, &LimitExplainer::without_absolute_values, &LimitExplainer::by_parts, &LimitExplainer::squeezed,
            &LimitExplainer::known, &LimitExplainer::by_notable_limits, &LimitExplainer::as_power, &LimitExplainer::with_quotient,
            &LimitExplainer::with_product, &LimitExplainer::with_difference,
        };
        for (const auto attempt : attempts) {
            if ((this->*attempt)(f, shown, goal, depth)) {
                return true;
            }
            trace_.truncate(kept);
        }
        return false;
    }

    std::string text(const std::string &f) const
    {
        return limit_str(f, x_, target_, told_side_);
    }

    std::string text(const Quotient &q) const
    {
        return text(is_one(q.denominator) ? str(q.numerator) : wrap(str(q.numerator)) + "/" + wrap(str(q.denominator)));
    }

    bool has_used_method() const
    {
        static const std::map<LimitMethod, std::string> rules{
            {LimitMethod::factoring, "cancel_common_factor"},
            {LimitMethod::conjugate, "multiply_by_conjugate"},
            {LimitMethod::highest_power, "divide_by_highest_power"},
            {LimitMethod::notable_limit, "notable_limit"},
            {LimitMethod::lhopital, "lhopital_rule"},
        };
        return method_ == LimitMethod::any || trace_.has(rules.at(method_));
    }

private:
    // The chosen method goes before the others. L'Hopital's rule goes alone: it
    // would do by itself what is left of the others.
    bool may_use(LimitMethod method) const
    {
        return method_ == LimitMethod::any || method_ == method
            || (method_ != LimitMethod::lhopital && method != LimitMethod::lhopital && has_used_method());
    }

    static constexpr int max_depth = 7;
    static constexpr int max_limits = 200;
    static constexpr int max_tried = 40;
    static constexpr int max_derivatives = 4;
    static constexpr std::size_t max_length = 200;

    bool depends(const Expr &f) const
    {
        return SymEngine::has_symbol(*f, *x_);
    }

    std::optional<Expr> limit_of(const Expr &f, int side)
    {
        if (!depends(f)) {
            return f;
        }
        const auto key = str(f) + "@" + std::to_string(side);
        const auto found = known_.find(key);
        if (found != known_.end()) {
            return found->second;
        }
        if (++asked_ > max_limits) {
            throw OutOfBudget();
        }
        return known_[key] = limit_value(f, x_, target_, side);
    }

    std::optional<Expr> limit_of(const Expr &f)
    {
        return limit_of(f, side_);
    }

    Toward toward(const Expr &f)
    {
        const auto value = limit_of(f);
        if (value) {
            if (is_infinite(*value)) {
                return {Kind::infinite, *value};
            }
            return {eq(**value, *SymEngine::zero) ? Kind::zero : Kind::finite, *value};
        }
        if (side_ == 0 && is_finite_value(target_)) {
            const auto left = limit_of(f, -1);
            const auto right = limit_of(f, 1);
            if (left && right && is_infinite(*left) && is_infinite(*right)) {
                return {Kind::infinite, SymEngine::Inf};
            }
        }
        return {};
    }

    static bool same(const Expr &a, const Expr &b)
    {
        return eq(*a, *b) || (is_finite_value(a) && is_finite_value(b) && equivalent(a, b));
    }

    bool tends_to(const Expr &f, const Expr &goal)
    {
        const auto value = limit_of(f);
        return value && same(*value, goal);
    }

    void add(const std::string &rule, const std::string &before, const std::string &after, boost::json::object data = {})
    {
        trace_.add(rule, before, after, true);
        if (!data.empty()) {
            trace_.set_data(trace_.size() - 1, std::move(data));
        }
    }

    bool is_continuous(const Expr &f) const
    {
        try {
            return is_finite_value(target_) && is_continuous_at(f, x_, target_);
        } catch (const SymEngine::SymEngineException &) {
            return false;
        }
    }

    static bool is_number_power(const Expr &f)
    {
        return is_a<SymEngine::Pow>(*f) && SymEngine::is_a_Number(*f->get_args().back());
    }

    // The parts whose limits give that of f, unless they are of the kind that
    // says nothing, as oo - oo.
    std::optional<SymEngine::vec_basic> parts_of(const Expr &f)
    {
        if (is_a<SymEngine::Add>(*f)) {
            const auto terms = terms_of(f);
            const auto tends = [&](const Expr &infinity) {
                return std::any_of(terms.begin(), terms.end(), [&](const auto &term) {
                    return toward(term).kind == Kind::infinite && !(limit_of(term) && eq(**limit_of(term), *infinity));
                });
            };
            const bool clash = tends(SymEngine::Inf) && tends(SymEngine::NegInf);
            return clash ? std::nullopt : std::optional(terms);
        }
        if (is_a<SymEngine::Mul>(*f)) {
            const auto q = as_quotient(f);
            const auto bottom = toward(q.denominator).kind;
            const auto top = toward(q.numerator).kind;
            if (bottom == Kind::zero && top != Kind::zero) {
                return SymEngine::vec_basic{q.numerator, q.denominator};
            }
            const bool clash = (top == bottom && top != Kind::finite) || top == Kind::unknown || bottom == Kind::unknown;
            if (clash) {
                return std::nullopt;
            }
            SymEngine::vec_basic out;
            bool has_zero = false;
            bool has_infinite = false;
            for (const auto &factor : factors_of(q.numerator)) {
                const auto kind = toward(factor).kind;
                has_zero = has_zero || kind == Kind::zero;
                has_infinite = has_infinite || kind == Kind::infinite;
                out.push_back(factor);
            }
            if (has_zero && has_infinite) {
                return std::nullopt;
            }
            if (depends(q.denominator)) {
                return SymEngine::vec_basic{q.numerator, q.denominator};
            }
            return out;
        }
        if (is_a<SymEngine::Pow>(*f)) {
            const auto args = f->get_args();
            if (!depends(args.back())) {
                return SymEngine::vec_basic{divides(f) ? reciprocal(f) : args.front()};
            }
            if (!depends(args.front())) {
                return SymEngine::vec_basic{args.back()};
            }
            const auto base = toward(args.front());
            const auto exponent = toward(args.back());
            const bool clash = (base.kind == Kind::zero && exponent.kind == Kind::zero)
                || (base.kind == Kind::infinite && exponent.kind == Kind::zero)
                || (base.kind == Kind::finite && is_one(base.value) && exponent.kind == Kind::infinite);
            return clash ? std::nullopt : std::optional(args);
        }
        const auto args = f->get_args();
        return args.size() == 1 ? std::optional(args) : std::nullopt;
    }

    // Whether the limit of f is seen at once: a number, x, a value, or a sum,
    // product or function of such parts.
    bool is_evident(const Expr &f)
    {
        if (!depends(f) || eq(*f, *x_) || is_continuous(f)) {
            return true;
        }
        if (toward(f).kind == Kind::unknown) {
            return false;
        }
        const auto parts = parts_of(f);
        return parts && std::all_of(parts->begin(), parts->end(), [&](const auto &part) {
            return toward(part).kind != Kind::unknown && is_evident(part);
        });
    }

    bool directly(const Expr &f, const std::string &shown, const Expr &goal, int)
    {
        if (!is_continuous(f)) {
            return false;
        }
        const auto value = SymEngine::subs(f, at_target_);
        if (!same(value, goal)) {
            return false;
        }
        add("direct_substitution", shown, str(goal));
        return true;
    }

    // abs(x)/x is x/x on the right of 0.
    bool without_absolute_values(const Expr &f, const std::string &shown, const Expr &goal, int depth)
    {
        SymEngine::map_basic_basic plain;
        for (const auto &each : SymEngine::atoms<SymEngine::Abs>(*f)) {
            if (!depends(each) || toward(each).kind == Kind::finite) {
                continue;
            }
            const auto inside = each->get_args().front();
            const auto ratio = limit_of(SymEngine::div(inside, each));
            if (!ratio || SymEngine::free_symbols(*f).size() > 1) {
                return false;
            }
            plain[each] = eq(**ratio, *SymEngine::one) ? inside : distributed(SymEngine::minus_one, inside);
        }
        if (plain.empty()) {
            return false;
        }
        const auto next = f->xreplace(plain);
        if (!tends_to(next, goal)) {
            return false;
        }
        const auto written = depends(next) ? text(str(next)) : str(goal);
        add("remove_absolute_value", shown, written);
        return !depends(next) || reach(next, written, goal, depth + 1);
    }

    // Adds the last step from parts whose limits are known, after the steps of
    // the ones that are not evident.
    bool by_parts(const Expr &f, const std::string &shown, const Expr &goal, int depth)
    {
        const auto parts = parts_of(f);
        if (!parts) {
            return false;
        }
        boost::json::array listed;
        for (const auto &part : *parts) {
            if (!depends(part)) {
                continue;
            }
            const auto to = toward(part);
            if (to.kind == Kind::unknown) {
                return false;
            }
            if (!is_evident(part) && !reach(part, text(str(part)), to.value, depth + 1)) {
                return false;
            }
            listed.push_back({{"expression", str(part)}, {"value", str(to.value)}});
        }
        const auto as_fraction = without_reciprocals(f);
        if (is_infinite(goal) && SymEngine::is_a_sub<SymEngine::TrigFunction>(*f) && !eq(*as_fraction, *f)) {
            const auto written = text(as_quotient(as_fraction));
            add("reciprocal_identity", shown, written);
            return by_parts(as_fraction, written, goal, depth + 1);
        }
        const auto q = as_quotient(f);
        const auto bottom = toward(q.denominator);
        if (bottom.kind == Kind::zero && !is_a<SymEngine::Add>(*f)) {
            if (!is_infinite(goal)) {
                return false;
            }
            const auto top = toward(q.numerator);
            add("nonzero_over_zero", shown, str(goal), {
                {"numerator", str(top.value)}, {"denominator", str(q.denominator)},
                {"sign", eq(*goal, *SymEngine::Inf) == (is_infinite(top.value) ? eq(*top.value, *SymEngine::Inf) : rough_value(top.value).value_or(1) > 0) ? 1 : -1},
            });
            return true;
        }
        add("limit_of_each_part", shown, str(goal), {{"parts", std::move(listed)}});
        return true;
    }

    // sin, cos and atan between -bound and bound, and their positive powers.
    static std::optional<Expr> bound_of(const Expr &factor)
    {
        const auto base = is_a<SymEngine::Pow>(*factor) && is_a<SymEngine::Integer>(*factor->get_args().back()) && !divides(factor)
            ? factor->get_args().front() : factor;
        if (is_a<SymEngine::Sin>(*base) || is_a<SymEngine::Cos>(*base)) {
            return SymEngine::one;
        }
        return is_a<SymEngine::ATan>(*factor)
            ? std::optional<Expr>(SymEngine::div(SymEngine::pi, SymEngine::integer(2))) : std::nullopt;
    }

    bool squeezed(const Expr &f, const std::string &shown, const Expr &goal, int depth)
    {
        if (!eq(*goal, *SymEngine::zero) || !is_a<SymEngine::Mul>(*f)) {
            return false;
        }
        Expr bound = SymEngine::one;
        SymEngine::vec_basic bounded;
        SymEngine::vec_basic rest;
        for (const auto &factor : f->get_args()) {
            const auto size = bound_of(factor);
            if (size && toward(factor).kind == Kind::unknown) {
                bound = SymEngine::mul(bound, *size);
                bounded.push_back(factor);
            } else {
                rest.push_back(factor);
            }
        }
        if (bounded.empty()) {
            return false;
        }
        const auto small = product_of(rest);
        if (!tends_to(small, SymEngine::zero)) {
            return false;
        }
        if (!is_evident(small) && !reach(small, text(str(small)), SymEngine::zero, depth + 1)) {
            return false;
        }
        const bool is_even = is_a<SymEngine::Pow>(*small) && is_a<SymEngine::Integer>(*small->get_args().back())
            && SymEngine::down_cast<const SymEngine::Integer &>(*small->get_args().back()).as_integer_class() % 2 == 0;
        const auto size = is_even || tends_to(reciprocal(small), SymEngine::Inf) ? small
            : tends_to(reciprocal(small), SymEngine::NegInf) ? SymEngine::neg(small) : SymEngine::abs(small);
        const auto upper = SymEngine::mul(bound, size);
        const auto lower = SymEngine::neg(upper);
        add("squeeze_bounds", str(f), str(lower) + " <= " + str(f) + " <= " + str(upper), {
            {"bounded", str(product_of(bounded))}, {"bound", str(bound)}, {"lower", str(lower)}, {"upper", str(upper)},
        });
        add("squeeze_theorem", shown, "0", {{"lower", str(lower)}, {"upper", str(upper)}, {"value", "0"}});
        return true;
    }

    bool known(const Expr &f, const std::string &shown, const Expr &goal, int)
    {
        if (!eq(*target_, *SymEngine::zero) || !may_use(LimitMethod::notable_limit)) {
            return false;
        }
        StepTrace found;
        if (!notable_limit(f, x_, target_, shown, str(goal), found)) {
            return false;
        }
        add("indeterminate_form", shown, "0/0");
        trace_.append(found);
        return true;
    }

    // sin(3*x)/(3*x), which tends to `limit`. The factor it comes from is that
    // times `rest`.
    struct Notable
    {
        std::string written;
        Expr limit;
        Expr rest;
    };

    bool vanishes(const Expr &u)
    {
        return depends(u) && toward(u).kind == Kind::zero;
    }

    static std::string ratio_str(const Expr &top, const Expr &bottom)
    {
        return wrap(str(top)) + "/" + wrap(str(bottom));
    }

    std::optional<Notable> notable_of(const Expr &g)
    {
        if (is_a<SymEngine::Sin>(*g) || is_a<SymEngine::Tan>(*g) || is_a<SymEngine::ASin>(*g) || is_a<SymEngine::ATan>(*g)) {
            // They are odd, and SymEngine keeps sin(x - 2) as -sin(-x + 2).
            const auto u = g->get_args().front();
            const auto shown = str(starts_negative(u) ? distributed(SymEngine::minus_one, u) : u);
            const auto text = str(g);
            return vanishes(u)
                ? std::optional(Notable{text.substr(0, text.find('(')) + "(" + shown + ")/" + wrap(shown), SymEngine::one, u})
                : std::nullopt;
        }
        if (is_a<SymEngine::Log>(*g)) {
            const auto u = less_one(g->get_args().front());
            return vanishes(u) ? std::optional(Notable{ratio_str(g, u), SymEngine::one, u}) : std::nullopt;
        }
        if (!is_a<SymEngine::Add>(*g)) {
            return std::nullopt;
        }
        // c*exp(u) - c and c - c*cos(u).
        const auto &sum = SymEngine::down_cast<const SymEngine::Add &>(*g);
        const auto &terms = sum.get_dict();
        if (terms.size() != 1 || !eq(*sum.get_coef(), *SymEngine::neg(terms.begin()->second))) {
            return std::nullopt;
        }
        const auto &inside = terms.begin()->first;
        const Expr scale = terms.begin()->second;
        if (is_a<SymEngine::Cos>(*inside)) {
            const auto square = SymEngine::pow(inside->get_args().front(), SymEngine::integer(2));
            const auto top = SymEngine::sub(SymEngine::one, inside);
            return vanishes(square) ? std::optional(Notable{
                ratio_str(top, square), SymEngine::rational(1, 2), SymEngine::mul(SymEngine::neg(scale), square),
            }) : std::nullopt;
        }
        if (is_a<SymEngine::Pow>(*inside) && !depends(inside->get_args().front())) {
            const auto u = inside->get_args().back();
            const auto top = SymEngine::sub(inside, SymEngine::one);
            return vanishes(u) ? std::optional(Notable{
                ratio_str(top, u), SymEngine::log(inside->get_args().front()), SymEngine::mul(scale, u),
            }) : std::nullopt;
        }
        return std::nullopt;
    }

    // 1/x for (x + 1)/x.
    static Expr less_one(const Expr &f)
    {
        Expr top;
        Expr bottom;
        SymEngine::as_numer_denom(f, SymEngine::outArg(top), SymEngine::outArg(bottom));
        return SymEngine::div(SymEngine::expand(SymEngine::sub(top, bottom)), bottom);
    }

    // (x - 2)/(x**2 - 4) for -(-x + 2)/(x**2 - 4).
    static Expr with_positive_sums(const Expr &f)
    {
        Expr out = SymEngine::one;
        for (const auto &factor : factors_of(f)) {
            const bool is_power = is_a<SymEngine::Pow>(*factor) && is_a<SymEngine::Integer>(*factor->get_args().back());
            const auto base = is_power ? factor->get_args().front() : factor;
            const Expr exponent = is_power ? factor->get_args().back() : Expr(SymEngine::one);
            out = SymEngine::mul(out, !starts_negative(base) ? factor : SymEngine::mul(
                SymEngine::pow(SymEngine::minus_one, exponent),
                SymEngine::pow(distributed(SymEngine::minus_one, base), exponent)
            ));
        }
        return out;
    }

    void add_parts(const std::string &written, const Expr &goal, const std::vector<std::pair<std::string, Expr>> &parts)
    {
        boost::json::array listed;
        for (const auto &[part, value] : parts) {
            listed.push_back({{"expression", part}, {"value", str(value)}});
        }
        add("limit_of_each_part", written, str(goal), {{"parts", std::move(listed)}});
    }

    // sin(3*x)/x as sin(3*x)/(3*x)*3, and (1 + 3/x)**x as ((1 + 3/x)**(x/3))**3.
    bool by_notable_limits(const Expr &f, const std::string &shown, const Expr &goal, int depth)
    {
        if (method_ != LimitMethod::notable_limit) {
            return false;
        }
        if (is_a<SymEngine::Pow>(*f) && depends(f->get_args().back())) {
            return by_number_e(f, shown, goal, depth);
        }
        std::vector<std::pair<std::string, Expr>> parts;
        std::string above;
        std::string below;
        Expr rest = SymEngine::one;
        Expr known = SymEngine::one;
        Expr others = SymEngine::one;
        auto factors = factors_of(f);
        std::sort(factors.begin(), factors.end(), [](const auto &a, const auto &b) { return str(a) < str(b); });
        for (const auto &factor : factors) {
            const bool is_power = is_a<SymEngine::Pow>(*factor) && is_a<SymEngine::Integer>(*factor->get_args().back());
            const Expr exponent = is_power ? factor->get_args().back() : Expr(SymEngine::one);
            const auto notable = depends(factor) ? notable_of(is_power ? factor->get_args().front() : factor) : std::nullopt;
            if (!notable) {
                rest = SymEngine::mul(rest, factor);
                others = SymEngine::mul(others, factor);
                continue;
            }
            rest = SymEngine::mul(rest, SymEngine::pow(notable->rest, exponent));
            known = SymEngine::mul(known, SymEngine::pow(notable->limit, exponent));
            const bool is_below = divides(factor);
            const auto times = is_below ? SymEngine::neg(exponent) : exponent;
            auto &side = is_below ? below : above;
            side += (side.empty() ? "(" : "*(") + notable->written + ")" + (is_one(times) ? "" : "**" + str(times));
            parts.emplace_back(notable->written, notable->limit);
        }
        if (parts.empty()) {
            return false;
        }
        const auto q = as_quotient(f);
        const bool is_quotient = toward(q.numerator).kind == Kind::zero && toward(q.denominator).kind == Kind::zero;
        const auto other = toward(others);
        // x*sin(1/x) toward oo.
        const bool is_product = other.kind == Kind::infinite && toward(SymEngine::div(f, others)).kind == Kind::zero;
        if (!is_quotient && !is_product) {
            return false;
        }
        rest = with_positive_sums(rest);
        const auto left = toward(rest);
        if (left.kind == Kind::unknown || !same(SymEngine::mul(known, left.value), goal)) {
            return false;
        }
        add("indeterminate_form", shown, is_quotient ? "0/0" : "0*" + wrap(str(other.value)));
        const bool is_alone = is_one(rest) && parts.size() == 1 && below.empty() && above.back() == ')';
        const bool has_many_below = below.find(")*(") != std::string::npos || (!below.empty() && below.back() != ')');
        const auto written = text(is_alone ? parts.front().first
            : (above.empty() ? "1" : above) + (below.empty() ? "" : "/") + (has_many_below ? "(" + below + ")" : below)
                + (is_one(rest) ? "" : "*" + wrap(str(rest))));
        trace_.add("form_notable_limits", shown, written);
        for (const auto &[part, value] : parts) {
            add("notable_limit", text(part), str(value));
        }
        if (is_alone) {
            return true;
        }
        if (depends(rest)) {
            if (!is_evident(rest) && !reach(rest, text(as_quotient(rest)), left.value, depth + 1)) {
                return false;
            }
            parts.emplace_back(str(rest), left.value);
        }
        add_parts(written, goal, parts);
        return true;
    }

    bool by_number_e(const Expr &f, const std::string &shown, const Expr &goal, int depth)
    {
        const auto base = f->get_args().front();
        const auto exponent = f->get_args().back();
        const auto u = less_one(base);
        if (!vanishes(u) || toward(exponent).kind != Kind::infinite) {
            return false;
        }
        const auto times = in_school_form(SymEngine::mul(exponent, u));
        const auto left = toward(times);
        if ((left.kind != Kind::finite && left.kind != Kind::zero) || !same(SymEngine::exp(left.value), goal)) {
            return false;
        }
        add("indeterminate_form", shown, "1**" + wrap(str(toward(exponent).value)));
        const auto unit = SymEngine::pow(base, reciprocal(u));
        if (is_one(times)) {
            add("notable_limit", shown, str(goal));
            return true;
        }
        const auto written = text("(" + str(unit) + ")**" + wrap(str(times)));
        add("form_notable_limits", shown, written);
        add("notable_limit", text(str(unit)), "E");
        std::vector<std::pair<std::string, Expr>> parts{{str(unit), SymEngine::E}};
        if (depends(times)) {
            if (!is_evident(times) && !reach(times, text(as_quotient(times)), left.value, depth + 1)) {
                return false;
            }
            parts.emplace_back(str(times), left.value);
        }
        add_parts(written, goal, parts);
        return true;
    }

    bool as_power(const Expr &f, const std::string &shown, const Expr &goal, int depth)
    {
        if (!is_a<SymEngine::Pow>(*f)) {
            return false;
        }
        const auto args = f->get_args();
        const auto base = args.front();
        const auto exponent = args.back();
        if (!depends(base) || !depends(exponent)) {
            return false;
        }
        const auto from = toward(base);
        const auto to = toward(exponent);
        if (from.kind == Kind::unknown || to.kind == Kind::unknown) {
            return false;
        }
        add("indeterminate_form", shown, wrap(str(from.value)) + "**" + wrap(str(to.value)));
        const auto inside = SymEngine::mul(exponent, SymEngine::log(base));
        const auto limit = limit_of(inside);
        if (!limit) {
            return false;
        }
        const auto written = text("exp(" + str(inside) + ")");
        add("power_as_exponential", shown, written);
        if (!is_evident(inside) && !reach(inside, text(str(inside)), *limit, depth + 1)) {
            return false;
        }
        boost::json::array parts{{{"expression", str(inside)}, {"value", str(*limit)}}};
        add("limit_of_each_part", written, str(goal), {{"parts", std::move(parts)}});
        return true;
    }

    bool step_to(
        const std::string &rule,
        const std::string &shown,
        const Quotient &next,
        const Expr &goal,
        int depth,
        boost::json::object data = {},
        const std::string &operand = ""
    )
    {
        const auto f = SymEngine::div(next.numerator, next.denominator);
        if (!tends_to(f, goal)) {
            return false;
        }
        const auto written = depends(f) ? text(is_one(next.denominator) ? as_quotient(next.numerator) : next) : str(goal);
        if (operand.empty()) {
            add(rule, shown, written, std::move(data));
        } else {
            trace_.operation(rule, shown, written, operand);
        }
        return simplified(f, written, goal, depth);
    }

    bool simplified(const Expr &f, const std::string &written, const Expr &goal, int depth)
    {
        if (!depends(f)) {
            return true;
        }
        auto simple = f;
        const SymEngine::set_basic variables{x_};
        Expr top;
        Expr bottom;
        SymEngine::as_numer_denom(f, SymEngine::outArg(top), SymEngine::outArg(bottom));
        if (is_one(bottom) || (SymEngine::is_polynomial(*top, variables) && SymEngine::is_polynomial(*bottom, variables))) {
            simple = SymEngine::div(SymEngine::expand(top), bottom);
        } else {
            Quotient q = as_quotient(f);
            const auto expanded = SymEngine::div(SymEngine::expand(q.numerator), q.denominator);
            if (str(expanded).size() < str(simple).size()) {
                simple = expanded;
            }
            const auto joined = SymEngine::div(SymEngine::expand(top), bottom);
            if (str(joined).size() < str(simple).size()) {
                simple = joined;
            }
        }
        simple = in_school_form(simple);
        if (!tends_to(simple, goal)) {
            simple = f;
        }
        const auto shown = depends(simple) ? text(as_quotient(simple)) : str(goal);
        if (!same_text(shown, written)) {
            add("simplify", written, shown);
        }
        return !depends(simple) || reach(simple, shown, goal, depth + 1);
    }

    static bool has_root(const Expr &f)
    {
        const auto powers = SymEngine::atoms<SymEngine::Pow>(*f);
        return std::any_of(powers.begin(), powers.end(), [](const auto &power) { return is_square_root(power); });
    }

    static bool is_square_root(const Expr &power)
    {
        return is_a<SymEngine::Pow>(*power) && eq(*power->get_args().back(), *SymEngine::rational(1, 2));
    }

    // a - b where a square gets rid of every root, as sqrt(x) - 2.
    std::optional<std::pair<Expr, Expr>> root_difference(const Expr &f)
    {
        if (!is_a<SymEngine::Add>(*f)) {
            return std::nullopt;
        }
        Expr roots = SymEngine::zero;
        Expr rest = SymEngine::zero;
        int count = 0;
        for (const auto &term : terms_of(f)) {
            const auto factors = factors_of(term);
            const bool is_root = std::any_of(factors.begin(), factors.end(), [&](const auto &factor) {
                return is_square_root(factor) && depends(factor);
            });
            if (is_root && count == 0) {
                roots = term;
                ++count;
            } else {
                rest = SymEngine::add(rest, term);
            }
        }
        if (count == 0) {
            return std::nullopt;
        }
        const auto terms = terms_of(rest);
        if (has_root(rest) && terms.size() > 1 && depends(rest)) {
            return std::nullopt;
        }
        return std::pair{roots, rest};
    }

    bool with_conjugate(const Quotient &q, bool on_top, const std::string &shown, const Expr &goal, int depth)
    {
        if (!may_use(LimitMethod::conjugate)) {
            return false;
        }
        std::optional<std::pair<Expr, Expr>> difference;
        Expr rest_of_top = SymEngine::one;
        for (const auto &factor : factors_of(on_top ? q.numerator : q.denominator)) {
            auto found = difference ? std::nullopt : root_difference(factor);
            if (found && toward(found->first).kind == Kind::finite && toward(factor).kind == Kind::finite) {
                found.reset();
            }
            if (found) {
                difference = found;
            } else {
                rest_of_top = SymEngine::mul(rest_of_top, factor);
            }
        }
        if (!difference || (!on_top && depends(rest_of_top))) {
            return false;
        }
        const auto square = [](const Expr &value) { return SymEngine::expand(SymEngine::pow(value, SymEngine::integer(2))); };
        const auto &[root, rest] = *difference;
        auto conjugate = SymEngine::sub(root, rest);
        auto squares = SymEngine::expand(SymEngine::sub(square(root), square(rest)));
        // x - sqrt(x**2 - x) with x + sqrt(x**2 - x), and not with its opposite.
        const auto to = toward(conjugate);
        const bool is_negative = to.kind == Kind::infinite ? eq(*to.value, *SymEngine::NegInf)
            : to.kind == Kind::finite && rough_value(to.value).value_or(1) < 0;
        if (is_negative) {
            conjugate = distributed(SymEngine::minus_one, conjugate);
            squares = SymEngine::expand(SymEngine::neg(squares));
        }
        squares = SymEngine::expand(SymEngine::mul(squares, rest_of_top));
        const auto times = [&](const Expr &part) {
            return is_one(part) ? wrap(str(conjugate)) : wrap(str(part)) + "*" + wrap(str(conjugate));
        };
        const auto multiplied = text(times(q.numerator) + "/(" + times(q.denominator) + ")");
        trace_.operation("multiply_by_conjugate", shown, multiplied, str(conjugate));
        const auto other = on_top ? q.denominator : q.numerator;
        const auto with = [&](const Expr &a, const Expr &b) {
            return is_one(b) ? wrap(str(a)) : wrap(str(a)) + "*" + wrap(str(b));
        };
        const auto after = on_top
            ? wrap(str(squares)) + "/(" + with(conjugate, other) + ")"
            : with(conjugate, other) + "/" + wrap(str(squares));
        add("difference_of_squares", multiplied, text(after));

        // The factor that vanishes at the target is in both.
        const SymEngine::set_basic variables{x_};
        if (is_finite_value(target_) && SymEngine::is_polynomial(*squares, variables) && SymEngine::is_polynomial(*other, variables)) {
            auto top = squares;
            auto bottom = SymEngine::expand(other);
            const auto vanishes = [&](const Expr &poly) {
                return polynomial_degree(poly, x_) > 0
                    && eq(*SymEngine::expand(SymEngine::subs(poly, at_target_)), *SymEngine::zero);
            };
            bool cancelled = false;
            while (vanishes(top) && vanishes(bottom)) {
                top = divide_by_root(top, x_, target_);
                bottom = divide_by_root(bottom, x_, target_);
                cancelled = true;
            }
            if (cancelled) {
                const auto next = on_top
                    ? Quotient{top, SymEngine::mul(conjugate, bottom)} : Quotient{SymEngine::mul(conjugate, bottom), top};
                const auto f = SymEngine::div(next.numerator, next.denominator);
                if (!tends_to(f, goal)) {
                    return false;
                }
                const auto written = text(next);
                add("cancel_common_factor", text(after), written);
                return reach(f, written, goal, depth + 1);
            }
        }
        const auto f = on_top
            ? SymEngine::div(squares, SymEngine::mul(conjugate, other)) : SymEngine::div(SymEngine::mul(conjugate, other), squares);
        return tends_to(f, goal) && reach(f, text(after), goal, depth + 1);
    }

    // The power of x that a sum of powers and their square roots grows like.
    std::optional<Expr> degree_of(const Expr &f) const
    {
        const SymEngine::set_basic variables{x_};
        if (SymEngine::is_polynomial(*f, variables)) {
            return SymEngine::integer(polynomial_degree(SymEngine::expand(f), x_));
        }
        if (is_square_root(f)) {
            const auto inside = degree_of(f->get_args().front());
            return inside ? std::optional(SymEngine::div(*inside, SymEngine::integer(2))) : std::nullopt;
        }
        if (bound_of(f) && !is_a<SymEngine::ATan>(*f)) {
            return SymEngine::zero;
        }
        if (is_a<SymEngine::Mul>(*f) || is_a<SymEngine::Add>(*f)) {
            Expr out;
            for (const auto &each : f->get_args()) {
                const auto degree = degree_of(each);
                if (!degree) {
                    return std::nullopt;
                }
                if (out.is_null()) {
                    out = *degree;
                } else if (is_a<SymEngine::Mul>(*f)) {
                    out = SymEngine::add(out, *degree);
                } else if (*rough_value(out) < *rough_value(*degree)) {
                    out = *degree;
                }
            }
            return out;
        }
        return std::nullopt;
    }

    // f/x**power, inside the root of sqrt(x**2 + 1).
    Expr over_power(const Expr &f, const Expr &power) const
    {
        const auto by = SymEngine::pow(x_, power);
        if (is_a<SymEngine::Add>(*f)) {
            Expr out = SymEngine::zero;
            for (const auto &term : f->get_args()) {
                out = SymEngine::add(out, over_power(term, power));
            }
            return out;
        }
        const auto factors = factors_of(f);
        for (const auto &factor : factors) {
            if (is_square_root(factor) && depends(factor)) {
                const auto degree = *degree_of(factor);
                const auto inside = SymEngine::expand(SymEngine::div(
                    factor->get_args().front(), SymEngine::pow(x_, SymEngine::mul(degree, SymEngine::integer(2)))
                ));
                const bool flips = eq(*target_, *SymEngine::NegInf) && is_a<SymEngine::Integer>(*degree)
                    && !SymEngine::is_number_and_zero(*degree)
                    && SymEngine::down_cast<const SymEngine::Integer &>(*degree).as_integer_class() % 2 != 0;
                const auto root = SymEngine::mul(flips ? SymEngine::minus_one : SymEngine::one, SymEngine::sqrt(inside));
                return SymEngine::expand(SymEngine::mul(
                    SymEngine::div(f, factor), SymEngine::mul(root, SymEngine::pow(x_, SymEngine::sub(degree, power)))
                ));
            }
        }
        return SymEngine::expand(SymEngine::div(f, by));
    }

    bool over_highest_power(const Quotient &q, const std::string &shown, const Expr &goal, int depth)
    {
        if (is_finite_value(target_) || !depends(q.denominator) || !may_use(LimitMethod::highest_power)) {
            return false;
        }
        const auto top = degree_of(q.numerator);
        const auto bottom = degree_of(q.denominator);
        if (!top || !bottom || SymEngine::is_number_and_zero(**bottom)) {
            return false;
        }
        const Quotient divided{over_power(q.numerator, *bottom), over_power(q.denominator, *bottom)};
        const auto f = SymEngine::div(divided.numerator, divided.denominator);
        if (!tends_to(f, goal)) {
            return false;
        }
        const auto written = text(divided);
        if (same_text(written, shown)) {
            return false;
        }
        add("divide_by_highest_power", shown, written, {{"power", str(SymEngine::pow(x_, *bottom))}});
        return by_parts(f, written, goal, depth + 1);
    }

    Expr shorter_derivative(const Expr &f) const
    {
        const auto slope = in_school_form(derivative_of(f, x_));
        const auto expanded = in_school_form(SymEngine::expand(slope));
        return str(expanded).size() < str(slope).size() ? expanded : slope;
    }

    bool by_lhopital(const Quotient &q, const std::string &shown, const Expr &goal, int depth)
    {
        const auto top = shorter_derivative(q.numerator);
        const auto bottom = shorter_derivative(q.denominator);
        if (!depends(q.numerator) || !depends(q.denominator) || eq(*bottom, *SymEngine::zero)
            || !may_use(LimitMethod::lhopital)) {
            return false;
        }
        // A derivative of the denominator that keeps going through 0 can hide in
        // what cancels, and then the rule does not hold.
        if (str(top).size() + str(bottom).size() > max_length || toward(bottom).kind == Kind::unknown
            || derivatives_ == max_derivatives) {
            return false;
        }
        boost::json::object data{
            {"numerator", str(q.numerator)}, {"denominator", str(q.denominator)},
            {"numerator_derivative", str(top)}, {"denominator_derivative", str(bottom)},
        };
        ++derivatives_;
        const bool done = step_to("lhopital_rule", shown, {top, bottom}, goal, depth, std::move(data));
        --derivatives_;
        return done;
    }

    bool with_quotient(const Expr &f, const std::string &shown, const Expr &goal, int depth)
    {
        const auto q = as_quotient(f);
        if (!depends(q.denominator)) {
            return false;
        }
        const auto top = toward(q.numerator);
        const auto bottom = toward(q.denominator);
        if (top.kind != bottom.kind || (top.kind != Kind::zero && top.kind != Kind::infinite)) {
            return false;
        }
        const auto kept = trace_.size();
        add("indeterminate_form", shown, wrap(str(top.value)) + "/" + wrap(str(bottom.value)));
        const auto start = trace_.size();
        const auto next = [&](bool done) {
            if (!done) {
                trace_.truncate(start);
            }
            return done;
        };
        if (is_finite_value(target_) && may_use(LimitMethod::factoring)
            && next(cancel_common_root(q.numerator, q.denominator, x_, target_, told_side_, str(goal), trace_))) {
            return true;
        }
        if (next(over_highest_power(q, shown, goal, depth))
            || (is_finite_value(target_)
                && (next(with_conjugate(q, true, shown, goal, depth)) || next(with_conjugate(q, false, shown, goal, depth))))
            || next(by_lhopital(q, shown, goal, depth))) {
            return true;
        }
        trace_.truncate(kept);
        return false;
    }

    static bool prefers_top(const Expr &factor)
    {
        return is_a<SymEngine::Log>(*factor) || SymEngine::is_a_sub<SymEngine::InverseTrigFunction>(*factor)
            || (is_a<SymEngine::Pow>(*factor) && prefers_top(factor->get_args().front()));
    }

    // 0*oo, as log(x)/(1/x) for x*log(x).
    bool with_product(const Expr &f, const std::string &shown, const Expr &goal, int depth)
    {
        if (!is_a<SymEngine::Mul>(*f)) {
            return false;
        }
        const auto q = as_quotient(f);
        Expr zeros = SymEngine::one;
        Expr infinities = SymEngine::one;
        Expr others = SymEngine::one;
        for (const auto &factor : factors_of(q.numerator)) {
            const auto kind = toward(factor).kind;
            auto &group = kind == Kind::zero ? zeros : kind == Kind::infinite ? infinities : others;
            group = SymEngine::mul(group, factor);
        }
        if (is_one(zeros) || is_one(infinities) || depends(q.denominator)) {
            return false;
        }
        const auto rest = SymEngine::div(others, q.denominator);
        const auto start = trace_.size();
        add("indeterminate_form", shown, "0*" + wrap(str(toward(infinities).value)));
        const auto middle = trace_.size();
        if (with_conjugate(q, true, shown, goal, depth)) {
            return true;
        }
        trace_.truncate(middle);
        const bool is_plain_zero = eq(*zeros, *x_) || is_number_power(zeros);
        const bool first = prefers_top(infinities) || (is_plain_zero && !prefers_top(zeros));
        for (const bool infinity_on_top : {first, !first}) {
            const auto top = SymEngine::mul(rest, infinity_on_top ? infinities : zeros);
            const auto bottom = reciprocal(infinity_on_top ? zeros : infinities);
            const auto written = text(wrap(str(top)) + "/" + wrap(str(bottom)));
            add("product_as_quotient", shown, written);
            const auto a = toward(top);
            const auto b = toward(bottom);
            if (a.kind == b.kind && a.kind != Kind::unknown) {
                add("indeterminate_form", written, wrap(str(a.value)) + "/" + wrap(str(b.value)));
                if (by_lhopital({top, bottom}, written, goal, depth)) {
                    return true;
                }
            }
            trace_.truncate(middle);
        }
        trace_.truncate(start);
        return false;
    }

    // log(a) - log(b) as log(a/b).
    std::optional<Expr> one_logarithm(const Expr &f) const
    {
        const auto terms = terms_of(f);
        Expr inside = SymEngine::one;
        Expr rest = SymEngine::zero;
        int count = 0;
        for (const auto &term : terms) {
            const auto opposite = SymEngine::neg(term);
            if (is_a<SymEngine::Log>(*term)) {
                inside = SymEngine::mul(inside, term->get_args().front());
                ++count;
            } else if (is_a<SymEngine::Log>(*opposite)) {
                inside = SymEngine::div(inside, opposite->get_args().front());
                ++count;
            } else {
                rest = SymEngine::add(rest, term);
            }
        }
        return count == 2 ? std::optional(SymEngine::add(rest, SymEngine::log(inside))) : std::nullopt;
    }

    // oo - oo.
    bool with_difference(const Expr &f, const std::string &shown, const Expr &goal, int depth)
    {
        if (!is_a<SymEngine::Add>(*f)) {
            return false;
        }
        const auto terms = terms_of(f);
        if (std::count_if(terms.begin(), terms.end(), [&](const auto &term) { return toward(term).kind == Kind::infinite; }) < 2) {
            return false;
        }
        const auto kept = trace_.size();
        add("indeterminate_form", shown, "oo - oo");
        const auto start = trace_.size();
        const auto next = [&](bool done) {
            if (!done) {
                trace_.truncate(start);
            }
            return done;
        };
        const Quotient whole{f, SymEngine::one};
        if (is_finite_value(goal) && next(with_conjugate(whole, true, shown, goal, depth))) {
            return true;
        }
        if (const auto joined = one_logarithm(f)) {
            const auto written = text(str(*joined));
            if (tends_to(*joined, goal)) {
                add("combine_logarithms", shown, written);
                if (next(reach(*joined, written, goal, depth + 1))) {
                    return true;
                }
            }
        }
        const bool has_fraction = std::any_of(terms.begin(), terms.end(), [&](const auto &term) {
            return depends(as_quotient(without_reciprocals(term)).denominator);
        });
        if (has_fraction) {
            const auto plain = without_reciprocals(f);
            auto from = shown;
            if (!eq(*plain, *f)) {
                from = text(str(plain));
                add("reciprocal_identity", shown, from);
            }
            Expr top;
            Expr bottom;
            SymEngine::as_numer_denom(plain, SymEngine::outArg(top), SymEngine::outArg(bottom));
            if (next(depends(bottom) && step_to("common_denominator", from, {top, bottom}, goal, depth))) {
                return true;
            }
        }
        for (const auto &term : terms) {
            const auto inside = SymEngine::expand(SymEngine::div(f, term));
            const auto to = toward(inside);
            if (toward(term).kind != Kind::infinite || to.kind != Kind::finite || !is_a<SymEngine::Add>(*inside)) {
                continue;
            }
            const auto written = text(wrap(str(term)) + "*" + wrap(str(inside)));
            add("common_factor", shown, written);
            if (!is_evident(inside) && !reach(inside, text(str(inside)), to.value, depth + 1)) {
                trace_.truncate(start);
                continue;
            }
            boost::json::array parts{
                {{"expression", str(term)}, {"value", str(toward(term).value)}},
                {{"expression", str(inside)}, {"value", str(to.value)}},
            };
            add("limit_of_each_part", written, str(goal), {{"parts", std::move(parts)}});
            return true;
        }
        trace_.truncate(kept);
        return false;
    }

    // sec, csc, cot and a tangent alone by the sine and the cosine.
    static Expr without_reciprocals(const Expr &f)
    {
        SymEngine::map_basic_basic same;
        for (const auto &each : SymEngine::atoms<SymEngine::Sec, SymEngine::Csc, SymEngine::Cot>(*f)) {
            const auto u = each->get_args().front();
            same[each] = is_a<SymEngine::Sec>(*each) ? reciprocal(SymEngine::cos(u))
                : is_a<SymEngine::Csc>(*each) ? reciprocal(SymEngine::sin(u))
                                              : SymEngine::div(SymEngine::cos(u), SymEngine::sin(u));
        }
        if (is_a<SymEngine::Tan>(*f)) {
            const auto u = f->get_args().front();
            same[f] = SymEngine::div(SymEngine::sin(u), SymEngine::cos(u));
        }
        return same.empty() ? f : f->xreplace(same);
    }

    const Var &x_;
    const Expr &target_;
    int side_;
    int told_side_;
    StepTrace &trace_;
    LimitMethod method_;
    SymEngine::map_basic_basic at_target_;
    std::map<std::string, std::optional<Expr>> known_;
    int asked_ = 0;
    int tried_ = 0;
    int derivatives_ = 0;
};

} // namespace

bool trace_limit_by_rules(
    const Expr &f,
    const Var &x,
    const Expr &target,
    int side,
    int told_side,
    const Expr &value,
    StepTrace &trace,
    LimitMethod method
)
{
    StepTrace steps;
    LimitExplainer explainer(x, target, side, told_side, steps, method);
    try {
        if (!explainer.reach(f, explainer.text(str(f)), value) || !explainer.has_used_method()) {
            return false;
        }
    } catch (const std::exception &) {
        return false;
    }
    trace.append(steps);
    return true;
}

} // namespace mathsdk
