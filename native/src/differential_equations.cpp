#include "mathsdk/math_sdk.h"
#include "symbolic_integral.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <regex>
#include <tuple>

#include <symengine/add.h>
#include <symengine/derivative.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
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

using SymEngine::has_symbol;

[[noreturn]] void unsupported(const char *reason)
{
    throw SymEngine::NotImplementedError(reason);
}

Expr replaced(const Expr &expr, const Var &from, const Expr &to)
{
    return substitute_real(expr, {{from, to}});
}

bool is_zero(const Expr &value)
{
    return SymEngine::eq(*value, *SymEngine::zero) || equivalent(value, SymEngine::zero);
}

// exp(a + b) as exp(a)*exp(b), and (a*b)**n as a**n*b**n for a whole n.
void collect_factors(const Expr &expr, const Expr &power, std::vector<Expr> &factors)
{
    if (SymEngine::is_a<SymEngine::Mul>(*expr)) {
        for (const auto &each : expr->get_args()) {
            collect_factors(each, power, factors);
        }
        return;
    }
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto base = expr->get_args().front();
        const auto exponent = SymEngine::expand(expr->get_args().back());
        if (SymEngine::is_a<SymEngine::Integer>(*exponent)) {
            collect_factors(base, SymEngine::mul(power, exponent), factors);
            return;
        }
        if (SymEngine::is_a<SymEngine::Add>(*exponent) && SymEngine::free_symbols(*base).empty()) {
            for (const auto &each : exponent->get_args()) {
                factors.push_back(SymEngine::pow(base, SymEngine::mul(power, each)));
            }
            return;
        }
    }
    factors.push_back(SymEngine::pow(expr, power));
}

// A polynomial over the coefficient of its highest power, which is the other one.
std::pair<Expr, Expr> without_coefficient(const Expr &expr, const Var &x)
{
    const auto expanded = SymEngine::expand(expr);
    if (!SymEngine::is_polynomial(*expanded, {x}) || !has_symbol(*expanded, *x)) {
        return {expr, SymEngine::one};
    }
    const auto last = coefficients_of(expanded, x).back();
    return {SymEngine::expand(SymEngine::div(expanded, last)), last};
}

// f(x) and g(y) with expr = f*g, or nulls. It is f(x, b)*f(a, y)/f(a, b) where it
// is separable, for any a and b.
std::pair<Expr, Expr> separated(const Expr &expr, const Var &x, const Var &y)
{
    std::vector<Expr> factors;
    collect_factors(expr, SymEngine::one, factors);
    Expr of_x = SymEngine::one;
    Expr of_y = SymEngine::one;
    for (const auto &factor : factors) {
        if (!has_symbol(*factor, *y)) {
            of_x = SymEngine::mul(of_x, factor);
            continue;
        }
        if (!has_symbol(*factor, *x)) {
            of_y = SymEngine::mul(of_y, factor);
            continue;
        }
        auto base = factor;
        Expr power = SymEngine::one;
        if (SymEngine::is_a<SymEngine::Pow>(*factor) && SymEngine::is_a<SymEngine::Integer>(*factor->get_args().back())) {
            base = factor->get_args().front();
            power = factor->get_args().back();
        }
        bool is_found = false;
        for (const auto &[a, b] : {std::pair{1, 1}, {2, 1}, {1, 2}, {2, 3}, {3, 2}, {-1, 1}, {1, -1}, {-2, -3}}) {
            const auto at_y = replaced(base, y, SymEngine::integer(b));
            const auto at_x = replaced(base, x, SymEngine::integer(a));
            const auto at_both = replaced(at_y, x, SymEngine::integer(a));
            if (!is_finite_value(at_y) || !is_finite_value(at_x) || !is_finite_value(at_both) || is_zero(at_both)) {
                continue;
            }
            const auto [g, scale] = without_coefficient(at_x, y);
            const auto f = SymEngine::expand(SymEngine::div(SymEngine::mul(at_y, scale), at_both));
            if (!equivalent(base, SymEngine::mul(f, g))) {
                return {};
            }
            of_x = SymEngine::mul(of_x, SymEngine::pow(f, power));
            of_y = SymEngine::mul(of_y, SymEngine::pow(g, power));
            is_found = true;
            break;
        }
        if (!is_found) {
            return {};
        }
    }
    return {of_x, of_y};
}

