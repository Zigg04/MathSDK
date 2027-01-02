#include "interval.h"
#include "steps.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <exception>
#include <map>
#include <regex>
#include <tuple>
#include <utility>

#ifndef BOOST_ALL_NO_LIB
#define BOOST_ALL_NO_LIB
#endif
#include <boost/json.hpp>

#include <symengine/add.h>
#include <symengine/complex.h>
#include <symengine/constants.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/ntheory.h>
#include <symengine/parser.h>
#include <symengine/pow.h>
#include <symengine/printers/strprinter.h>
#include <symengine/rational.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>

namespace mathsdk
{

namespace
{

std::string without_spaces(const std::string &text)
{
    std::string out;
    for (const auto c : text) {
        if (!std::isspace(static_cast<unsigned char>(c))) {
            out += c;
        }
    }
    return out;
}

int monomial_degree(const SymEngine::Basic &term)
{
    if (SymEngine::is_a_Number(term)) {
        return 0;
    }
    if (SymEngine::is_a<SymEngine::Symbol>(term)) {
        return 1;
    }
    if (SymEngine::is_a<SymEngine::Pow>(term)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(term);
        if (!SymEngine::is_a<SymEngine::Symbol>(*power.get_base())
            || !SymEngine::is_a<SymEngine::Integer>(*power.get_exp())) {
            return -1;
        }
        const auto &exponent = SymEngine::down_cast<const SymEngine::Integer &>(*power.get_exp());
        return exponent.is_positive() && exponent.as_integer_class() <= 1000
            ? static_cast<int>(exponent.as_int())
            : -1;
    }
    if (SymEngine::is_a<SymEngine::Mul>(term)) {
        int degree = 0;
        for (const auto &factor : term.get_args()) {
            const auto inner = monomial_degree(*factor);
            if (inner < 0) {
                return -1;
            }
            degree += inner;
        }
        return degree;
    }
    return -1;
}

struct PrinterOrder {
    bool operator()(const Expr &a, const Expr &b) const
    {
        return !a->__eq__(*b) && a->__cmp__(*b) == -1;
    }
};

} // namespace

// Whether the highest power of a polynomial, or the first term with a symbol
// of any other sum, has a minus sign.
bool starts_negative(const Expr &expr)
{
    if (!SymEngine::is_a<SymEngine::Add>(*expr)) {
        return false;
    }
    bool negative = false;
    int highest = 0;
    for (const auto &term : printed_terms(expr)) {
        const auto degree = SymEngine::is_a_Number(*term) ? 0 : monomial_degree(*term);
        if (!SymEngine::free_symbols(*term).empty() && (highest == 0 || degree > highest)) {
            highest = degree;
            negative = SymEngine::could_extract_minus(*term);
        }
    }
    return negative;
}

namespace
{

// SymEngine writes sums constant first (`-4 + 15*x`); a polynomial reads
// highest power first and constant last (`15*x - 4`), as written by hand.
// Any other sum keeps SymEngine's order, so `1 - 2*sqrt(2)` stays as is.
class SchoolPrinter : public SymEngine::BaseVisitor<SchoolPrinter, SymEngine::StrPrinter>
{
public:
    using SymEngine::StrPrinter::bvisit;

    // abs(-x + 1) is how SymEngine keeps abs(x - 1).
    void bvisit(const SymEngine::Abs &x)
    {
        str_ = "abs(" + apply(starts_negative(x.get_arg()) ? distributed(SymEngine::minus_one, x.get_arg()) : x.get_arg())
            + ")";
    }

    void bvisit(const SymEngine::Add &x)
    {
        const std::map<Expr, SymEngine::RCP<const SymEngine::Number>, PrinterOrder> terms(
            x.get_dict().begin(),
            x.get_dict().end()
        );
        std::vector<std::pair<int, std::string>> printed;
        for (const auto &[term, coefficient] : terms) {
            const auto degree = monomial_degree(*term);
            if (degree < 0) {
                SymEngine::StrPrinter::bvisit(x);
                return;
            }
            std::string text;
            if (SymEngine::eq(*coefficient, *SymEngine::one)) {
                text = parenthesizeLT(term, SymEngine::PrecedenceEnum::Add);
            } else if (SymEngine::eq(*coefficient, *SymEngine::minus_one)) {
                text = "-" + parenthesizeLT(term, SymEngine::PrecedenceEnum::Mul);
            } else {
                text = parenthesizeLT(coefficient, SymEngine::PrecedenceEnum::Mul) + print_mul()
                    + parenthesizeLT(term, SymEngine::PrecedenceEnum::Mul);
            }
            printed.emplace_back(degree, text);
        }
        std::stable_sort(printed.begin(), printed.end(), [](const auto &a, const auto &b) {
            return a.first > b.first;
        });
        if (!SymEngine::eq(*x.get_coef(), *SymEngine::zero)) {
            printed.emplace_back(0, apply(x.get_coef()));
        }
        std::string out;
        for (const auto &[degree, text] : printed) {
            if (out.empty()) {
                out = text;
            } else if (text[0] == '-') {
                out += " - " + text.substr(1);
            } else {
                out += " + " + text;
            }
        }
        str_ = out;
    }

