#include "steps.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <regex>

#ifndef BOOST_ALL_NO_LIB
#define BOOST_ALL_NO_LIB
#endif
#include <boost/json.hpp>

#include <symengine/add.h>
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

// SymEngine writes sums constant first (`-4 + 15*x`); a polynomial reads
// highest power first and constant last (`15*x - 4`), as written by hand.
// Any other sum keeps SymEngine's order, so `1 - 2*sqrt(2)` stays as is.
class SchoolPrinter : public SymEngine::BaseVisitor<SchoolPrinter, SymEngine::StrPrinter>
{
public:
    using SymEngine::StrPrinter::bvisit;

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
};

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
        if (perfect_power(SymEngine::down_cast<const SymEngine::Log &>(expr).get_arg(), base, exponent)) {
            out[expr.rcp_from_this()] = SymEngine::mul(
                SymEngine::integer(exponent),
                SymEngine::log(SymEngine::integer(base))
            );
        }
    }
    for (const auto &arg : expr.get_args()) {
        collect_school_rewrites(*arg, out);
    }
}

// SymEngine takes only perfect roots out of a square root and leaves the
// logarithm of a power alone, so `sqrt(72)` and `log(8)/log(2)` stay as
// typed; schools write `6*sqrt(2)` and `3`.
Expr in_school_form(const Expr &expr)
{
    SymEngine::map_basic_basic rewrites;
    collect_school_rewrites(*expr, rewrites);
    return rewrites.empty() ? expr : SymEngine::subs(expr, rewrites);
}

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
    const auto rebuilt = children.empty() ? expr : SymEngine::subs(expr, children);
    if (!SymEngine::is_a<SymEngine::FunctionSymbol>(*rebuilt)) {
        return rebuilt;
    }
    const auto value = integer_function(
        SymEngine::down_cast<const SymEngine::FunctionSymbol &>(*rebuilt).get_name(),
        rebuilt->get_args()
    );
    return value.is_null() ? rebuilt : value;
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
        const auto exponent = power.get_exp();
        if (SymEngine::is_a<SymEngine::Rational>(*exponent)) {
            const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(*exponent);
            if (fraction.get_den()->as_integer_class() % 2 != 0) {
                const auto base = substitute_real(power.get_base(), values);
                if (SymEngine::is_a_Number(*base)
                    && SymEngine::down_cast<const SymEngine::Number &>(*base).is_negative()) {
                    const bool odd = fraction.get_num()->as_integer_class() % 2 != 0;
                    out[expr.rcp_from_this()] = SymEngine::mul(
                        odd ? SymEngine::minus_one : SymEngine::one,
                        SymEngine::pow(SymEngine::neg(base), exponent)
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

void StepTrace::set_data(std::size_t step, boost::json::object data)
{
    steps_.at(step).data = std::move(data);
}

void StepTrace::set_context(std::size_t step, boost::json::object context)
{
    steps_.at(step).context = std::move(context);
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

std::size_t StepTrace::size() const
{
    return steps_.size();
}

void StepTrace::clear()
{
    steps_.clear();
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

// SymEngine takes the principal complex root, so (-8)**(1/3) would be
// 1 + I*sqrt(3); a school calculator, and every course before complex
// numbers, means the real root -2.
Expr substitute_real(const Expr &expr, const SymEngine::map_basic_basic &values)
{
    auto replacements = values;
    collect_real_values(*expr, values, replacements);
    return with_integer_functions(replacements.empty() ? expr : SymEngine::subs(expr, replacements));
}

Expr parse(const std::string &text)
{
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

bool equivalent(const Expr &a, const Expr &b)
{
    const auto difference = SymEngine::sub(a, b);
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
    const std::regex word("\\b" + name + "\\b");
    return std::regex_replace(text, word, wrap(value));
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