struct Solution
{
    Expr value;
    Expr period;
    std::vector<std::string> conditions;
};

// The real y of an equation with letters. Nothing when it is not solved.
std::optional<std::vector<Solution>> solved(const std::string &equation, const Var &y)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_parametric(equation.c_str(), str(y).c_str(), &result, &error);
    const std::string text = result == nullptr ? "" : result;
    std::free(result);
    std::free(error);
    if (status != MATHSDK_STATUS_OK) {
        return std::nullopt;
    }
    std::vector<Solution> solutions;
    const auto parsed = boost::json::parse(text);
    for (const auto &each : parsed.as_array()) {
        const auto &fields = each.as_object();
        if (fields.contains("where")) {
            return std::nullopt;
        }
        Solution one{parse(std::string(fields.at("value").as_string())), Expr(), {}};
        if (const auto *period = fields.if_contains("period")) {
            one.period = parse(std::string(period->as_string()));
        }
        for (const auto &condition : fields.at("conditions").as_array()) {
            one.conditions.emplace_back(condition.as_string());
        }
        if (!SymEngine::eq(*one.value, *y)) {
            solutions.push_back(one);
        }
    }
    return solutions;
}

struct Condition
{
    Expr lhs;
    std::string relation;
    Expr rhs;
};

Condition read(const std::string &condition)
{
    const auto at = condition.find_first_of("<>=!");
    const std::size_t length = condition.compare(at + 1, 1, "=") == 0 ? 2 : 1;
    return {parse(condition.substr(0, at)), condition.substr(at, length), parse(condition.substr(at + length))};
}

// Whether it holds, where it has no letters.
std::optional<bool> holds(const Condition &condition)
{
    static const auto none = SymEngine::symbol("__mathsdk_none");
    const auto difference = SymEngine::sub(condition.lhs, condition.rhs);
    if (!SymEngine::free_symbols(*difference).empty()) {
        return std::nullopt;
    }
    const auto sign = sign_near(difference, none, {SymEngine::zero}, true);
    if (!sign) {
        return false;
    }
    const auto &relation = condition.relation;
    if (relation == "!=" || relation == "=") {
        return (*sign == 0) == (relation == "=");
    }
    return *sign == 0 ? relation.size() == 2 : (*sign < 0) == (relation[0] == '<');
}

constexpr const char *slope_name = "__mathsdk_slope";

class Separable
{
public:
    Separable(const std::string &equation, const Var &x, const Var &y, StepTrace *trace)
        : x_(x), y_(y), slope_("Derivative(" + str(y) + ", " + str(x) + ")"), trace_(trace)
    {
        static const auto slope = SymEngine::symbol(slope_name);
        const std::regex written(R"(Derivative\(\s*)" + str(y) + R"(\s*,\s*)" + str(x) + R"(\s*\))");
        const auto text = decimals_as_fractions(std::regex_replace(equation, written, slope->get_name()));
        if (text.find(slope->get_name()) == std::string::npos || text.find("Derivative") != std::string::npos) {
            unsupported("the equation needs the first derivative, and no other");
        }
        domain_ = typed_domain(text, {x, y});
        const auto [lhs, rhs] = sides(text);
        const auto difference = SymEngine::expand(SymEngine::sub(lhs, rhs));
        const auto times = SymEngine::expand(SymEngine::diff(difference, slope));
        if (has_symbol(*times, *slope) || is_zero(times)) {
            unsupported("the derivative is not solved for");
        }
        const bool is_alone = SymEngine::eq(*lhs, *slope) && !has_symbol(*rhs, *slope);
        times_ = times;
        rest_ = replaced(difference, slope, SymEngine::zero);
        typed_ = replace_symbol(str(lhs), slope->get_name(), slope_) + " = " + replace_symbol(str(rhs), slope->get_name(), slope_);
        right_ = is_alone ? rhs : SymEngine::neg(SymEngine::div(rest_, times));
        if (!is_alone) {
            step("isolate_derivative", typed_, slope_ + " = " + str(right_));
        }
        for (const auto *name : {"C", "K", "C1", "C2"}) {
            constant_ = SymEngine::symbol(name);
            if (!has_symbol(*right_, *constant_) && !SymEngine::eq(*constant_, *x) && !SymEngine::eq(*constant_, *y)) {
                break;
            }
        }
    }