    // Neither is a number, and no other call could read `-inf.0` back.
    void bvisit(const SymEngine::NaN &)
    {
        throw SymEngine::DomainError("Expression is undefined");
    }

    void bvisit(const SymEngine::Infty &x)
    {
        if (x.is_unsigned_infinity()) {
            throw SymEngine::DivisionByZeroError("Division by zero");
        }
        SymEngine::StrPrinter::bvisit(x);
    }

    // 1.5*I instead of 0.0 + 1.5*I.
    void bvisit(const SymEngine::ComplexDouble &x)
    {
        if (x.i.real() == 0) {
            str_ = apply(SymEngine::real_double(x.i.imag())) + print_mul() + get_imag_symbol();
            return;
        }
        SymEngine::StrPrinter::bvisit(x);
    }

    void bvisit(const SymEngine::RealDouble &x)
    {
        if (!std::isfinite(x.as_double())) {
            throw SymEngine::NotImplementedError("The result is not a finite double");
        }
        SymEngine::StrPrinter::bvisit(x);
    }
};

// sqrt(2), or sqrt(2)/2, which is 1/sqrt(2).
bool is_unit_root(const Expr &value)
{
    if (SymEngine::is_a_Number(*value) || !SymEngine::free_symbols(*value).empty()) {
        return false;
    }
    const auto square = SymEngine::pow(value, SymEngine::integer(2));
    const bool is_unit = SymEngine::is_a<SymEngine::Integer>(*square)
        || SymEngine::is_a<SymEngine::Integer>(*SymEngine::div(SymEngine::one, square));
    return is_unit && !SymEngine::could_extract_minus(*value);
}

void collect_school_rewrites(const SymEngine::Basic &expr, SymEngine::map_basic_basic &out)
{
    if (SymEngine::is_a<SymEngine::Pow>(expr)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(expr);
        long long outside = 1;
        long long inside = 1;
        if (SymEngine::eq(*power.get_exp(), *SymEngine::rational(1, 2))
            && split_square(power.get_base(), outside, inside)) {
            out[expr.rcp_from_this()] = SymEngine::mul(
                SymEngine::integer(outside),
                SymEngine::sqrt(SymEngine::integer(inside))
            );
        }
    }
    if (SymEngine::is_a<SymEngine::Log>(expr)) {
        long long base = 0;
        int exponent = 0;
        const auto arg = SymEngine::down_cast<const SymEngine::Log &>(expr).get_arg();
        if (perfect_power(arg, base, exponent)) {
            out[expr.rcp_from_this()] = SymEngine::mul(
                SymEngine::integer(exponent),
                SymEngine::log(SymEngine::integer(base))
            );
        } else if (is_unit_root(arg)) {
            out[expr.rcp_from_this()] = SymEngine::div(
                SymEngine::log(SymEngine::pow(arg, SymEngine::integer(2))), SymEngine::integer(2)
            );
        }
    }
    if (SymEngine::is_a<SymEngine::Pow>(expr) && SymEngine::free_symbols(expr).empty()) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(expr);
        if (SymEngine::eq(*power.get_base(), *SymEngine::E)
            && !SymEngine::atoms<SymEngine::Log>(*power.get_exp()).empty()) {
            out[expr.rcp_from_this()] = exponential_of(power.get_exp());
            return;
        }
    }
    for (const auto &arg : expr.get_args()) {
        collect_school_rewrites(*arg, out);
    }
}

} // namespace

// SymEngine keeps tan(1 + 2*(-1/2 + pi/4 + h)) and ((sqrt(5) + h)**2 - 5)**-1
// as written, so the series would not see that it is tan(pi/2 + 2*h), or that
// the denominator is 0 at h = 0.
Expr with_expanded_arguments(const Expr &expr)
{
    if (SymEngine::is_a_sub<SymEngine::OneArgFunction>(*expr)) {
        const auto &function = SymEngine::down_cast<const SymEngine::OneArgFunction &>(*expr);
        return function.create(SymEngine::expand(with_expanded_arguments(function.get_arg())));
    }
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*expr);
        return SymEngine::pow(
            SymEngine::expand(with_expanded_arguments(power.get_base())), with_expanded_arguments(power.get_exp())
        );
    }
    SymEngine::map_basic_basic children;
    for (const auto &arg : expr->get_args()) {
        const auto expanded = with_expanded_arguments(arg);
        if (!SymEngine::eq(*expanded, *arg)) {
            children[arg] = expanded;
        }
    }
    return children.empty() ? expr : SymEngine::subs(expr, children);
}

// SymEngine takes only perfect roots out of a square root and leaves the
// logarithm of a power alone, so `sqrt(72)`, `log(8)/log(2)`, `log(sqrt(2)/2)`
// and `exp(log(2))` stay as typed; schools write `6*sqrt(2)`, `3`,
// `-(1/2)*log(2)` and `2`.
Expr in_school_form(const Expr &expr)
{
    SymEngine::map_basic_basic rewrites;
    collect_school_rewrites(*expr, rewrites);
    return rewrites.empty() ? expr : SymEngine::subs(expr, rewrites);
}