    std::string solve(const Expr &x0, const Expr &y0)
    {
        std::tie(f_, g_) = separated(right_, x_, y_);
        if (f_.is_null()) {
            unsupported("the equation is not separable");
        }
        has_start_ = !x0.is_null();
        x0_ = x0;
        y0_ = y0;
        const auto powers = SymEngine::atoms<SymEngine::Pow>(*right_);
        const bool is_mixed = !SymEngine::eq(*SymEngine::mul(f_, g_), *right_)
            || std::any_of(powers.begin(), powers.end(), [&](const auto &each) {
                   return has_symbol(*each, *x_) && has_symbol(*each, *y_);
               });
        const auto product = wrap(str(f_)) + "*" + wrap(str(g_));
        const auto equation = slope_ + " = " + (is_mixed ? product : str(right_));
        if (is_mixed) {
            step("write_as_product", slope_ + " = " + str(right_), equation);
        }
        boost::json::object result;
        if (has_start_) {
            check_start();
            if (is_zero(replaced(g_, y_, y0_))) {
                return constant_through_start(equation);
            }
        } else {
            find_constant_solutions(result);
        }

        StepTrace integration;
        auto *inner = trace_ == nullptr ? nullptr : &integration;
        const auto inverse = SymEngine::div(SymEngine::one, g_);
        of_y_ = try_integrate(inverse, y_, inner);
        of_x_ = of_y_.is_null() ? Expr() : try_integrate(f_, x_, inner);
        if (of_x_.is_null()) {
            unsupported("one of the two integrals is not found");
        }
        const auto separated_form = integral_str(inverse, y_) + " = " + integral_str(f_, x_);
        const auto plus = [&](const std::string &constant) {
            return SymEngine::eq(*of_x_, *SymEngine::zero) ? constant : str(of_x_) + " + " + constant;
        };
        auto implicit = str(of_y_) + " = " + plus(str(constant_));
        step("separate_variables", equation, separated_form);
        if (trace_ != nullptr) {
            trace_->append(integration);
        }
        step("integrate_both_sides", separated_form, implicit);

        std::vector<Solution> solutions;
        const auto product_form = without_logs();
        Expr value = constant_;
        if (product_form) {
            const auto &[left, growth] = *product_form;
            auto current = str(left) + " = " + str(SymEngine::mul(constant_, growth));
            step("remove_logarithms", implicit, current);
            if (has_start_) {
                value = start_value(SymEngine::div(replaced(left, y_, y0_), replaced(growth, x_, x0_)));
                start_step(str(replaced(left, y_, y0_)) + " = " + str(SymEngine::mul(constant_, replaced(growth, x_, x0_))), value);
                const auto general = current;
                current = str(left) + " = " + str(SymEngine::mul(value, growth));
                step("substitute_constant", general, current);
            }
            solutions = solve_for_y(left, SymEngine::mul(value, growth));
            solve_step(current, solutions);
        }
        if (has_start_) {
            const auto own = start_value(SymEngine::sub(replaced(of_y_, y_, y0_), replaced(of_x_, x_, x0_)));
            if (!product_form) {
                value = own;
                start_step(str(replaced(of_y_, y_, y0_)) + " = " + str(replaced(of_x_, x_, x0_)) + " + " + str(constant_), value);
            }
            const auto general = implicit;
            implicit = str(of_y_) + " = " + str(SymEngine::add(of_x_, own));
            if (!product_form) {
                step("substitute_constant", general, implicit);
            }
        }
        if (!product_form) {
            solutions = solve_for_y(of_y_, SymEngine::add(of_x_, value));
            solve_step(implicit, solutions);
        }

        result["implicit"] = implicit;
        result["constant"] = has_start_ ? boost::json::value() : boost::json::value(str(constant_));
        add_typed_conditions(solutions);
        result["solutions"] = json(solutions);
        if (has_start_) {
            result["constant_solutions"] = boost::json::array();
        }
        return boost::json::serialize(result);
    }

private:
    void step(const char *rule, const std::string &before, const std::string &after, boost::json::object data = {})
    {
        if (trace_ == nullptr) {
            return;
        }
        trace_->add(rule, before, after, true);
        if (!data.empty()) {
            trace_->set_data(trace_->size() - 1, std::move(data));
        }
    }