namespace
{

bool has_trig(const SymEngine::Basic &expr)
{
    if (SymEngine::is_a_sub<SymEngine::TrigFunction>(expr) || SymEngine::is_a_sub<SymEngine::HyperbolicFunction>(expr)) {
        return true;
    }
    const auto args = expr.get_args();
    return std::any_of(args.begin(), args.end(), [](const Expr &arg) { return has_trig(*arg); });
}

Expr with_expanded_exponents(const Expr &expr)
{
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*expr);
        const auto base = with_expanded_exponents(power.get_base());
        const auto exponent = with_expanded_exponents(power.get_exp());
        return SymEngine::pow(base, SymEngine::eq(*base, *SymEngine::E) ? SymEngine::expand(exponent) : exponent);
    }
    SymEngine::map_basic_basic children;
    for (const auto &arg : expr->get_args()) {
        const auto expanded = with_expanded_exponents(arg);
        if (!SymEngine::eq(*expanded, *arg)) {
            children[arg] = expanded;
        }
    }
    return children.empty() ? expr : SymEngine::subs(expr, children);
}

bool reduces_to_zero(const Expr &expr)
{
    const auto value = SymEngine::expand(expr);
    return SymEngine::is_a_Number(*value) && SymEngine::down_cast<const SymEngine::Number &>(*value).is_zero();
}

// As complex exponentials, sin(x)**2 + cos(x)**2 - 1 is a polynomial in
// exp(I*x) that expand() reduces to 0. Exponents such as I*(x + y) must be
// expanded too, before and after, or exp(I*x)*exp(-I*(x + y)) never cancels.
bool trig_identity(const Expr &difference)
{
    if (!has_trig(*difference)) {
        return false;
    }
    try {
        Expr numerator;
        Expr denominator;
        SymEngine::as_numer_denom(
            with_expanded_exponents(SymEngine::rewrite_as_exp(difference)),
            SymEngine::outArg(numerator),
            SymEngine::outArg(denominator)
        );
        return reduces_to_zero(with_expanded_exponents(SymEngine::expand(numerator)));
    } catch (const SymEngine::SymEngineException &) {
        return false;
    }
}

const SymEngine::Integer &integer_at(const SymEngine::vec_basic &args, std::size_t index)
{
    return SymEngine::down_cast<const SymEngine::Integer &>(*args[index]);
}

Expr integer_function(const std::string &name, const SymEngine::vec_basic &args)
{
    const bool integers = std::all_of(args.begin(), args.end(), [](const Expr &arg) {
        return SymEngine::is_a<SymEngine::Integer>(*arg);
    });
    if (!integers) {
        return Expr();
    }
    if ((name == "gcd" || name == "lcm") && args.size() >= 2) {
        auto value = SymEngine::rcp_static_cast<const SymEngine::Integer>(args[0]);
        for (std::size_t i = 1; i < args.size(); ++i) {
            value = name == "gcd" ? SymEngine::gcd(*value, integer_at(args, i)) : SymEngine::lcm(*value, integer_at(args, i));
        }
        return value;
    }
    if (name == "factorial" && args.size() == 1) {
        const auto &n = integer_at(args, 0);
        if (n.is_negative()) {
            throw SymEngine::DomainError("factorial(n) needs n >= 0");
        }
        if (n.as_integer_class() > 1000) {
            throw SymEngine::NotImplementedError("factorial(n) is only computed for n <= 1000");
        }
        return SymEngine::factorial(static_cast<unsigned long>(n.as_int()));
    }
    if (name == "binomial" && args.size() == 2) {
        const auto &n = integer_at(args, 0);
        const auto &k = integer_at(args, 1);
        if (n.is_negative() || k.is_negative()) {
            throw SymEngine::DomainError("binomial(n, k) needs n >= 0 and k >= 0");
        }
        if (n.as_integer_class() > 1000) {
            throw SymEngine::NotImplementedError("binomial(n, k) is only computed for n <= 1000");
        }
        if (k.as_integer_class() > n.as_integer_class()) {
            return SymEngine::zero;
        }
        return SymEngine::binomial(n, static_cast<unsigned long>(k.as_int()));
    }
    return Expr();
}

double log10_of(const SymEngine::integer_class &value)
{
    const SymEngine::integer_class size = SymEngine::mp_abs(value);
    if (size <= 1) {
        return 0;
    }
    constexpr unsigned long max_bits = 1000;
    const auto bits = static_cast<unsigned long>(boost::multiprecision::msb(size));
    const auto dropped = bits > max_bits ? bits - max_bits : 0;
    const SymEngine::integer_class top = size >> dropped;
    return std::log10(SymEngine::mp_get_d(top)) + static_cast<double>(dropped) * std::log10(2.0);
}

double log10_of(const SymEngine::rational_class &value)
{
    return std::max(log10_of(SymEngine::get_num(value)), log10_of(SymEngine::get_den(value)));
}