    void start_step(const std::string &equation, const Expr &value)
    {
        step("use_initial_condition", equation, str(constant_) + " = " + str(value), {{"x", str(x0_)}, {"y", str(y0_)}});
    }

    void solve_step(const std::string &before, const std::vector<Solution> &solutions)
    {
        std::string all;
        for (const auto &each : solutions) {
            all += (all.empty() ? "" : ", ") + str(y_) + " = " + str(each.value);
        }
        if (!all.empty() && all != before) {
            step("solve_for_function", before, all);
        }
    }

    static boost::json::array json(const std::vector<Solution> &solutions)
    {
        boost::json::array out;
        for (const auto &each : solutions) {
            boost::json::array conditions;
            for (const auto &condition : each.conditions) {
                conditions.push_back(boost::json::string(condition));
            }
            boost::json::object one{{"value", str(each.value)}, {"conditions", conditions}};
            if (!each.period.is_null()) {
                one["period"] = str(each.period);
            }
            out.push_back(one);
        }
        return out;
    }

    static Expr start_value(const Expr &value)
    {
        if (!is_finite_value(value)) {
            throw SymEngine::DomainError("the equation has no value at the initial condition");
        }
        return SymEngine::expand(in_school_form(value));
    }

    void check_start() const
    {
        const auto slope = replaced(replaced(right_, x_, x0_), y_, y0_);
        const auto along_y = replaced(right_, x_, x0_);
        const auto along_x = replaced(right_, y_, y0_);
        if (!is_finite_value(slope) || !is_continuous_at(along_y, y_, y0_) || !is_continuous_at(along_x, x_, x0_)) {
            throw SymEngine::DomainError("the equation has no value at the initial condition");
        }
        if (domain_holds(x0_, y0_, slope) == false) {
            throw SymEngine::DomainError("the equation has no value at the initial condition");
        }
        if (SymEngine::free_symbols(*slope).empty() && !rough_value(slope)) {
            throw SymEngine::DomainError("the equation has no real value at the initial condition");
        }
        if (is_zero(replaced(replaced(times_, x_, x0_), y_, y0_))) {
            unsupported("the equation does not give the derivative at the initial condition");
        }
    }

    // Whether the typed equation has a value there, or nothing when a letter decides.
    std::optional<bool> domain_holds(const Expr &x, const Expr &y, const Expr &slope) const
    {
        std::optional<bool> all = true;
        for (const auto &[list, relation] : {
                 std::pair{&domain_.denominators, "!="}, {&domain_.poles, "!="}, {&domain_.others, "!="},
                 {&domain_.radicands, ">="}, {&domain_.logarithms, ">"}}) {
            for (const auto &each : *list) {
                const auto there = replaced(replaced(replaced(each, SymEngine::symbol(slope_name), slope), x_, x), y_, y);
                const bool is_empty = relation[0] == '!' && is_zero(there);
                const auto one = is_empty ? std::optional<bool>(false) : holds({there, relation, SymEngine::zero});
                if (one == false) {
                    return false;
                }
                all = one ? all : std::nullopt;
            }
        }
        return all;
    }

    // Whether y = value has a place where the typed equation has one.
    std::optional<bool> constant_has_value(const Expr &value) const
    {
        if (const auto known = domain_holds(x_, value, SymEngine::zero)) {
            return known;
        }
        for (const auto &[a, b] : {std::pair{1, 2}, {5, 3}, {-4, 3}, {9, 2}, {-9, 2}, {1, 10}}) {
            if (domain_holds(SymEngine::rational(a, b), value, SymEngine::zero) != false) {
                return true;
            }
        }
        return std::nullopt;
    }

    // C for C*exp(x), which has its sign.
    static Expr without_positive_factors(const Expr &value)
    {
        Expr rest = SymEngine::one;
        for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*value) ? value->get_args() : SymEngine::vec_basic{value}) {
            const bool is_exponential = SymEngine::is_a<SymEngine::Pow>(*factor) && SymEngine::eq(*factor->get_args().front(), *SymEngine::E);
            const bool is_positive = is_exponential
                || (SymEngine::is_a_Number(*factor) && SymEngine::down_cast<const SymEngine::Number &>(*factor).is_positive());
            rest = is_positive ? rest : Expr(SymEngine::mul(rest, factor));
        }
        return rest;
    }

    // y >= 0 for the y of y' = sqrt(y)**2, which is not in y' = y.
    void add_typed_conditions(std::vector<Solution> &solutions) const
    {
        const auto left = domain_of(right_);
        for (const auto &[list, kept, relation] : {
                 std::tuple{&domain_.radicands, &left.radicands, ">="}, {&domain_.logarithms, &left.logarithms, ">"}}) {
            for (const auto &each : *list) {
                const bool is_kept = std::any_of(kept->begin(), kept->end(), [&](const auto &other) { return SymEngine::eq(*other, *each); });
                if (is_kept || !has_symbol(*each, *y_)) {
                    continue;
                }
                for (auto &one : solutions) {
                    const auto value = without_positive_factors(tidy(replaced(each, y_, one.value)));
                    if (holds({value, relation, SymEngine::zero}) != true) {
                        one.conditions.push_back(str(value) + " " + relation + " 0");
                    }
                }
            }
        }
    }

    // y' = y**(2/3) has y = 0 and y = x**3/27 through the origin. One with g' has one.
    std::string constant_through_start(const std::string &equation)
    {
        if (!is_finite_value(replaced(derivative_of(g_, y_), y_, y0_))) {
            unsupported("more than one solution may go through the initial condition");
        }
        const Solution one{y0_, Expr(), {}};
        step("constant_solutions", equation, str(y_) + " = " + str(y0_), {{"x", str(x0_)}, {"y", str(y0_)}});
        return boost::json::serialize(boost::json::object{
            {"implicit", str(y_) + " = " + str(y0_)},
            {"constant", nullptr},
            {"solutions", json({one})},
            {"constant_solutions", boost::json::array{str(y0_)}},
        });
    }

    void find_constant_solutions(boost::json::object &result)
    {
        result["constant_solutions"] = nullptr;
        // y*y' = x*y has y = 0 too, though it is not in y' = x. What multiplies y' is
        // 0 there for every x, so also for one.
        const auto lost = has_symbol(*times_, *y_) ? with_one_x(times_) : Expr(SymEngine::one);
        if (lost.is_null()) {
            return;
        }
        boost::json::array values;
        std::string all;
        auto of = str(g_) + " = 0";
        for (const auto &zeros_of : {lost, g_}) {
            if (!has_symbol(*zeros_of, *y_)) {
                continue;
            }
            const auto zeros = solved(str(zeros_of) + " = 0", y_);
            if (!zeros || std::any_of(zeros->begin(), zeros->end(), [](const auto &each) { return !each.conditions.empty() || !each.period.is_null(); })) {
                return;
            }
            for (const auto &each : *zeros) {
                const bool is_solution = zeros_of.get() == g_.get()
                    ? is_finite_value(replaced(right_, y_, each.value))
                    : is_zero(replaced(times_, y_, each.value)) && is_zero(replaced(rest_, y_, each.value));
                const auto has_value = is_solution ? constant_has_value(each.value) : false;
                if (!has_value) {
                    return;
                }
                const boost::json::value value(str(each.value));
                if (*has_value && std::find(values.begin(), values.end(), value) == values.end()) {
                    values.push_back(value);
                    all += (all.empty() ? "" : ", ") + str(y_) + " = " + str(each.value);
                }
            }
            of = all.empty() || zeros_of.get() == g_.get() ? of : typed_;
        }
        result["constant_solutions"] = values;
        if (!all.empty()) {
            step("constant_solutions", of, all);
        }
    }

    Expr with_one_x(const Expr &expr) const
    {
        for (const auto &[a, b] : {std::pair{1, 1}, {2, 1}, {-1, 1}, {3, 2}, {-5, 3}}) {
            const auto there = replaced(expr, x_, SymEngine::rational(a, b));
            if (is_finite_value(there) && !is_zero(there)) {
                return there;
            }
        }
        return Expr();
    }

    // y/(1 - y) and exp(x) for log(abs(y)) - log(abs(1 - y)) = x + C: the sign that
    // the absolute values lose goes to the constant.
    std::optional<std::pair<Expr, Expr>> without_logs() const
    {
        Expr unit;
        Expr left = SymEngine::one;
        bool keeps_sign = false;
        const auto expanded = SymEngine::expand(of_y_);
        for (const auto &term : SymEngine::is_a<SymEngine::Add>(*expanded) ? expanded->get_args() : SymEngine::vec_basic{expanded}) {
            Expr inside;
            Expr times = SymEngine::one;
            for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*term) ? term->get_args() : SymEngine::vec_basic{term}) {
                if (has_symbol(*factor, *y_)) {
                    if (!inside.is_null() || !SymEngine::is_a<SymEngine::Log>(*factor)) {
                        return std::nullopt;
                    }
                    inside = factor->get_args().front();
                } else {
                    times = SymEngine::mul(times, factor);
                }
            }
            if (inside.is_null()) {
                return std::nullopt;
            }
            if (SymEngine::is_a<SymEngine::Abs>(*inside)) {
                inside = inside->get_args().front();
            } else {
                keeps_sign = true;
            }
            unit = unit.is_null() ? times : unit;
            long long power = 0;
            if (!small_integer(SymEngine::div(times, unit), power) || std::abs(power) > 6) {
                // (1/3)*log(y) + (1/6)*log(y + 1): the smaller one is the unit.
                const auto ratio = SymEngine::div(unit, times);
                if (!small_integer(ratio, power) || std::abs(power) > 6) {
                    return std::nullopt;
                }
                left = SymEngine::pow(left, ratio);
                unit = times;
                power = 1;
            }
            left = SymEngine::mul(left, SymEngine::pow(inside, SymEngine::integer(static_cast<long>(power))));
        }

        Expr growth = SymEngine::one;
        Expr exponent = SymEngine::zero;
        const auto right = SymEngine::expand(SymEngine::div(of_x_, unit));
        for (const auto &term : SymEngine::is_a<SymEngine::Add>(*right) ? right->get_args() : SymEngine::vec_basic{right}) {
            Expr inside;
            Expr times = SymEngine::one;
            for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*term) ? term->get_args() : SymEngine::vec_basic{term}) {
                if (inside.is_null() && SymEngine::is_a<SymEngine::Log>(*factor) && has_symbol(*factor, *x_)) {
                    inside = factor->get_args().front();
                } else {
                    times = SymEngine::mul(times, factor);
                }
            }
            if (inside.is_null() || has_symbol(*times, *x_)) {
                exponent = SymEngine::add(exponent, term);
                continue;
            }
            long long power = 0;
            if (SymEngine::is_a<SymEngine::Abs>(*inside) && small_integer(times, power) && (!keeps_sign || power % 2 == 0)) {
                inside = inside->get_args().front();
            }
            growth = SymEngine::mul(growth, SymEngine::pow(inside, times));
        }
        return std::pair<Expr, Expr>{left, SymEngine::mul(growth, SymEngine::exp(exponent))};
    }

    std::vector<Solution> solve_for_y(Expr left, Expr right) const
    {
        static const auto value = SymEngine::symbol("__mathsdk_value");
        std::vector<std::string> conditions;
        if (const auto inverse = without_arc(left, right)) {
            std::tie(left, right, conditions) = *inverse;
        }
        const auto found = solved(str(left) + " = " + str(value), y_);
        std::vector<Solution> solutions;
        if (!found) {
            return solutions;
        }
        for (const auto &each : *found) {
            auto one = each;
            one.value = tidy(replaced(each.value, value, right));
            one.conditions = conditions;
            bool is_possible = true;
            for (const auto &condition : each.conditions) {
                auto [lhs, relation, rhs] = read(condition);
                lhs = tidy(replaced(lhs, value, right));
                rhs = tidy(replaced(rhs, value, right));
                const auto known = holds({lhs, relation, rhs});
                is_possible = is_possible && known != false;
                if (!known) {
                    one.conditions.push_back(str(lhs) + " " + relation + " " + str(rhs));
                }
            }
            try {
                if (is_possible && (!has_start_ || passes_start(one)) && is_right(one)) {
                    solutions.push_back(one);
                }
            } catch (const SymEngine::NotImplementedError &) {
                // It cannot be checked, as one with lambertw.
            }
        }
        if (has_start_ && solutions.size() != 1) {
            solutions.clear();
        }
        return solutions;
    }

    // sqrt(x**2 + 2*C) for sqrt(2)*sqrt((1/2)*x**2 + C).
    static Expr with_one_root(const Expr &value)
    {
        Expr root = SymEngine::one;
        Expr number = SymEngine::one;
        Expr rest = SymEngine::one;
        for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*value) ? value->get_args() : SymEngine::vec_basic{value}) {
            const bool is_root = SymEngine::is_a<SymEngine::Pow>(*factor)
                && SymEngine::eq(*factor->get_args().back(), *SymEngine::rational(1, 2));
            const auto inside = is_root ? factor->get_args().front() : Expr(SymEngine::zero);
            auto &part = !is_root ? rest : SymEngine::is_a<SymEngine::Integer>(*inside) ? number : root;
            part = SymEngine::mul(part, is_root ? inside : factor);
        }
        if (SymEngine::eq(*number, *SymEngine::one) || SymEngine::eq(*root, *SymEngine::one)) {
            return value;
        }
        return SymEngine::mul(rest, SymEngine::sqrt(SymEngine::expand(SymEngine::mul(number, root))));
    }

    static Expr tidy(const Expr &written)
    {
        const auto value = with_one_root(written);
        const auto expanded = SymEngine::expand(value);
        return in_school_form(str(expanded).size() < str(value).size() ? expanded : value);
    }

    // u = tan(...) for atan(u) = ..., with what the angle needs when it does not
    // hold for every one.
    std::optional<std::tuple<Expr, Expr, std::vector<std::string>>> without_arc(const Expr &left, const Expr &right) const
    {
        Expr inside;
        Expr times = SymEngine::one;
        for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*left) ? left->get_args() : SymEngine::vec_basic{left}) {
            if (!has_symbol(*factor, *y_)) {
                times = SymEngine::mul(times, factor);
            } else if (inside.is_null() && (SymEngine::is_a<SymEngine::ATan>(*factor) || SymEngine::is_a<SymEngine::ASin>(*factor))) {
                inside = factor;
            } else {
                return std::nullopt;
            }
        }
        if (inside.is_null()) {
            return std::nullopt;
        }
        const auto angle = SymEngine::expand(SymEngine::div(right, times));
        const auto argument = inside->get_args().front();
        if (SymEngine::is_a<SymEngine::ATan>(*inside)) {
            return std::tuple{argument, SymEngine::tan(angle), std::vector<std::string>{}};
        }
        return std::tuple{
            argument, SymEngine::sin(angle),
            std::vector<std::string>{str(angle) + " >= (-1/2)*pi", str(angle) + " <= (1/2)*pi"}
        };
    }

    bool passes_start(Solution &one) const
    {
        auto at_start = replaced(one.value, x_, x0_);
        if (!is_finite_value(at_start)) {
            return false;
        }
        if (!one.period.is_null()) {
            const auto turns = rough_value(SymEngine::div(SymEngine::sub(y0_, at_start), one.period));
            if (!turns) {
                return false;
            }
            const auto shift = SymEngine::mul(whole_number(std::round(*turns)), one.period);
            one.value = SymEngine::add(one.value, shift);
            at_start = SymEngine::add(at_start, shift);
            one.period = Expr();
        }
        const auto apart = SymEngine::sub(at_start, y0_);
        const bool passes = SymEngine::free_symbols(*apart).empty() ? is_zero_to_100_digits(apart) : is_zero(apart);
        return passes && std::all_of(one.conditions.begin(), one.conditions.end(), [&](const auto &condition) {
            const auto [lhs, relation, rhs] = read(condition);
            return holds({replaced(lhs, x_, x0_), relation, replaced(rhs, x_, x0_)}) != false;
        });
    }

    // Whether the equation holds with it, at points with what it needs.
    bool is_right(const Solution &one) const
    {
        const auto apart = SymEngine::sub(derivative_of(one.value, x_), replaced(right_, y_, one.value));
        auto letters = SymEngine::free_symbols(*SymEngine::add(apart, one.value));
        letters.erase(x_);
        int checked = 0;
        for (const auto &[a, b] : {std::pair{2, 3}, {7, 5}, {1, 4}, {-3, 7}, {-9, 5}, {11, 3}, {1, 9}, {-1, 11}}) {
            SymEngine::map_basic_basic values;
            long next = a;
            for (const auto &letter : letters) {
                values[letter] = SymEngine::rational(next, b);
                next += next > 0 ? 2 : -2;
            }
            for (const auto &[c, d] : {std::pair{1, 2}, {5, 3}, {-4, 3}, {9, 2}, {1, 10}}) {
                const RealPoint at{SymEngine::rational(c, d)};
                const bool is_valid = std::all_of(one.conditions.begin(), one.conditions.end(), [&](const auto &condition) {
                    const auto [lhs, relation, rhs] = read(condition);
                    const auto there = [&](const Expr &side) { return replaced(substitute_real(side, values), x_, at.value); };
                    return holds({there(lhs), relation, there(rhs)}) == true;
                });
                if (!is_valid) {
                    continue;
                }
                const auto sign = sign_near(substitute_real(apart, values), x_, at, true);
                if (sign && *sign != 0) {
                    return false;
                }
                checked += sign ? 1 : 0;
            }
        }
        return checked > 1;
    }

    Var x_;
    Var y_;
    std::string slope_;
    std::string typed_;
    StepTrace *trace_;
    TypedDomain domain_;
    Var constant_;
    Expr times_;
    Expr rest_;
    Expr right_;
    Expr f_;
    Expr g_;
    Expr of_x_;
    Expr of_y_;
    Expr x0_;
    Expr y0_;
    bool has_start_ = false;
};

} // namespace

std::string differential_equation_solution(
    const std::string &equation,
    const Var &x,
    const Var &y,
    const Expr &x0,
    const Expr &y0,
    StepTrace *trace
)
{
    return Separable(equation, x, y, trace).solve(x0, y0);
}

} // namespace mathsdk