double log10_of(const Expr &number)
{
    if (SymEngine::is_a<SymEngine::Integer>(*number)) {
        return log10_of(SymEngine::down_cast<const SymEngine::Integer &>(*number).as_integer_class());
    }
    if (SymEngine::is_a<SymEngine::Rational>(*number)) {
        return log10_of(SymEngine::down_cast<const SymEngine::Rational &>(*number).as_rational_class());
    }
    if (SymEngine::is_a<SymEngine::Complex>(*number)) {
        const auto &complex = SymEngine::down_cast<const SymEngine::Complex &>(*number);
        const auto real = log10_of(complex.real_part());
        const auto imaginary = log10_of(complex.imaginary_part());
        return complex.is_re_zero() ? imaginary : real + imaginary + std::log10(2.0);
    }
    return 0;
}

class BoundedSubs : public SymEngine::BaseVisitor<BoundedSubs, SymEngine::SubsVisitor>
{
public:
    using SymEngine::SubsVisitor::bvisit;

    explicit BoundedSubs(const SymEngine::map_basic_basic &values) : BaseVisitor(values) {}

    void bvisit(const SymEngine::Pow &power)
    {
        const auto base = apply(power.get_base());
        const auto exponent = apply(power.get_exp());
        check_power(base, exponent);
        if (const auto unit = power_of_unit(base, exponent); !unit.is_null()) {
            result_ = unit;
            return;
        }
        SymEngine::SubsVisitor::bvisit(power);
    }
};

Expr bounded_subs(const Expr &expr, const SymEngine::map_basic_basic &values)
{
    return BoundedSubs(values).apply(expr);
}

// SymEngine's parser reads factorial, binomial, gcd and lcm as undefined
// functions, so they are evaluated here once their arguments are integers.
Expr with_integer_functions(const Expr &expr)
{
    SymEngine::map_basic_basic children;
    for (const auto &arg : expr->get_args()) {
        const auto evaluated = with_integer_functions(arg);
        if (!SymEngine::eq(*evaluated, *arg)) {
            children[arg] = evaluated;
        }
    }
    const auto rebuilt = children.empty() ? expr : bounded_subs(expr, children);
    if (!SymEngine::is_a<SymEngine::FunctionSymbol>(*rebuilt)) {
        return rebuilt;
    }
    const auto value = integer_function(
        SymEngine::down_cast<const SymEngine::FunctionSymbol &>(*rebuilt).get_name(),
        rebuilt->get_args()
    );
    return value.is_null() ? rebuilt : value;
}

bool is_negative(const Expr &constant)
{
    if (SymEngine::is_a_Number(*constant)) {
        return SymEngine::down_cast<const SymEngine::Number &>(*constant).is_negative();
    }
    try {
        return SymEngine::free_symbols(*constant).empty() && SymEngine::eval_double(*constant) < 0;
    } catch (const SymEngine::SymEngineException &) {
        return false;
    }
}

void collect_real_values(
    const SymEngine::Basic &expr,
    const SymEngine::map_basic_basic &values,
    SymEngine::map_basic_basic &out
)
{
    if (SymEngine::is_a<SymEngine::Abs>(expr)) {
        const auto arg = substitute_real(SymEngine::down_cast<const SymEngine::Abs &>(expr).get_arg(), values);
        if (SymEngine::free_symbols(*arg).empty()) {
            try {
                const auto value = SymEngine::eval_double(*arg);
                if (std::isfinite(value)) {
                    out[expr.rcp_from_this()] = value < 0 ? SymEngine::neg(arg) : arg;
                    return;
                }
            } catch (const SymEngine::SymEngineException &) {
            }
        }
    }
    if (SymEngine::is_a<SymEngine::Pow>(expr)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(expr);
        const auto exponent = typed_exponent(power.get_exp());
        if (SymEngine::is_a<SymEngine::Rational>(*exponent)) {
            const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(*exponent);
            if (fraction.get_den()->as_integer_class() % 2 != 0) {
                const auto base = substitute_real(power.get_base(), values);
                if (is_negative(base)) {
                    const bool odd = fraction.get_num()->as_integer_class() % 2 != 0;
                    out[expr.rcp_from_this()] = SymEngine::mul(
                        odd ? SymEngine::minus_one : SymEngine::one,
                        SymEngine::pow(SymEngine::expand(SymEngine::neg(base)), power.get_exp())
                    );
                    return;
                }
            }
        }
    }
    for (const auto &arg : expr.get_args()) {
        collect_real_values(*arg, values, out);
    }
}

} // namespace

void StepTrace::add(
    const std::string &rule,
    const std::string &before,
    const std::string &after,
    bool force
)
{
    if (!force && same_text(before, after)) {
        return;
    }
    steps_.push_back(Step{rule, before, after, {}});
}

void StepTrace::operation(
    const std::string &rule,
    const std::string &before,
    const std::string &after,
    const std::string &operand
)
{
    steps_.push_back(Step{rule, before, after, operand});
}

void StepTrace::set_parts(std::size_t step, std::vector<std::size_t> parts)
{
    steps_.at(step).parts = std::move(parts);
}

void StepTrace::set_after(std::size_t step, std::string after)
{
    steps_.at(step).after = std::move(after);
}

void StepTrace::set_data(std::size_t step, boost::json::object data)
{
    steps_.at(step).data = std::move(data);
}

const boost::json::object &StepTrace::data(std::size_t step) const
{
    return steps_.at(step).data;
}

void StepTrace::set_context(std::size_t step, boost::json::object context)
{
    steps_.at(step).context = std::move(context);
}

void StepTrace::replace_text(const std::string &from, const std::string &to)
{
    for (auto &step : steps_) {
        for (auto *text : {&step.before, &step.after}) {
            for (auto at = text->find(from); at != std::string::npos; at = text->find(from, at + to.size())) {
                text->replace(at, from.size(), to);
            }
        }
    }
}

void StepTrace::append(const StepTrace &other)
{
    const auto offset = steps_.size();
    for (auto step : other.steps_) {
        for (auto &part : step.parts) {
            part += offset;
        }
        steps_.push_back(std::move(step));
    }
}

void StepTrace::truncate(std::size_t size)
{
    steps_.erase(steps_.begin() + static_cast<std::ptrdiff_t>(size), steps_.end());
}

void StepTrace::drop_repeated(std::size_t from)
{
    const auto is_same = [](const Step &a, const Step &b) {
        return a.rule == b.rule && a.before == b.before && a.after == b.after && a.operand == b.operand;
    };
    for (auto i = from; i < steps_.size(); ++i) {
        const auto rest = steps_.begin() + static_cast<std::ptrdiff_t>(i) + 1;
        steps_.erase(std::remove_if(rest, steps_.end(), [&](const auto &each) { return is_same(each, steps_[i]); }), steps_.end());
    }
}

std::size_t StepTrace::size() const
{
    return steps_.size();
}

void StepTrace::clear()
{
    steps_.clear();
}

bool StepTrace::has(const std::string &rule, std::size_t from) const
{
    return from < steps_.size()
        && std::any_of(steps_.begin() + static_cast<std::ptrdiff_t>(from), steps_.end(), [&](const auto &step) {
               return step.rule == rule;
           });
}

bool StepTrace::empty() const
{
    return steps_.empty();
}

std::string StepTrace::to_json() const
{
    boost::json::array steps;
    for (const auto &step : steps_) {
        boost::json::object entry;
        entry["before"] = step.before;
        entry["after"] = step.after;
        if (!step.context.empty()) {
            entry["context"] = step.context;
        }
        entry["rule"] = step.rule;
        if (!step.operand.empty()) {
            entry["operand"] = step.operand;
        }
        if (!step.parts.empty()) {
            boost::json::array parts;
            for (const auto part : step.parts) {
                parts.push_back(part);
            }
            entry["parts"] = std::move(parts);
        }
        if (!step.data.empty()) {
            entry["data"] = step.data;
        }
        steps.push_back(std::move(entry));
    }
    return boost::json::serialize(steps);
}

Expr power_of_unit(const Expr &base, const Expr &exponent)
{
    const bool is_unit = SymEngine::eq(*base, *SymEngine::one) || SymEngine::eq(*base, *SymEngine::minus_one)
        || SymEngine::eq(*base, *SymEngine::I) || SymEngine::eq(*base, *SymEngine::neg(SymEngine::I));
    if (!is_unit || !SymEngine::is_a<SymEngine::Integer>(*exponent)) {
        return Expr();
    }
    const SymEngine::integer_class turns = SymEngine::down_cast<const SymEngine::Integer &>(*exponent).as_integer_class() % 4;
    return SymEngine::pow(base, SymEngine::integer(turns));
}

void check_power(const Expr &base, const Expr &exponent)
{
    constexpr double max_digits = 100000;
    const bool is_whole = SymEngine::is_a<SymEngine::Integer>(*exponent);
    if (!is_whole && !SymEngine::is_a<SymEngine::Rational>(*exponent)) {
        return;
    }
    if (is_whole && SymEngine::is_a<SymEngine::Pow>(*base)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*base);
        check_power(power.get_base(), SymEngine::mul(power.get_exp(), exponent));
    } else if (SymEngine::is_a<SymEngine::Mul>(*base)) {
        for (const auto &factor : base->get_args()) {
            check_power(factor, exponent);
        }
    } else if (const auto digits = log10_of(base); digits > 0 && digits * std::abs(SymEngine::eval_double(*exponent)) >= max_digits) {
        throw SymEngine::NotImplementedError("a power is only computed up to 100000 digits");
    }
}

// SymEngine takes the principal complex root, so (-8)**(1/3) would be
// 1 + I*sqrt(3); a school calculator, and every course before complex
// numbers, means the real root -2.
Expr substitute_real(const Expr &expr, const SymEngine::map_basic_basic &values)
{
    auto replacements = values;
    collect_real_values(*expr, values, replacements);
    return with_integer_functions(replacements.empty() ? expr : bounded_subs(expr, replacements));
}

// Whatever reads an expression calls itself for what is inside, and also for what is
// to the left of an operator: 3000 nested sines or a sum of 3000 terms are more than
// the 512 KB of stack of a thread hold. A power of a power of a power is nested too.
void check_nesting(const std::string &text)
{
    constexpr std::size_t max_depth = 100;
    constexpr std::size_t max_operations = 1000;
    std::vector<std::pair<std::size_t, std::size_t>> outside;
    std::size_t depth = 0;
    std::size_t operations = 0;
    bool is_after_value = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = text[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            continue;
        }
        const bool is_power = c == '^' || c == '@' || text.compare(i, 2, "**") == 0;
        if (c == '(') {
            outside.push_back({depth++, operations});
        } else if (c == ')' && !outside.empty()) {
            std::tie(depth, operations) = outside.back();
            outside.pop_back();
        } else if (is_power || (std::strchr("+-*/,", c) != nullptr && !is_after_value)) {
            i += c == '*' ? 1 : 0;
            ++depth;
        } else if (std::strchr("+-*/,", c) != nullptr) {
            depth = outside.empty() ? 0 : outside.back().first + 1;
            ++operations;
        }
        is_after_value = c == ')' || (c != '(' && !is_power && std::strchr("+-*/,", c) == nullptr);
        if (depth > max_depth) {
            throw SymEngine::NotImplementedError("an expression can only be nested 100 levels deep");
        }
        if (operations > max_operations) {
            throw SymEngine::NotImplementedError("an expression can only have 1000 operations in a row");
        }
    }
}

Expr parse(const std::string &text)
{
    check_nesting(text);
    return substitute_real(SymEngine::parse(text), {});
}

std::string str(const Expr &expr)
{
    SchoolPrinter printer;
    return printer.apply(in_school_form(expr));
}

// Add::get_args follows a hash table, whose order changes with the standard
// library; this is the order the terms are printed in.
std::vector<Expr> printed_terms(const Expr &sum)
{
    const auto &add = SymEngine::down_cast<const SymEngine::Add &>(*sum);
    const auto before = [](const Expr &a, const Expr &b) { return !a->__eq__(*b) && a->__cmp__(*b) == -1; };
    std::vector<Expr> keys;
    for (const auto &term : add.get_dict()) {
        keys.push_back(term.first);
    }
    std::sort(keys.begin(), keys.end(), before);
    std::vector<Expr> terms;
    if (!add.get_coef()->is_zero()) {
        terms.push_back(add.get_coef());
    }
    for (const auto &key : keys) {
        terms.push_back(SymEngine::mul(add.get_dict().at(key), key));
    }
    return terms;
}

Expr distributed(const Expr &number, const Expr &sum)
{
    if (!SymEngine::is_a_Number(*number) || !SymEngine::is_a<SymEngine::Add>(*sum)) {
        return SymEngine::mul(number, sum);
    }
    Expr out = SymEngine::zero;
    for (const auto &term : sum->get_args()) {
        out = SymEngine::add(out, SymEngine::mul(number, term));
    }
    return out;
}

bool perfect_power(const Expr &value, long long &base, int &exponent)
{
    if (!SymEngine::is_a<SymEngine::Integer>(*value)) {
        return false;
    }
    const auto &integer = SymEngine::down_cast<const SymEngine::Integer &>(*value);
    if (integer.as_integer_class() <= 3 || integer.as_integer_class() >= 1000000000) {
        return false;
    }
    const long long n = integer.as_int();
    for (int k = 30; k >= 2; --k) {
        const auto estimate = std::llround(std::pow(static_cast<double>(n), 1.0 / k));
        for (const auto candidate : {estimate - 1, estimate, estimate + 1}) {
            if (candidate < 2) {
                continue;
            }
            long long product = 1;
            for (int i = 0; i < k && product <= n; ++i) {
                product *= candidate;
            }
            if (product == n) {
                base = candidate;
                exponent = k;
                return true;
            }
        }
    }
    return false;
}

bool split_square(const Expr &radicand, long long &outside, long long &inside)
{
    if (!SymEngine::is_a<SymEngine::Integer>(*radicand)) {
        return false;
    }
    const auto &value = SymEngine::down_cast<const SymEngine::Integer &>(*radicand);
    if (value.as_integer_class() <= 1 || value.as_integer_class() >= 1000000000) {
        return false;
    }
    outside = 1;
    inside = value.as_int();
    for (long long d = 2; d * d <= inside; ++d) {
        while (inside % (d * d) == 0) {
            inside /= d * d;
            outside *= d;
        }
    }
    return outside > 1;
}

std::string canonical(const std::string &expression)
{
    return str(mathsdk::parse(expression));
}

bool same_text(const std::string &a, const std::string &b)
{
    return without_spaces(a) == without_spaces(b);
}

namespace
{

// Whether bounds of the value at one point show that it is not 0 everywhere.
bool is_apart_from_zero(const Expr &difference)
{
    SymEngine::map_basic_basic point;
    long numerator = 9;
    for (const auto &symbol : SymEngine::free_symbols(*difference)) {
        point[symbol] = SymEngine::rational(numerator, 7);
        numerator += 2;
    }
    try {
        return !interval_of(SymEngine::subs(difference, point)).has_zero();
    } catch (const std::exception &) {
        return false;
    }
}

} // namespace

bool equivalent(const Expr &a, const Expr &b)
{
    if (SymEngine::eq(*a, *b)) {
        return true;
    }
    const auto difference = SymEngine::sub(a, b);
    if (is_apart_from_zero(difference)) {
        return false;
    }
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(difference, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    return reduces_to_zero(in_school_form(numerator)) || trig_identity(in_school_form(difference));
}

bool is_atom(const std::string &text)
{
    if (text.empty()) {
        return false;
    }
    bool plain = true;
    for (const auto c : text) {
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '.') {
            plain = false;
            break;
        }
    }
    if (plain) {
        return true;
    }

    // A single call such as `sin(x + 1)` binds as tightly as a symbol.
    const auto open = text.find('(');
    if (open == std::string::npos || open == 0 || text.back() != ')') {
        return false;
    }
    for (std::size_t i = 0; i < open; ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (!std::isalnum(c) && c != '_') {
            return false;
        }
    }
    int depth = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        if (text[i] == '(') {
            ++depth;
        } else if (text[i] == ')' && --depth == 0 && i != text.size() - 1) {
            return false;
        }
    }
    return depth == 0;
}

std::string wrap(const std::string &text)
{
    return is_atom(text) ? text : "(" + text + ")";
}

std::string replace_symbol(
    const std::string &text,
    const std::string &name,
    const std::string &value
)
{
    const auto wrapped = wrap(value);
    const auto is_letter = [&](std::size_t at) {
        const auto c = at < text.size() ? static_cast<unsigned char>(text[at]) : ' ';
        return c >= 0x80 || c == '_' || std::isalnum(c);
    };
    std::string out;
    std::size_t from = 0;
    for (auto at = text.find(name); at != std::string::npos; at = text.find(name, at + name.size())) {
        if (!is_letter(at - 1) && !is_letter(at + name.size())) {
            out += text.substr(from, at - from) + wrapped;
            from = at + name.size();
        }
    }
    out += text.substr(from);
    const auto twice = "(" + wrapped + ")";
    for (auto at = out.find(twice); !is_atom(value) && at != std::string::npos; at = out.find(twice)) {
        out.replace(at, twice.size(), wrapped);
    }
    return out;
}

std::string matrix_str(const SymEngine::DenseMatrix &matrix)
{
    std::string out = "Matrix([";
    for (unsigned i = 0; i < matrix.nrows(); ++i) {
        out += i == 0 ? "[" : ", [";
        for (unsigned j = 0; j < matrix.ncols(); ++j) {
            if (j != 0) {
                out += ", ";
            }
            out += str(matrix.get(i, j));
        }
        out += "]";
    }
    return out + "])";
}

std::string derivative_str(const Expr &f, const Var &x)
{
    return "Derivative(" + str(f) + ", " + x->get_name() + ")";
}

namespace
{

// Where the inside of an abs is not zero at x = 0, abs is the inside or its
// opposite.
Expr with_signs_at_zero(const Expr &f, const Var &x)
{
    SymEngine::map_basic_basic simpler;
    for (const auto &arg : f->get_args()) {
        const auto each = with_signs_at_zero(arg, x);
        if (!SymEngine::eq(*each, *arg)) {
            simpler[arg] = each;
        }
    }
    const auto inside = simpler.empty() ? f : SymEngine::subs(f, simpler);
    if (!SymEngine::is_a<SymEngine::Abs>(*inside) || !SymEngine::has_symbol(*inside, *x)) {
        return inside;
    }
    const auto arg = SymEngine::down_cast<const SymEngine::Abs &>(*inside).get_arg();
    const auto at_zero = SymEngine::expand(SymEngine::subs(arg, {{x, SymEngine::zero}}));
    if (SymEngine::eq(*at_zero, *SymEngine::zero)) {
        return inside;
    }
    if (!SymEngine::free_symbols(*at_zero).empty() || !is_finite_value(at_zero)) {
        throw SymEngine::NotImplementedError("the sign inside an absolute value is unknown");
    }
    const auto value = SymEngine::eval_complex_double(*at_zero);
    if (std::abs(value.real()) < 1e-9 || std::abs(value.imag()) > 1e-12 * std::abs(value.real())) {
        throw SymEngine::NotImplementedError("the sign inside an absolute value is unknown");
    }
    return value.real() > 0 ? arg : SymEngine::expand(SymEngine::neg(arg));
}

template <typename... T>
bool is_any_of(const Expr &f)
{
    return (SymEngine::is_a<T>(*f) || ...);
}

// SymEngine expands most functions by differentiating, and takes one for a
// constant when replacing x gives the same object back, not an equal one. It
// always copies f(1), max(a, 2) and gamma(2*a), and expands them forever.
bool expands_forever(const Expr &f, const Var &x)
{
    const auto args = f->get_args();
    if (std::any_of(args.begin(), args.end(), [&](const Expr &arg) { return expands_forever(arg, x); })) {
        return true;
    }
    const bool has_own_series = is_any_of<
        SymEngine::Sin, SymEngine::Cos, SymEngine::Tan, SymEngine::Cot, SymEngine::Csc, SymEngine::Sec,
        SymEngine::ASin, SymEngine::ACos, SymEngine::ATan, SymEngine::Sinh, SymEngine::Cosh, SymEngine::Tanh,
        SymEngine::ASinh, SymEngine::ATanh, SymEngine::Log, SymEngine::LambertW>(f);
    if (has_own_series || !SymEngine::is_a_sub<SymEngine::Function>(*f)) {
        return false;
    }
    const SymEngine::map_basic_basic at_zero{{x, SymEngine::zero}};
    try {
        const auto constant = f->subs(at_zero);
        return SymEngine::is_a_sub<SymEngine::Function>(*constant) && constant->subs(at_zero) != constant;
    } catch (const SymEngine::SymEngineException &) {
        return false;
    }
}

bool has_pole_at_zero(const Expr &f, const Var &x)
{
    const auto args = f->get_args();
    return std::any_of(args.begin(), args.end(), [&](const Expr &arg) { return has_pole_at_zero(arg, x); })
        || !is_finite_value(SymEngine::subs(f, {{x, SymEngine::zero}}));
}

} // namespace

SymEngine::RCP<const SymEngine::UnivariateSeries> series_at_zero(const Expr &f, const Var &x, unsigned precision)
{
    const auto signed_f = with_signs_at_zero(f, x);
    if (expands_forever(signed_f, x)) {
        throw SymEngine::NotImplementedError("a function in the expression has no known series");
    }
    // The first coefficient of (x + 2)**(9**9) is 2**(9**9), which SymEngine
    // multiplies out without the limit that a power has.
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*signed_f)) {
        const auto args = power->get_args();
        if (SymEngine::is_a_Number(*args.back()) && !has_pole_at_zero(args.front(), x)) {
            check_power(SymEngine::subs(args.front(), {{x, SymEngine::zero}}), args.back());
        }
    }
    constexpr const char *no_expansion = "no expansion in whole powers was found";
    try {
        return SymEngine::UnivariateSeries::series(signed_f, x->get_name(), precision);
    } catch (const SymEngine::DivisionByZeroError &) {
        // sqrt(x)/sqrt(x**2) stops here or at the root of x, one or the other each time.
        throw SymEngine::NotImplementedError(no_expansion);
    } catch (const SymEngine::NotImplementedError &) {
        throw SymEngine::NotImplementedError(no_expansion);
    }
}

// Dividing by x**k takes terms away from the end of the expansion or leaves wrong
// ones there, and SymEngine expands atan(1/x) as if 1/x were 0 at 0.
SymEngine::RCP<const SymEngine::UnivariateSeries> checked_series(const Expr &f, const Var &x, int order)
{
    constexpr int max_extra = 32;
    SymEngine::map_basic_basic samples;
    long sample = 2;
    for (const auto &letter : SymEngine::free_symbols(*f)) {
        if (!SymEngine::eq(*letter, *x)) {
            samples[letter] = SymEngine::rational(++sample, 7);
        }
    }
    const auto exact = without_decimals(f);
    const auto known = SymEngine::subs(exact, samples);
    for (int extra = 0; extra <= max_extra;) {
        const auto precision = static_cast<unsigned>(order + 1 + extra);
        const auto series = series_at_zero(exact, x, precision);
        Expr sum = SymEngine::zero;
        int lowest = 0;
        for (const auto &[exponent, coefficient] : series->as_dict()) {
            if (exponent < order) {
                sum = SymEngine::add(sum, SymEngine::mul(coefficient, SymEngine::pow(x, SymEngine::integer(exponent))));
                lowest = std::min(lowest, exponent);
            }
        }
        const auto agrees = is_expansion(known, SymEngine::subs(sum, samples), x, order, extra - lowest);
        if (agrees ? *agrees : !has_pole_at_zero(exact, x)) {
            return SymEngine::eq(*exact, *f) ? series : series_at_zero(f, x, precision);
        }
        if (!agrees) {
            break;
        }
        extra = extra == 0 ? std::max(2, -lowest) : 2 * extra;
    }
    throw SymEngine::NotImplementedError("no expansion in powers could be confirmed next to the point");
}

void check_coefficient(const Expr &coefficient)
{
    if (!SymEngine::atoms<SymEngine::Derivative, SymEngine::Subs>(*coefficient).empty()) {
        throw SymEngine::NotImplementedError("a function in the expression has no known derivative");
    }
    if (!is_finite_value(coefficient)) {
        throw SymEngine::NotImplementedError("no expansion in whole powers was found");
    }
}

std::string integral_str(const Expr &f, const Var &x)
{
    return "Integral(" + str(f) + ", " + x->get_name() + ")";
}

std::string roots_str(const Var &x, const std::vector<Expr> &roots)
{
    if (roots.empty()) {
        return "EmptySet";
    }
    std::string out;
    for (const auto &root : roots) {
        if (!out.empty()) {
            out += ", ";
        }
        out += x->get_name() + " = " + str(root);
    }
    return out;
}

} // namespace mathsdk
