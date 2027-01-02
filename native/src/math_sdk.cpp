#include "mathsdk/math_sdk.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>


#ifndef BOOST_ALL_NO_LIB
#define BOOST_ALL_NO_LIB
#endif
#include <boost/json/src.hpp>
#include <boost/math/quadrature/gauss_kronrod.hpp>
#include <boost/math/quadrature/tanh_sinh.hpp>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/infinity.h>
#include <symengine/matrix.h>
#include <symengine/mul.h>
#include <symengine/parser.h>
#include <symengine/real_double.h>
#include <symengine/series_generic.h>
#include <symengine/sets.h>
#include <symengine/solve.h>
#include <symengine/subs.h>
#include <symengine/symbol.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

#include "interval.h"
#include "nonlinear_systems.h"
#include "parametric_equations.h"
#include "steps.h"
#include "symbolic_integral.h"

#ifndef MATHSDK_VERSION
#define MATHSDK_VERSION "0.1.0"
#endif

namespace
{

using mathsdk::StepTrace;

char *copy_string(const char *value) noexcept
{
    const auto size = std::strlen(value);
    auto *copy = static_cast<char *>(std::malloc(size + 1));
    if (copy == nullptr) {
        return nullptr;
    }

    std::memcpy(copy, value, size + 1);
    return copy;
}

bool is_blank(const char *value) noexcept
{
    if (value == nullptr) {
        return true;
    }

    for (const auto *cursor = value; *cursor != '\0'; ++cursor) {
        if (!std::isspace(static_cast<unsigned char>(*cursor))) {
            return false;
        }
    }
    return true;
}

MathSdkStatus write_error(
    MathSdkStatus status,
    const char *message,
    char **out_error
) noexcept
{
    *out_error = copy_string(message);
    return *out_error == nullptr ? MATHSDK_STATUS_INTERNAL_ERROR : status;
}

MathSdkStatus map_symengine_status(symengine_exceptions_t status) noexcept
{
    switch (status) {
    case SYMENGINE_PARSE_ERROR:
        return MATHSDK_STATUS_PARSE_ERROR;
    case SYMENGINE_DIV_BY_ZERO:
        return MATHSDK_STATUS_DIVISION_BY_ZERO;
    case SYMENGINE_DOMAIN_ERROR:
        return MATHSDK_STATUS_DOMAIN_ERROR;
    case SYMENGINE_NOT_IMPLEMENTED:
        return MATHSDK_STATUS_NOT_IMPLEMENTED;
    default:
        return MATHSDK_STATUS_INTERNAL_ERROR;
    }
}

// Records how `after` was reached from `before`. A detailed trace that
// fails or comes out empty falls back to a single step, so a successful
// computation never loses its result to its explanation.
template <class Detail>
void explain(
    StepTrace *trace,
    const char *rule,
    const std::string &before,
    const std::string &after,
    Detail &&detail
) noexcept
{
    if (trace == nullptr) {
        return;
    }
    try {
        detail(*trace);
    } catch (...) {
        trace->clear();
    }
    if (trace->empty()) {
        try {
            trace->add(mathsdk::same_text(before, after) ? "identity" : rule, before, after, true);
        } catch (...) {
        }
    }
}

// The steps of a chosen method, which has no single step to fall back to.
template <class Detail>
void explain_by_method(StepTrace *trace, Detail &&detail)
{
    try {
        detail(*trace);
    } catch (const SymEngine::NotImplementedError &) {
        throw;
    } catch (const std::exception &) {
        throw SymEngine::NotImplementedError("the method does not lead to the result");
    }
}

// Runs `compute` with a fresh trace and returns that trace in `out_steps`
// alongside the result `compute` wrote. A computation that fails but leaves
// steps, as an integral that diverges does, returns them with its error.
template <class Compute>
MathSdkStatus with_steps(
    char **out_result,
    char **out_steps,
    char **out_error,
    Compute &&compute
) noexcept
{
    if (out_result == nullptr || out_steps == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }
    *out_steps = nullptr;

    try {
        StepTrace trace;
        const auto status = compute(&trace);
        if (status != MATHSDK_STATUS_OK) {
            if (status == MATHSDK_STATUS_DOMAIN_ERROR && !trace.empty()) {
                *out_steps = copy_string(trace.to_json().c_str());
            }
            return status;
        }
        const auto json = trace.to_json();
        *out_steps = copy_string(json.c_str());
    } catch (...) {
    }
    if (*out_steps == nullptr) {
        std::free(*out_result);
        *out_result = nullptr;
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unable to allocate result", out_error);
    }
    return MATHSDK_STATUS_OK;
}

MathSdkStatus write_result(const std::string &result, char **out_result, char **out_error) noexcept
{
    *out_result = copy_string(result.c_str());
    return *out_result == nullptr
        ? write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unable to allocate result", out_error)
        : MATHSDK_STATUS_OK;
}

MathSdkStatus symengine_canonicalize(
    const char *expression,
    std::string &out_canonical,
    char **out_error
) noexcept
{
    try {
        out_canonical = mathsdk::str(mathsdk::parse(expression));
        return MATHSDK_STATUS_OK;
    } catch (SymEngine::SymEngineException &error) {
        return write_error(
            map_symengine_status(error.error_code()),
            error.what(),
            out_error
        );
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(
            MATHSDK_STATUS_INTERNAL_ERROR,
            "Unknown native error",
            out_error
        );
    }
}

std::vector<std::string> split(const std::string &text, char delimiter)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto pos = text.find(delimiter, start);
        const auto end = pos == std::string::npos ? text.size() : pos;
        parts.push_back(text.substr(start, end - start));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return parts;
}

bool is_linear(const SymEngine::RCP<const SymEngine::Basic> &equation, const SymEngine::vec_sym &symbols)
{
    for (const auto &symbol : symbols) {
        const auto slope = SymEngine::diff(equation, symbol);
        for (const auto &other : symbols) {
            if (SymEngine::has_symbol(*slope, *other)) {
                return false;
            }
        }
    }
    return true;
}

SymEngine::RCP<const SymEngine::Basic> parse_zero_form(const std::string &equation)
{
    const auto eq_pos = equation.find('=');
    const auto lhs_str = equation.substr(0, eq_pos);
    const auto rhs_str = eq_pos == std::string::npos
        ? std::string("0")
        : equation.substr(eq_pos + 1);
    return SymEngine::sub(mathsdk::parse(lhs_str), mathsdk::parse(rhs_str));
}

unsigned parse_dimension(const std::string &text)
{
    try {
        return static_cast<unsigned>(std::stoul(text));
    } catch (const std::invalid_argument &) {
        throw std::invalid_argument("rows and cols must be numbers, got \"" + text + "\"");
    } catch (const std::out_of_range &) {
        throw std::invalid_argument("rows/cols value out of range: \"" + text + "\"");
    }
}

SymEngine::DenseMatrix parse_matrix(const std::string &text)
{
    const auto parts = split(text, ';');
    if (parts.size() != 3) {
        throw std::invalid_argument(
            "matrix must be \"rows;cols;v0,v1,...,vN\""
        );
    }
    const auto rows = parse_dimension(parts[0]);
    const auto cols = parse_dimension(parts[1]);
    if (rows == 0 || cols == 0) {
        throw std::invalid_argument("rows and cols must be positive");
    }

    SymEngine::vec_basic values;
    for (const auto &value : split(parts[2], ',')) {
        values.push_back(mathsdk::parse(value));
    }
    if (values.size() != static_cast<std::size_t>(rows) * cols) {
        throw std::invalid_argument("value count does not match rows*cols");
    }

    return SymEngine::DenseMatrix(rows, cols, values);
}

std::string serialize_matrix(const SymEngine::DenseMatrix &matrix)
{
    std::string result = std::to_string(matrix.nrows()) + ";"
        + std::to_string(matrix.ncols()) + ";";
    for (unsigned i = 0; i < matrix.nrows(); ++i) {
        for (unsigned j = 0; j < matrix.ncols(); ++j) {
            if (i != 0 || j != 0) {
                result += ",";
            }
            result += mathsdk::str(matrix.get(i, j));
        }
    }
    return result;
}

MathSdkStatus compute_evaluate(
    const char *expression,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "Expression cannot be empty",
            out_error
        );
    }

    std::string canonical;
    const auto status = symengine_canonicalize(expression, canonical, out_error);
    if (status != MATHSDK_STATUS_OK) {
        return status;
    }

    try {
        const auto parsed = mathsdk::parse(expression);
        const auto simple = mathsdk::without_factorial_quotients(parsed);
        if (!SymEngine::eq(*simple, *parsed)) {
            const auto result = mathsdk::str(simple);
            explain(trace, "simplify", canonical, result, [&](StepTrace &steps) {
                mathsdk::trace_factorial_quotients(parsed, result, steps);
            });
            return write_result(result, out_result, out_error);
        }
    } catch (...) {
        // The expression as it is.
    }

    explain(trace, "simplify", expression, canonical, [&](StepTrace &steps) {
        mathsdk::trace_evaluation(expression, canonical, steps);
    });
    return write_result(canonical, out_result, out_error);
}

MathSdkStatus compute_substitute(
    const char *expression,
    const char *variable,
    const char *value,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable) || is_blank(value)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression, variable, and value are all required",
            out_error
        );
    }

    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto parsed_value = mathsdk::parse(value);

        const SymEngine::map_basic_basic replacement{{parsed_var, parsed_value}};
        auto substituted = mathsdk::substitute_real(parsed_expr, replacement);
        auto typed = mathsdk::str(parsed_expr);
        // sqrt(1/x) is read as 1/sqrt(x), which for x = -1 is -I instead of I.
        if (SymEngine::free_symbols(*substituted).empty() && !SymEngine::atoms<SymEngine::Complex>(*substituted).empty()) {
            const auto read = mathsdk::parse(mathsdk::replace_symbol(expression, mathsdk::str(parsed_var), mathsdk::str(parsed_value)));
            if (SymEngine::free_symbols(*read).empty() && !SymEngine::eq(*read, *substituted)) {
                substituted = read;
                typed = expression;
            }
        }

        const auto result = mathsdk::str(substituted);
        explain(trace, "substitute", typed, result, [&](StepTrace &steps) {
            const auto replaced = mathsdk::replace_symbol(typed, mathsdk::str(parsed_var), mathsdk::str(parsed_value));
            steps.add("substitute", typed, replaced, true);
            mathsdk::trace_evaluation(replaced, result, steps);
        });
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_implicit_derivative(
    const char *equation,
    const char *variable,
    const char *dependent,
    int order,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equation) || is_blank(variable) || is_blank(dependent)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equation, variable and dependent are required",
            out_error
        );
    }
    if (order < 1 || order > 2) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "order must be 1 or 2", out_error);
    }
    const std::string text(equation);
    if (std::count(text.begin(), text.end(), '=') != 1 || text.find_first_of("<>!;") != std::string::npos) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "an equation with one = is required, e.g. \"x**2 + y**2 = 1\"",
            out_error
        );
    }

    try {
        const auto x = mathsdk::parse(variable);
        const auto y = mathsdk::parse(dependent);
        if (!SymEngine::is_a<SymEngine::Symbol>(*x) || !SymEngine::is_a<SymEngine::Symbol>(*y) || SymEngine::eq(*x, *y)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable and dependent must be two different symbols, e.g. \"x\" and \"y\"",
                out_error
            );
        }
        const auto result = mathsdk::implicit_derivative(
            text,
            SymEngine::rcp_static_cast<const SymEngine::Symbol>(x),
            SymEngine::rcp_static_cast<const SymEngine::Symbol>(y),
            order,
            trace
        );
        explain(trace, "differentiate", text, result, [](StepTrace &) {});
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_derivative(
    const char *expression,
    const char *variable,
    int order,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression and variable are required",
            out_error
        );
    }
    if (order < 1 || order > 10) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "order must be between 1 and 10",
            out_error
        );
    }

    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        auto derived = parsed_expr;
        for (int i = 0; i < order; ++i) {
            derived = mathsdk::derivative_of(derived, symbol);
        }

        const auto result = mathsdk::str(derived);
        explain(
            trace,
            "differentiate",
            mathsdk::derivative_str(parsed_expr, symbol),
            result,
            [&](StepTrace &steps) { mathsdk::trace_derivative(parsed_expr, symbol, order, steps); }
        );
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

std::string roots_json(const std::vector<mathsdk::Expr> &roots)
{
    boost::json::array json_roots;
    for (const auto &root : roots) {
        json_roots.push_back(boost::json::string(mathsdk::str(root)));
    }
    return boost::json::serialize(json_roots);
}

} // namespace

void mathsdk::trace_cancelled_domain(const std::string &equation, const Var &x, StepTrace &steps)
{
    const auto domain = typed_domain(equation, {x});
    for (const auto &[rule, expressions, relation] : {
             std::tuple{"root_domain", &domain.radicands, " >= 0"},
             std::tuple{"domain_restriction", &domain.logarithms, " > 0"},
             std::tuple{"domain_restriction", &domain.poles, " != 0"},
         }) {
        std::string conditions;
        for (const auto &each : SymEngine::set_basic(expressions->begin(), expressions->end())) {
            if (SymEngine::has_symbol(*each, *x)) {
                conditions += (conditions.empty() ? "" : ", ") + str(each) + relation;
            }
        }
        if (!conditions.empty()) {
            steps.add(rule, equation, conditions, true);
        }
    }
}

namespace
{

constexpr const char *depends_on_letters =
    "the solutions depend on the values of the letters; math_sdk_solve_parametric gives the conditions of each one";

// Without the roots where something typed has no value, even if it was
// cancelled while parsing: x*(2**x - 1)/x = 0 has none.
std::vector<mathsdk::Expr> defined_roots(
    const std::vector<mathsdk::Expr> &roots,
    const std::string &equation,
    const mathsdk::Expr &denominator,
    const mathsdk::Var &x
)
{
    auto domain = mathsdk::typed_domain(equation, {x});
    domain.denominators.push_back(denominator);
    domain.denominators.insert(domain.denominators.end(), domain.poles.begin(), domain.poles.end());
    const auto depends_on_x = [&](const auto &each) { return SymEngine::has_symbol(*each, *x); };
    const bool is_real = std::any_of(domain.real.begin(), domain.real.end(), depends_on_x);
    const bool is_checked = is_real || std::any_of(domain.others.begin(), domain.others.end(), depends_on_x);
    auto ranges = domain;
    ranges.denominators.clear();
    ranges.poles.clear();
    SymEngine::set_basic letters;
    for (const auto *part : {&domain.real, &domain.others}) {
        for (const auto &each : *part) {
            const auto symbols = SymEngine::free_symbols(*each);
            letters.insert(symbols.begin(), symbols.end());
        }
    }
    letters.erase(x);
    std::vector<mathsdk::Expr> valid;
    std::copy_if(roots.begin(), roots.end(), std::back_inserter(valid), [&](const auto &root) {
        const SymEngine::map_basic_basic at{{x, root}};
        const bool divides_by_zero = std::any_of(
            domain.denominators.begin(), domain.denominators.end(),
            [&](const auto &each) {
                const auto value = SymEngine::subs(each, at);
                if (mathsdk::equivalent(value, SymEngine::zero) || mathsdk::is_zero_to_100_digits(value)) {
                    return true;
                }
                const auto zero = mathsdk::zero_in_letters(value);
                if (zero == mathsdk::ZeroInLetters::sometimes) {
                    throw SymEngine::NotImplementedError(depends_on_letters);
                }
                return zero == mathsdk::ZeroInLetters::always;
            }
        );
        if (divides_by_zero || !is_checked) {
            return !divides_by_zero;
        }
        if (letters.empty() && SymEngine::free_symbols(*root).empty()) {
            double value = 0;
            return mathsdk::real_root(root, value) ? mathsdk::is_defined_at(domain, x, root) : !is_real;
        }
        const auto conditions = mathsdk::conditions_at(ranges, at);
        if (conditions && !conditions->empty()) {
            throw SymEngine::NotImplementedError(depends_on_letters);
        }
        return conditions.has_value();
    });
    return valid;
}

// The values that a denominator or a pole that was typed has at a solution, for
// the letters not to make it 0: 3 - a at 3 for (x - 3)/(x - a) = 0.
std::vector<mathsdk::Expr> not_zero_at(const mathsdk::TypedDomain &domain, const SymEngine::map_basic_basic &solution)
{
    std::vector<mathsdk::Expr> values;
    for (const auto *part : {&domain.denominators, &domain.poles}) {
        for (const auto &each : *part) {
            const auto value = SymEngine::subs(each, solution);
            if (!SymEngine::eq(*value, *each)) {
                values.push_back(value);
            }
        }
    }
    return values;
}

void trace_letter_conditions(
    const std::string &equation,
    const std::vector<mathsdk::Expr> &roots,
    const mathsdk::Var &x,
    const mathsdk::Expr &poly,
    StepTrace &steps
)
{
    const auto domain = mathsdk::typed_domain(equation, {x});
    std::vector<mathsdk::ParametricRoot> with_conditions;
    for (const auto &root : roots) {
        with_conditions.push_back({root, {}, mathsdk::root_conditions(root, domain, poly, x), {}, {}});
    }
    const auto before = mathsdk::roots_str(x, roots);
    const auto after = mathsdk::parametric_roots_str(with_conditions, x, mathsdk::symbols_of(equation));
    if (after != before) {
        steps.add("parameter_conditions", before, after, true);
    }
}

// The numbers of an expression as decimals: 0.5*sqrt(a) for sqrt(a/4).
mathsdk::Expr with_decimals(const mathsdk::Expr &expr)
{
    if (SymEngine::is_a<SymEngine::Integer>(*expr)) {
        return expr;
    }
    if (SymEngine::free_symbols(*expr).empty()) {
        if (mathsdk::rough_value(expr)) {
            return mathsdk::decimal_of(expr);
        }
        const auto value = mathsdk::complex_value(expr);
        if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
            throw SymEngine::NotImplementedError(mathsdk::out_of_range);
        }
        return SymEngine::complex_double(value);
    }
    auto args = expr->get_args();
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        return SymEngine::free_symbols(*args[0]).empty() ? SymEngine::pow(args[0], with_decimals(args[1]))
                                                         : SymEngine::pow(with_decimals(args[0]), args[1]);
    }
    std::transform(args.begin(), args.end(), args.begin(), with_decimals);
    return SymEngine::is_a<SymEngine::Add>(*expr) ? SymEngine::add(args)
        : SymEngine::is_a<SymEngine::Mul>(*expr) ? SymEngine::mul(args) : expr;
}

// A problem with decimals is solved, and explained, as the same one with fractions.
template <class Solve>
void trace_with_fractions(
    StepTrace &steps,
    const std::string &typed,
    const std::string &exact,
    const std::string &found,
    const std::string &shown,
    Solve &&solve
)
{
    if (typed != exact) {
        steps.add("decimals_to_fractions", typed, exact, true);
    }
    solve();
    if (found != shown) {
        steps.add("write_as_decimal", found, shown, true);
    }
}

std::string printed_equation(const std::string &text)
{
    const auto [lhs, rhs] = mathsdk::sides(text);
    return mathsdk::equation_str(lhs, rhs);
}

MathSdkStatus solve_transcendental(
    const std::string &typed,
    const std::string &equation,
    const mathsdk::Expr &zero_form,
    const mathsdk::Var &symbol,
    char **out_result,
    char **out_error,
    StepTrace *trace
)
{
    const auto shown = [&](std::vector<mathsdk::Expr> roots) {
        if (typed != equation) {
            std::transform(roots.begin(), roots.end(), roots.begin(), [](const auto &root) {
                return SymEngine::free_symbols(*root).empty() ? mathsdk::decimal_of(root) : with_decimals(root);
            });
        }
        return roots;
    };
    const auto explain_roots = [&](const std::vector<mathsdk::Expr> &roots, const auto &solve) {
        const auto found = mathsdk::roots_str(symbol, roots);
        const auto result = mathsdk::roots_str(symbol, shown(roots));
        explain(trace, "solve", typed, result, [&](StepTrace &steps) {
            trace_with_fractions(steps, printed_equation(typed), printed_equation(equation), found, result, [&] { solve(steps); });
        });
    };
    std::exception_ptr reason;
    bool is_reason_clear = false;
    for (const auto solver : {
             &mathsdk::exponential_roots, &mathsdk::logarithmic_roots, &mathsdk::radical_roots, &mathsdk::mixed_roots
         }) {
        std::vector<mathsdk::Expr> found;
        bool solved = false;
        try {
            solved = solver(equation, zero_form, symbol, found, nullptr);
        } catch (const SymEngine::NotImplementedError &error) {
            reason = is_reason_clear ? reason : std::current_exception();
            is_reason_clear = is_reason_clear || std::string(error.what()) == mathsdk::fills_an_interval;
        }
        if (solved) {
            const auto roots = solver == &mathsdk::radical_roots || solver == &mathsdk::mixed_roots
                ? found
                : defined_roots(found, equation, SymEngine::one, symbol);
            explain_roots(roots, [&](StepTrace &steps) {
                std::vector<mathsdk::Expr> same_roots;
                solver(equation, zero_form, symbol, same_roots, &steps);
                if (roots.size() < found.size()) {
                    steps.add(
                        "discard_roots",
                        mathsdk::roots_str(symbol, found),
                        mathsdk::roots_str(symbol, roots),
                        true
                    );
                }
                trace_letter_conditions(equation, roots, symbol, SymEngine::one, steps);
            });
            return write_result(roots_json(shown(roots)), out_result, out_error);
        }
    }
    if (SymEngine::free_symbols(*zero_form).size() > 1) {
        const auto found = mathsdk::parametric_roots(equation, symbol, nullptr);
        std::vector<mathsdk::Expr> roots;
        for (const auto &root : found) {
            if (!root.conditions.empty() || !root.period.is_null() || !root.name.is_null() || SymEngine::eq(*root.value, *symbol)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    depends_on_letters,
                    out_error
                );
            }
            roots.push_back(root.value);
        }
        explain_roots(roots, [&](StepTrace &steps) { mathsdk::parametric_roots(equation, symbol, &steps); });
        return write_result(roots_json(shown(roots)), out_result, out_error);
    }
    if (reason) {
        std::rethrow_exception(reason);
    }
    return write_error(
        MATHSDK_STATUS_NOT_IMPLEMENTED,
        "the equation has a function or a power that is not supported",
        out_error
    );
}

MathSdkStatus compute_solve(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error,
    StepTrace *trace,
    const char *method = nullptr
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equation) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equation and variable are required",
            out_error
        );
    }

    using mathsdk::QuadraticMethod;
    const std::string chosen = method == nullptr ? "" : method;
    const auto quadratic_method = chosen == "factoring" ? QuadraticMethod::factoring
        : chosen == "completing_square"                 ? QuadraticMethod::completing_square
        : chosen == "quadratic_formula"                 ? QuadraticMethod::formula
                                                        : QuadraticMethod::any;
    const bool by_method = method != nullptr;
    if (by_method && quadratic_method == QuadraticMethod::any) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "method must be \"factoring\", \"completing_square\" or \"quadratic_formula\"",
            out_error
        );
    }
    const auto not_quadratic = [&] {
        return write_error(
            MATHSDK_STATUS_NOT_IMPLEMENTED, "a method is only chosen for an equation of the second degree", out_error
        );
    };

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        const auto read = [&](const std::string &text) {
            const auto form = parse_zero_form(text);
            const auto sum = SymEngine::expand(form);
            const auto visible = mathsdk::without_hidden_zeros(sum, symbol);
            return SymEngine::eq(*visible, *sum) ? form : visible;
        };
        // In doubles 0.2**2 - 4*0.01 is not 0, and the formula for degree 3 loses
        // every digit of x**3 = 0.001.
        const auto exact = mathsdk::decimals_as_fractions(equation);
        const bool has_decimals = exact != equation;
        const auto zero_form = read(exact);
        const auto simplified = SymEngine::expand(zero_form);
        if (!SymEngine::has_symbol(*simplified, *symbol) && !SymEngine::free_symbols(*simplified).empty()) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "the equation does not contain the variable; solve it for one that it does",
                out_error
            );
        }
        // SymEngine turns non-polynomial terms such as sqrt(x) into constant
        // coefficients, so it reports sqrt(x) = 3 as having no solution.
        SymEngine::RCP<const SymEngine::Basic> numerator, denominator;
        SymEngine::as_numer_denom(zero_form, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        const SymEngine::set_basic variables{symbol};
        if (!SymEngine::is_polynomial(*numerator, variables)
            || !SymEngine::is_polynomial(*denominator, variables)) {
            return by_method ? not_quadratic() : solve_transcendental(equation, exact, zero_form, symbol, out_result, out_error, trace);
        }
        // Cardano's formula buries rational roots of cubics and quartics in
        // nested radicals; factoring them out first returns `1, 2, 3`.
        const auto expanded = mathsdk::expand_polynomial(numerator, symbol);
        if (by_method && mathsdk::polynomial_degree(expanded, symbol) != 2) {
            return not_quadratic();
        }
        std::vector<mathsdk::Expr> roots;
        if (!mathsdk::simple_roots(expanded, symbol, roots)) {
            const auto solution_set = SymEngine::solve(zero_form, symbol);
            if (!SymEngine::is_a<SymEngine::EmptySet>(*solution_set)
                && !SymEngine::is_a<SymEngine::FiniteSet>(*solution_set)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "Solution set is infinite or symbolic; only finite root sets are supported",
                    out_error
                );
            }
            roots = solution_set->get_args();
        }
        // A root of the numerator that also zeroes a denominator, including
        // one cancelled while parsing, is not a solution of the equation.
        roots = defined_roots(mathsdk::distinct_roots(roots), exact, denominator, symbol);
        auto shown = roots;
        if (has_decimals) {
            std::transform(roots.begin(), roots.end(), shown.begin(), [&](const auto &root) {
                const bool keeps_form = SymEngine::eq(*root, *SymEngine::zero) || !SymEngine::free_symbols(*root).empty();
                return keeps_form ? with_decimals(root) : mathsdk::decimal_root(expanded, symbol, root);
            });
        }

        const auto detail = [&](StepTrace &steps) {
            if (has_decimals && mathsdk::polynomial_degree(expanded, symbol) == 1) {
                trace_cancelled_domain(equation, symbol, steps);
                mathsdk::trace_solve(equation, symbol, read(equation), shown, steps);
                trace_letter_conditions(exact, shown, symbol, expanded, steps);
                return;
            }
            const auto result = mathsdk::roots_str(symbol, shown);
            const bool is_too_long = has_decimals && std::any_of(roots.begin(), roots.end(), [](const auto &root) {
                return mathsdk::str(root).size() > 100;
            });
            const auto found = is_too_long ? result : mathsdk::roots_str(symbol, roots);
            trace_with_fractions(steps, printed_equation(equation), printed_equation(exact), found, result, [&] {
                trace_cancelled_domain(exact, symbol, steps);
                if (is_too_long && by_method) {
                    throw SymEngine::NotImplementedError("the roots are too long for the steps of a method");
                }
                if (is_too_long) {
                    steps.add("solve_polynomial", mathsdk::ordered(expanded, symbol) + " = 0", result, true);
                } else {
                    mathsdk::trace_solve(exact, symbol, zero_form, roots, steps, true, quadratic_method);
                }
            });
            if (!is_too_long) {
                trace_letter_conditions(exact, shown, symbol, expanded, steps);
            }
        };
        if (by_method) {
            explain_by_method(trace, detail);
        } else {
            explain(trace, "solve", std::string(equation), mathsdk::roots_str(symbol, shown), detail);
        }

        return write_result(roots_json(shown), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

// Only exact rational entries are row reduced: a pivot that is a parameter
// or a rounded decimal could be zero without the elimination noticing.
// Throws when something typed has no value at the solution, also if it was
// cancelled while parsing: log(x) in x + log(x) - log(x) = -1. Returns what the
// letters must not make 0.
std::vector<mathsdk::Expr> checked_system_domain(
    const std::string &equations,
    const SymEngine::vec_sym &symbols,
    const SymEngine::vec_basic &solution
)
{
    SymEngine::map_basic_basic at;
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        at[symbols[i]] = solution[i];
    }
    const auto is_free = [&](const mathsdk::Expr &value) {
        return std::any_of(symbols.begin(), symbols.end(), [&](const auto &each) { return SymEngine::has_symbol(*value, *each); });
    };
    std::vector<mathsdk::Expr> not_zero;
    for (const auto &equation : split(equations, ';')) {
        auto domain = mathsdk::typed_domain(equation, symbols);
        const auto values = not_zero_at(domain, at);
        const auto conditions = mathsdk::conditions_at(domain, at);
        if (!conditions) {
            throw SymEngine::DomainError("the system has no solution: something in it has no value where its equations are met");
        }
        if (!conditions->empty() && std::any_of(solution.begin(), solution.end(), is_free)) {
            throw SymEngine::NotImplementedError("only some of the infinitely many solutions are valid");
        }
        domain.denominators.clear();
        domain.poles.clear();
        const auto ranges = mathsdk::conditions_at(domain, at);
        if (!ranges || !ranges->empty()) {
            throw SymEngine::NotImplementedError("whether there is a solution depends on the values of the letters");
        }
        not_zero.insert(not_zero.end(), values.begin(), values.end());
    }
    return not_zero;
}

MathSdkStatus solve_by_row_reduction(
    const char *equations,
    const SymEngine::DenseMatrix &coefficients,
    const SymEngine::DenseMatrix &constants,
    const SymEngine::vec_sym &symbols,
    char **out_result,
    char **out_error,
    StepTrace *trace
)
{
    if (!mathsdk::rational_entries(coefficients) || !mathsdk::rational_entries(constants)) {
        return write_error(
            MATHSDK_STATUS_NOT_IMPLEMENTED,
            "a system without a unique solution, or with more or fewer equations than variables, is only solved with rational coefficients",
            out_error
        );
    }
    const auto rows = coefficients.nrows();
    const auto columns = coefficients.ncols();
    auto augmented = coefficients;
    augmented.col_insert(constants, columns);
    SymEngine::DenseMatrix reduced(rows, columns + 1);
    SymEngine::vec_uint pivots;
    SymEngine::reduced_row_echelon_form(augmented, reduced, pivots);
    if (!pivots.empty() && pivots.back() == columns) {
        explain(trace, "solve_system", std::string(equations), "EmptySet", [&](StepTrace &steps) {
            mathsdk::trace_row_reduction(split(equations, ';'), augmented, reduced, {}, "", steps);
        });
        return write_error(
            MATHSDK_STATUS_DOMAIN_ERROR,
            "the system has no solution: its equations are inconsistent",
            out_error
        );
    }

    std::vector<bool> is_pivot(columns, false);
    for (const auto pivot : pivots) {
        is_pivot[pivot] = true;
    }
    SymEngine::vec_sym free_variables;
    for (unsigned j = 0; j < columns; ++j) {
        if (!is_pivot[j]) {
            free_variables.push_back(symbols[j]);
        }
    }
    SymEngine::vec_basic solution(symbols.begin(), symbols.end());
    for (std::size_t row = 0; row < pivots.size(); ++row) {
        auto value = reduced.get(static_cast<unsigned>(row), columns);
        for (unsigned j = 0; j < columns; ++j) {
            if (!is_pivot[j]) {
                value = SymEngine::sub(value, SymEngine::mul(reduced.get(static_cast<unsigned>(row), j), symbols[j]));
            }
        }
        solution[pivots[row]] = value;
    }
    checked_system_domain(equations, symbols, solution);

    boost::json::object result_obj;
    std::string summary;
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        result_obj[symbols[i]->get_name()] = mathsdk::str(solution[i]);
        if (is_pivot[i] || pivots.empty()) {
            summary += (summary.empty() ? "" : ", ") + symbols[i]->get_name() + " = " + mathsdk::str(solution[i]);
        }
    }
    explain(trace, "solve_system", std::string(equations), summary, [&](StepTrace &steps) {
        mathsdk::trace_row_reduction(split(equations, ';'), augmented, reduced, free_variables, summary, steps);
    });
    return write_result(boost::json::serialize(result_obj), out_result, out_error);
}

// DenseMatrix::det divides by its pivots, and with several letters some of them
// do not cancel.
mathsdk::Expr determinant_of(const SymEngine::DenseMatrix &a)
{
    return mathsdk::with_pythagorean_identity(mathsdk::fraction_in_letters(SymEngine::det_berkowitz(a)));
}

SymEngine::vec_basic solve_by_cramer(const SymEngine::DenseMatrix &coefficients, const SymEngine::DenseMatrix &constants)
{
    const auto determinant = determinant_of(coefficients);
    SymEngine::vec_basic solution;
    for (unsigned column = 0; column < coefficients.ncols(); ++column) {
        auto replaced = coefficients;
        for (unsigned row = 0; row < coefficients.nrows(); ++row) {
            replaced.set(row, column, constants.get(row, 0));
        }
        solution.push_back(mathsdk::fraction_in_letters(SymEngine::div(determinant_of(replaced), determinant)));
    }
    return solution;
}

std::string unique_solution_conditions(
    const SymEngine::DenseMatrix &coefficients,
    const SymEngine::DenseMatrix &constants,
    std::vector<mathsdk::Expr> not_zero
)
{
    not_zero.push_back(determinant_of(coefficients));
    for (const auto &matrix : {coefficients, constants}) {
        for (const auto &entry : matrix.as_vec_basic()) {
            mathsdk::Expr numerator;
            mathsdk::Expr denominator;
            SymEngine::as_numer_denom(entry, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
            not_zero.push_back(denominator);
        }
    }
    std::string text;
    for (const auto &condition : mathsdk::nonzero_conditions(not_zero)) {
        text += (text.empty() ? " if " : " and ") + condition;
    }
    return text;
}

MathSdkStatus compute_solve_linear_system(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_error,
    StepTrace *trace,
    const char *method = nullptr
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equations) || is_blank(variables)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equations and variables are required",
            out_error
        );
    }

    const std::string chosen = method == nullptr ? "" : method;
    const bool by_rows = chosen == "gauss_jordan";
    const bool by_cramer = chosen == "cramer";
    const bool by_hand = chosen == "elimination" || chosen == "substitution";
    if (method != nullptr && !by_rows && !by_cramer && !by_hand) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "method must be \"elimination\", \"substitution\", \"gauss_jordan\" or \"cramer\"",
            out_error
        );
    }

    try {
        SymEngine::vec_sym symbols;
        for (const auto &name : split(variables, ',')) {
            const auto parsed_var = mathsdk::parse(name);
            if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "each variable must be a single symbol, e.g. \"x,y\"",
                    out_error
                );
            }
            symbols.push_back(SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var));
        }

        SymEngine::vec_basic system;
        for (const auto &equation : split(equations, ';')) {
            system.push_back(parse_zero_form(equation));
        }

        for (const auto &equation : system) {
            if (!is_linear(equation, symbols)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "only linear systems are supported; every equation must be linear in the variables",
                    out_error
                );
            }
        }

        const auto matrix_form = SymEngine::linear_eqns_to_matrix(system, symbols);
        const bool is_rational = mathsdk::rational_entries(matrix_form.first) && mathsdk::rational_entries(matrix_form.second);
        if (by_rows && !is_rational) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "Gauss-Jordan elimination is only traced with rational coefficients",
                out_error
            );
        }
        if (by_hand
            && (system.size() != 2 || symbols.size() != 2 || !is_rational)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "elimination and substitution are only traced for two equations in two variables with rational coefficients",
                out_error
            );
        }
        if (!matrix_form.first.is_square() || mathsdk::equivalent(matrix_form.first.det(), SymEngine::zero)) {
            const auto status = solve_by_row_reduction(
                equations,
                matrix_form.first,
                matrix_form.second,
                symbols,
                out_result,
                out_error,
                method == nullptr || by_rows ? trace : nullptr
            );
            if (method == nullptr || by_rows || status != MATHSDK_STATUS_OK) {
                return status;
            }
            std::free(*out_result);
            *out_result = nullptr;
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "elimination, substitution and Cramer's rule are only traced for a system with a unique solution",
                out_error
            );
        }

        const bool has_letters = !SymEngine::free_symbols(matrix_form.first).empty()
            || !SymEngine::free_symbols(matrix_form.second).empty();
        const auto solution = has_letters
            ? solve_by_cramer(matrix_form.first, matrix_form.second)
            : SymEngine::linsolve(system, symbols);
        if (solution.size() != symbols.size()) {
            return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "linsolve returned an unexpected result", out_error);
        }
        const auto not_zero = checked_system_domain(equations, symbols, solution);

        boost::json::object result_obj;
        std::string summary;
        for (std::size_t i = 0; i < symbols.size(); ++i) {
            result_obj[symbols[i]->get_name()] = mathsdk::str(solution[i]);
            summary += (i == 0 ? "" : ", ") + symbols[i]->get_name() + " = " + mathsdk::str(solution[i]);
        }
        explain(trace, "solve_system", std::string(equations), summary, [&](StepTrace &steps) {
            if (by_hand) {
                mathsdk::trace_system_method(split(equations, ';'), symbols, solution, chosen == "substitution", steps);
                return;
            }
            if (by_rows || (!by_cramer && is_rational && symbols.size() > 2)) {
                auto augmented = matrix_form.first;
                augmented.col_insert(matrix_form.second, augmented.ncols());
                SymEngine::DenseMatrix reduced(augmented.nrows(), augmented.nrows());
                SymEngine::eye(reduced);
                reduced.col_insert(SymEngine::DenseMatrix(solution), reduced.ncols());
                mathsdk::trace_row_reduction(split(equations, ';'), augmented, reduced, {}, summary, steps);
                return;
            }
            mathsdk::trace_linear_system(split(equations, ';'), system, symbols, solution, steps);
        });
        if (trace != nullptr && (has_letters || !not_zero.empty())) {
            const auto conditions = unique_solution_conditions(matrix_form.first, matrix_form.second, not_zero);
            std::string shown;
            for (std::size_t i = 0; i < symbols.size() && !conditions.empty(); ++i) {
                shown += (i == 0 ? "" : ", ") + symbols[i]->get_name() + " = " + mathsdk::str(solution[i]) + conditions;
            }
            if (!shown.empty()) {
                trace->add("parameter_conditions", summary, shown, true);
            }
        }
        return write_result(boost::json::serialize(result_obj), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_solve_nonlinear_system(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equations) || is_blank(variables)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equations and variables are required",
            out_error
        );
    }

    try {
        SymEngine::vec_basic symbols;
        for (const auto &name : split(variables, ',')) {
            symbols.push_back(mathsdk::parse(name));
        }
        if (!std::all_of(symbols.begin(), symbols.end(), [](const auto &each) { return SymEngine::is_a<SymEngine::Symbol>(*each); })
            || SymEngine::set_basic(symbols.begin(), symbols.end()).size() != symbols.size()) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "each variable must be a different symbol, e.g. \"x,y\"",
                out_error
            );
        }
        const auto typed = split(equations, ';');
        SymEngine::set_basic letters;
        for (const auto &equation : typed) {
            for (const auto &each : SymEngine::free_symbols(*parse_zero_form(equation))) {
                letters.insert(each);
            }
        }
        if (typed.size() != 2 || symbols.size() != 2) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "only two equations in two variables are supported; math_sdk_solve_linear_system solves any number of linear ones",
                out_error
            );
        }
        if (std::any_of(letters.begin(), letters.end(), [&](const auto &each) {
                return !SymEngine::eq(*each, *symbols[0]) && !SymEngine::eq(*each, *symbols[1]);
            })) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "a system with other letters is only supported when it is linear, by math_sdk_solve_linear_system",
                out_error
            );
        }

        const std::array<mathsdk::Var, 2> unknowns{
            SymEngine::rcp_static_cast<const SymEngine::Symbol>(symbols[0]),
            SymEngine::rcp_static_cast<const SymEngine::Symbol>(symbols[1]),
        };
        const auto pairs = mathsdk::system_solutions(typed, unknowns, nullptr);
        explain(
            trace,
            "solve_system",
            std::string(equations),
            mathsdk::system_solutions_str(pairs, unknowns),
            [&](StepTrace &steps) { mathsdk::system_solutions(typed, unknowns, &steps); }
        );
        return write_result(
            boost::json::serialize(mathsdk::system_solutions_json(pairs, unknowns)), out_result, out_error
        );
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

SymEngine::map_basic_basic sample_parameters(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const SymEngine::RCP<const SymEngine::Basic> &target = SymEngine::zero
)
{
    SymEngine::map_basic_basic parameters;
    double sample = 0.6180339887;
    auto symbols = SymEngine::free_symbols(*f);
    const auto target_symbols = SymEngine::free_symbols(*target);
    symbols.insert(target_symbols.begin(), target_symbols.end());
    for (const auto &symbol : symbols) {
        if (!SymEngine::eq(*symbol, *x)) {
            parameters[symbol] = SymEngine::real_double(sample);
            sample += 0.7071067812;
        }
    }
    return parameters;
}

// SymEngine's series expansion silently mis-expands a function whose
// argument has a pole at the point, e.g. atan(1/x) at 0 "tends" to 0, so a
// limit is reported only when evaluating near the target agrees with it.
bool limit_confirmed_numerically(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const SymEngine::RCP<const SymEngine::Basic> &target,
    int direction,
    const SymEngine::RCP<const SymEngine::Basic> &limit,
    bool slow = false,
    double reach = 100.0,
    double ratio = 10.0
)
{
    const auto parameters = sample_parameters(f, x, target);
    // SymEngine has no doubles for lambertw.
    const auto double_of = [](const mathsdk::Expr &value) {
        const auto rough = SymEngine::atoms<SymEngine::LambertW>(*value).empty()
            ? std::nullopt : mathsdk::rough_value(mathsdk::without_decimals(value));
        return rough ? *rough : SymEngine::eval_double(*value);
    };
    const auto value_at = [&](const SymEngine::RCP<const SymEngine::Basic> &expr, double point) {
        auto values = parameters;
        values[x] = SymEngine::real_double(point);
        return double_of(mathsdk::substitute_real(expr, values));
    };

    std::vector<std::vector<double>> sides;
    if (SymEngine::is_a_sub<SymEngine::Infty>(*target)) {
        const double sign = SymEngine::down_cast<const SymEngine::Infty &>(*target).is_positive() ? 1.0 : -1.0;
        sides.push_back({sign * reach, sign * reach * ratio, sign * reach * ratio * ratio});
    } else {
        const auto a = SymEngine::eval_double(*SymEngine::subs(target, parameters));
        for (const double side : {1.0, -1.0}) {
            if (direction == 0 || direction == side) {
                sides.push_back({a + side / reach, a + side / (reach * ratio), a + side / (reach * ratio * ratio)});
            }
        }
    }

    const bool infinite = SymEngine::is_a_sub<SymEngine::Infty>(*limit);
    try {
        for (const auto &points : sides) {
            std::vector<double> values;
            for (const auto point : points) {
                values.push_back(value_at(f, point));
                if (std::isnan(values.back()) || (!std::isfinite(values.back()) && !(slow && infinite))) {
                    return false;
                }
            }
            if (infinite) {
                const double sign = SymEngine::down_cast<const SymEngine::Infty &>(*limit).is_positive() ? 1.0 : -1.0;
                // 100 + log(x) is still positive near 0, but it falls as
                // much at each step.
                const auto step = [&](std::size_t i) { return (values[i] - values[i - 1]) * sign; };
                const bool steady = slow && step(1) > 0 && step(2) >= 0.5 * step(1);
                for (std::size_t i = 0; i < values.size(); ++i) {
                    if (slow && std::isinf(values[i]) && values[i] * sign > 0) {
                        continue;
                    }
                    if ((values[i] * sign <= 0 && !steady) || (i > 0 && !(step(i) > 0))) {
                        return false;
                    }
                }
                if (!slow && std::abs(values.back()) < 10 * std::abs(values.front())) {
                    return false;
                }
                continue;
            }
            const auto expected = double_of(SymEngine::subs(limit, parameters));
            if (!std::isfinite(expected)) {
                return false;
            }
            for (std::size_t i = 1; i < values.size(); ++i) {
                if (std::abs(values[i] - expected) > std::abs(values[i - 1] - expected) + 1e-12) {
                    return false;
                }
            }
            const auto distance = std::abs(values.back() - expected);
            if (distance > 0.05 * std::max(1.0, std::abs(expected))
                && !(slow && distance < 0.75 * std::abs(values.front() - expected))) {
                return false;
            }
        }
    } catch (const std::exception &) {
        return false;
    }
    return true;
}

// atan(1/h) tends to pi/2 on the right of 0 and to -pi/2 on the left, and the series
// would write 0.
bool has_pole_inside(const mathsdk::Expr &f, const mathsdk::Var &h)
{
    const auto args = f->get_args();
    if (std::any_of(args.begin(), args.end(), [&](const auto &arg) { return has_pole_inside(arg, h); })) {
        return true;
    }
    const bool is_function = SymEngine::is_a_sub<SymEngine::OneArgFunction>(*f) && !SymEngine::is_a<SymEngine::Abs>(*f);
    if ((!is_function && !SymEngine::is_a<SymEngine::Pow>(*f)) || !SymEngine::has_symbol(*args.back(), *h)) {
        return false;
    }
    try {
        return !mathsdk::is_finite_value(SymEngine::subs(args.back(), {{h, SymEngine::zero}}));
    } catch (const SymEngine::SymEngineException &) {
        return true;
    }
}

// The check for a limit found by comparing growth, which can come as slowly
// as that of log(x), or so fast that exp(x)/(exp(x) + 1) overflows at 1000.
bool growth_confirmed_numerically(
    const mathsdk::Expr &f,
    const mathsdk::Var &x,
    const mathsdk::Expr &target,
    int direction,
    const mathsdk::Expr &limit
)
{
    return limit_confirmed_numerically(f, x, target, direction, limit, true)
        || limit_confirmed_numerically(f, x, target, direction, limit, true, 10.0, 3.0)
        || (SymEngine::is_a_sub<SymEngine::Infty>(*limit)
            && limit_confirmed_numerically(f, x, target, direction, limit, true, 1e6, 100.0))
        // 1/log(x)**(1/3) is still far from 0 where its inverse is seen to grow.
        || (SymEngine::eq(*limit, *SymEngine::zero) && !SymEngine::eq(*f, *SymEngine::zero)
            && growth_confirmed_numerically(
                SymEngine::abs(SymEngine::div(SymEngine::one, f)), x, target, direction, SymEngine::Inf
            ));
}

// Whether g is above or below 0 next to the target, or 0 when it is not known.
int sign_beside(const mathsdk::Expr &g, const mathsdk::Var &x, const mathsdk::Expr &target, int side)
{
    if (SymEngine::eq(*g, *SymEngine::zero)) {
        return 0;
    }
    try {
        if (mathsdk::is_finite_value(target) && mathsdk::is_continuous_at(g, x, target)) {
            const auto value = SymEngine::eval_double(*SymEngine::subs(g, {{x, target}}));
            if (std::abs(value) > 1e-9) {
                return value > 0 ? 1 : -1;
            }
        }
    } catch (const std::exception &) {
    }
    // Where g goes to 0, 1/g goes to oo or -oo.
    for (const auto &each : {g, SymEngine::div(SymEngine::one, g)}) {
        const auto toward = mathsdk::behavior_toward(each, x, target, side);
        if (toward.kind != mathsdk::EndBehavior::limit
            || !growth_confirmed_numerically(each, x, target, side, toward.value)) {
            return 0;
        }
        if (SymEngine::is_a_sub<SymEngine::Infty>(*toward.value)) {
            return SymEngine::down_cast<const SymEngine::Infty &>(*toward.value).is_positive() ? 1 : -1;
        }
        if (!SymEngine::eq(*toward.value, *SymEngine::zero)) {
            if (!SymEngine::free_symbols(*toward.value).empty()) {
                return 0;
            }
            const auto value = SymEngine::eval_double(*toward.value);
            return std::abs(value) < 1e-9 ? 0 : value > 0 ? 1 : -1;
        }
    }
    return 0;
}

struct SideValues
{
    // What fails next to the target, as x >= 0 for sqrt(x) on the left of 0.
    std::string failed;
    // What could not be decided, as a*x for sqrt(a*x).
    SymEngine::set_basic unsettled;
};

SideValues values_beside(
    const std::string &typed,
    const mathsdk::Expr &f,
    const mathsdk::Var &x,
    const mathsdk::Expr &target,
    int side
)
{
    const auto domain = mathsdk::typed_domain(typed, {x});
    auto positive = domain.logarithms;
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*f)) {
        const auto args = power->get_args();
        if (SymEngine::has_symbol(*args.back(), *x)) {
            positive.push_back(args.front());
        }
    }
    const auto divides = [&](const mathsdk::Expr &g) {
        return std::any_of(domain.denominators.begin(), domain.denominators.end(), [&](const auto &each) {
            return SymEngine::eq(*each, *g) || SymEngine::eq(*each, *SymEngine::sqrt(g));
        });
    };
    SideValues found;
    const auto fails = [&](const mathsdk::Expr &g) {
        if (!SymEngine::has_symbol(*g, *x)) {
            return false;
        }
        const auto sign = sign_beside(g, x, target, side);
        if (sign == 0) {
            found.unsettled.insert(g);
        }
        return sign < 0;
    };
    for (const auto &g : positive) {
        if (fails(g)) {
            found.failed = mathsdk::str(g) + " > 0";
            return found;
        }
    }
    for (const auto &g : domain.radicands) {
        if (fails(g)) {
            found.failed = mathsdk::str(g) + (divides(g) ? " > 0" : " >= 0");
            return found;
        }
    }
    return found;
}

// Whether g changes sign at the target whatever its letters are, as a*x at 0,
// unless it is 0 for every x.
bool is_line_through(const mathsdk::Expr &g, const mathsdk::Var &x, const mathsdk::Expr &target)
{
    const auto slope = SymEngine::expand(SymEngine::diff(SymEngine::expand(g), x));
    return !SymEngine::has_symbol(*slope, *x)
        && SymEngine::eq(*SymEngine::expand(SymEngine::subs(g, {{x, target}})), *SymEngine::zero);
}

} // namespace

bool mathsdk::is_continuous_at(const mathsdk::Expr &f, const mathsdk::Var &x, const mathsdk::Expr &target)
{
    if (!SymEngine::has_symbol(*f, *x) || SymEngine::is_a<SymEngine::Symbol>(*f)) {
        return true;
    }
    const bool is_known = SymEngine::is_a<SymEngine::Add>(*f) || SymEngine::is_a<SymEngine::Mul>(*f)
        || SymEngine::is_a<SymEngine::Pow>(*f) || SymEngine::is_a<SymEngine::Log>(*f)
        || SymEngine::is_a<SymEngine::Abs>(*f) || SymEngine::is_a_sub<SymEngine::TrigFunction>(*f)
        || SymEngine::is_a_sub<SymEngine::HyperbolicFunction>(*f)
        || SymEngine::is_a<SymEngine::ASin>(*f) || SymEngine::is_a<SymEngine::ACos>(*f)
        || SymEngine::is_a<SymEngine::ATan>(*f) || SymEngine::is_a<SymEngine::ACot>(*f)
        || SymEngine::is_a<SymEngine::ASinh>(*f)
        || SymEngine::is_a<SymEngine::ACosh>(*f) || SymEngine::is_a<SymEngine::ASec>(*f)
        || SymEngine::is_a<SymEngine::ACsc>(*f) || SymEngine::is_a<SymEngine::LambertW>(*f);
    const SymEngine::map_basic_basic at_target{{x, target}};
    if (!is_known || !mathsdk::is_finite_value(SymEngine::subs(f, at_target))) {
        return false;
    }
    const auto args = f->get_args();
    // 0**0 and 0**a have a value here, but the limit of x**x and x**a needs more.
    if (SymEngine::is_a<SymEngine::Pow>(*f) && !SymEngine::is_a_Number(*args.back())
        && SymEngine::eq(*SymEngine::subs(args.front(), at_target), *SymEngine::zero)) {
        return false;
    }
    return std::all_of(args.begin(), args.end(), [&](const auto &each) { return is_continuous_at(each, x, target); });
}

namespace
{

using mathsdk::is_continuous_at;

using mathsdk::LimitMethod;

void explain_limit_by(
    LimitMethod method,
    const mathsdk::Expr &f,
    const mathsdk::Var &x,
    const mathsdk::Expr &point,
    int side,
    int told_side,
    const mathsdk::Expr &value,
    StepTrace *trace
)
{
    explain_by_method(trace, [&](StepTrace &steps) {
        if (!mathsdk::trace_limit_by_rules(f, x, point, side, told_side, value, steps, method)) {
            throw SymEngine::NotImplementedError("the limit does not have that method");
        }
    });
}

MathSdkStatus limit_by_series(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    int told_side,
    char **out_result,
    char **out_error,
    StepTrace *trace,
    LimitMethod method
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable) || is_blank(target)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression, variable, and target are required",
            out_error
        );
    }
    if (direction < -1 || direction > 1) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "direction must be -1, 0, or 1",
            out_error
        );
    }

    bool is_read = false;
    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        const auto target_value = mathsdk::parse(target);
        if (SymEngine::has_symbol(*target_value, *symbol)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "target cannot contain the variable of the limit",
                out_error
            );
        }
        is_read = true;

        static const auto h = SymEngine::symbol("__mathsdk_limit_h");
        auto approach = SymEngine::add(target_value, h);
        // Substituting `oo + h` lets SymEngine's infinity arithmetic answer,
        // and it reports 1**oo as 1: (1 + 1/x)**x would "tend" to 1, not E.
        if (SymEngine::is_a_sub<SymEngine::Infty>(*target_value)) {
            const auto &infinity = SymEngine::down_cast<const SymEngine::Infty &>(*target_value);
            if (!infinity.is_positive() && !infinity.is_negative()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "target must be a number, oo or -oo",
                    out_error
                );
            }
            approach = SymEngine::div(infinity.is_positive() ? SymEngine::one : SymEngine::minus_one, h);
            direction = 1;
        }
        // floor(x) has a limit at a unless a is a whole number.
        const auto jumps = SymEngine::atoms<SymEngine::Floor, SymEngine::Ceiling, SymEngine::Sign>(*parsed_expr);
        const bool may_jump = std::any_of(jumps.begin(), jumps.end(), [&](const auto &each) {
            return SymEngine::has_symbol(*each, *symbol)
                && !SymEngine::free_symbols(*SymEngine::subs(each, {{symbol, target_value}})).empty();
        });
        const auto explained = [&](const SymEngine::RCP<const SymEngine::Basic> &value) {
            if (may_jump || !limit_confirmed_numerically(parsed_expr, symbol, target_value, direction, value)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "the limit could not be confirmed by evaluating near the target",
                    out_error
                );
            }
            const auto result = mathsdk::str(value);
            if (method != LimitMethod::any) {
                explain_limit_by(method, parsed_expr, symbol, target_value, direction, told_side, mathsdk::parse(result), trace);
                return write_result(result, out_result, out_error);
            }
            explain(
                trace,
                "limit",
                mathsdk::limit_str(mathsdk::str(parsed_expr), symbol, target_value, told_side),
                result,
                [&](StepTrace &steps) {
                    mathsdk::trace_limit(parsed_expr, symbol, target_value, direction, told_side, result, steps);
                }
            );
            return write_result(result, out_result, out_error);
        };

        // The series at a symbolic point keeps terms such as 1 + a - (a + 1).
        if (!SymEngine::is_a_sub<SymEngine::Infty>(*target_value) && !SymEngine::free_symbols(*target_value).empty()) {
            const SymEngine::map_basic_basic at_target{{symbol, target_value}};
            const auto direct = SymEngine::subs(parsed_expr, at_target);
            if (mathsdk::is_finite_value(direct)) {
                return explained(direct);
            }
        }

        const SymEngine::map_basic_basic shift{{symbol, approach}};
        const auto shifted = SymEngine::subs(parsed_expr, shift);

        if (has_pole_inside(shifted, h)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED, "a function in the expression has no series at the target", out_error
            );
        }
        constexpr unsigned prec = 12;
        const auto series = mathsdk::series_at_zero(shifted, h, prec);

        int min_order = 0;
        for (const auto &term : series->as_dict()) {
            min_order = std::min(min_order, term.first);
        }
        for (int order = min_order; order < static_cast<int>(prec); ++order) {
            const auto coeff = series->get_coeff(order);
            if (SymEngine::eq(*coeff, *SymEngine::zero)) {
                continue;
            }
            if (order <= 0) {
                mathsdk::check_coefficient(coeff);
            }
            if (SymEngine::has_symbol(*coeff, *h) || SymEngine::eq(*coeff, *SymEngine::Nan)
                || SymEngine::is_a_sub<SymEngine::Infty>(*coeff)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "the series could not isolate a finite leading term",
                    out_error
                );
            }
            if (order == 0) {
                return explained(coeff);
            }
            if (order > 0) {
                return explained(SymEngine::zero);
            }

            if (!SymEngine::free_symbols(*coeff).empty()) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "the sign of the leading term depends on a parameter",
                    out_error
                );
            }
            const auto coeff_sign = SymEngine::eval_double(*coeff) >= 0.0 ? 1 : -1;
            if (direction == 0 && order % 2 != 0) {
                const auto right = coeff_sign > 0 ? SymEngine::Inf : SymEngine::NegInf;
                const auto left = coeff_sign > 0 ? SymEngine::NegInf : SymEngine::Inf;
                if (!limit_confirmed_numerically(parsed_expr, symbol, target_value, 1, right)
                    || !limit_confirmed_numerically(parsed_expr, symbol, target_value, -1, left)) {
                    return write_error(
                        MATHSDK_STATUS_NOT_IMPLEMENTED,
                        "the limit could not be confirmed by evaluating near the target",
                        out_error
                    );
                }
                return write_error(
                    MATHSDK_STATUS_DOMAIN_ERROR,
                    "the limit does not exist: it tends to oo on one side and -oo on the other",
                    out_error
                );
            }
            const auto side_sign = (order % 2 != 0 && direction == -1) ? -1 : 1;
            const auto is_positive = (coeff_sign * side_sign) > 0;
            return explained(is_positive ? SymEngine::Inf : SymEngine::NegInf);
        }

        return write_error(
            MATHSDK_STATUS_NOT_IMPLEMENTED,
            "limit is zero to the computed precision, or the series could not "
            "isolate a leading term; this function only covers finite-order "
            "Taylor/Laurent expansions",
            out_error
        );
    } catch (SymEngine::SymEngineException &error) {
        // floor(oo) has no value, but floor(x)/x has a limit.
        const auto status = map_symengine_status(error.error_code());
        const bool is_open = is_read && (status == MATHSDK_STATUS_DOMAIN_ERROR || status == MATHSDK_STATUS_DIVISION_BY_ZERO);
        return write_error(is_open ? MATHSDK_STATUS_NOT_IMPLEMENTED : status, error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

// The series cannot expand log, exp or a root around a point where they are
// not analytic, so what it leaves open is settled by comparing growth.
int depth_of_roots(const mathsdk::Expr &f)
{
    int depth = 0;
    const auto args = f->get_args();
    for (const auto &arg : args) {
        depth = std::max(depth, depth_of_roots(arg));
    }
    return depth + (SymEngine::is_a<SymEngine::Pow>(*f) && SymEngine::is_a<SymEngine::Rational>(*args.back()));
}

// Whether the coefficients of the series of sqrt(1 + sqrt(1 + ...)) would not end.
bool is_too_deep_for_series(const char *expression)
{
    try {
        return depth_of_roots(mathsdk::parse(expression)) > 6;
    } catch (const std::exception &) {
        return false;
    }
}

MathSdkStatus limit_from(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    int told_side,
    bool is_settled,
    char **out_result,
    char **out_error,
    StepTrace *trace,
    LimitMethod method
) noexcept
{
    const auto status = is_too_deep_for_series(expression)
        ? write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "the expression has too many roots inside others", out_error)
        : limit_by_series(expression, variable, target, direction, told_side, out_result, out_error, trace, method);
    if (status != MATHSDK_STATUS_NOT_IMPLEMENTED) {
        return status;
    }
    try {
        using mathsdk::EndBehavior;
        const auto f = mathsdk::parse(expression);
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(mathsdk::parse(variable));
        const auto point = mathsdk::parse(target);
        std::vector<int> sides{direction};
        if (SymEngine::is_a_sub<SymEngine::Infty>(*point)) {
            sides = {1};
        } else if (direction == 0) {
            sides = {-1, 1};
        }
        const SymEngine::map_basic_basic at_point{{x, point}};
        mathsdk::Expr direct;
        try {
            if (is_settled && mathsdk::is_finite_value(point) && is_continuous_at(f, x, point)) {
                direct = SymEngine::subs(f, at_point);
            }
        } catch (const SymEngine::SymEngineException &) {
            // A part such as sin(1/x) has no value at 0.
        }
        std::vector<EndBehavior> found;
        for (const auto side : sides) {
            found.push_back(mathsdk::behavior_toward(f, x, point, side));
            auto &last = found.back();
            if (last.kind == EndBehavior::unknown && !direct.is_null()) {
                last = {EndBehavior::limit, direct};
            }
            if (last.kind == EndBehavior::unknown
                || (last.kind == EndBehavior::limit && !growth_confirmed_numerically(f, x, point, side, last.value))) {
                return status;
            }
        }
        const auto fail = [&](const std::string &reason) {
            std::free(*out_error);
            *out_error = nullptr;
            return write_error(MATHSDK_STATUS_DOMAIN_ERROR, reason.c_str(), out_error);
        };
        for (const auto &each : found) {
            if (each.kind == EndBehavior::oscillates) {
                return fail("the limit does not exist: the function keeps oscillating");
            }
        }
        const auto &left = found.front().value;
        const auto &right = found.back().value;
        const bool finite = mathsdk::is_finite_value(left) && mathsdk::is_finite_value(right);
        if (!SymEngine::eq(*left, *right) && !(finite && mathsdk::equivalent(left, right))) {
            return fail(
                "the limit does not exist: it tends to " + mathsdk::str(left) + " on the left and "
                + mathsdk::str(right) + " on the right"
            );
        }
        const auto result = mathsdk::str(left);
        if (method != LimitMethod::any) {
            explain_limit_by(method, f, x, point, direction, told_side, left, trace);
        }
        std::free(*out_error);
        *out_error = nullptr;
        if (method != LimitMethod::any) {
            return write_result(result, out_result, out_error);
        }
        explain(
            trace,
            "limit",
            mathsdk::limit_str(mathsdk::str(f), x, point, told_side),
            result,
            [&](StepTrace &steps) {
                if (!direct.is_null() && mathsdk::same_text(mathsdk::str(direct), result)) {
                    steps.add(
                        "direct_substitution", mathsdk::limit_str(mathsdk::str(f), x, point, told_side), result, true
                    );
                    return;
                }
                mathsdk::trace_limit_by_rules(f, x, point, direction, told_side, left, steps);
            }
        );
        return write_result(result, out_result, out_error);
    } catch (...) {
        return *out_error == nullptr
            ? write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "the limit could not be settled", out_error)
            : status;
    }
}

// The limit is that of the points where the expression has a value: from both
// sides, sqrt(x) at 0 is the limit from the right.
MathSdkStatus compute_limit(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    char **out_result,
    char **out_error,
    StepTrace *trace,
    LimitMethod method = LimitMethod::any
) noexcept
{
    const auto plain = [&](int side, int told_side, bool is_settled) {
        return limit_from(
            expression, variable, target, side, told_side, is_settled, out_result, out_error, trace, method
        );
    };
    if (out_result == nullptr || out_error == nullptr || is_blank(expression) || is_blank(variable)
        || is_blank(target) || direction < -1 || direction > 1) {
        return plain(direction, 0, false);
    }
    try {
        const auto f = mathsdk::parse(expression);
        const auto parsed_variable = mathsdk::parse(variable);
        const auto point = mathsdk::parse(target);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_variable) || SymEngine::has_symbol(*point, *parsed_variable)) {
            return plain(direction, 0, false);
        }
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_variable);
        std::vector<int> sides{direction};
        if (SymEngine::is_a_sub<SymEngine::Infty>(*point)) {
            sides = {1};
        } else if (direction == 0) {
            sides = {-1, 1};
        }
        const int told = SymEngine::is_a_sub<SymEngine::Infty>(*point) ? 0 : direction;
        SymEngine::set_basic unsettled;
        std::string failed;
        std::vector<int> open;
        for (const auto side : sides) {
            const auto beside = values_beside(expression, f, x, point, side);
            if (beside.failed.empty()) {
                unsettled.insert(beside.unsettled.begin(), beside.unsettled.end());
                open.push_back(side);
            } else {
                failed = beside.failed;
            }
        }
        if (open.empty()) {
            *out_result = nullptr;
            *out_error = nullptr;
            return write_error(
                MATHSDK_STATUS_DOMAIN_ERROR, "the function has no real values next to the target", out_error
            );
        }
        const bool is_settled = unsettled.empty();
        if (open.size() == 2 && unsettled.size() == 1 && is_line_through(*unsettled.begin(), x, point)
            && is_continuous_at(f, x, point)) {
            // sqrt(a*x) has values on the side that the sign of a says, and
            // tends to 0 there. The numeric check only has values on that side.
            for (const auto side : open) {
                const auto status = plain(side, told, true);
                if (status != MATHSDK_STATUS_NOT_IMPLEMENTED || side == open.back()) {
                    return status;
                }
                std::free(*out_error);
                *out_error = nullptr;
            }
        }
        if (failed.empty()) {
            const auto status = plain(direction, told, is_settled);
            if (status != MATHSDK_STATUS_DOMAIN_ERROR || is_settled || open.size() < 2) {
                return status;
            }
            std::free(*out_error);
            *out_error = nullptr;
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "the two sides differ, and it is not known on which one the expression has values",
                out_error
            );
        }
        const auto side = open.front();
        const auto status = plain(side, side, is_settled);
        if (status == MATHSDK_STATUS_OK && trace != nullptr) {
            const auto written = mathsdk::str(f);
            StepTrace steps;
            steps.operation(
                "one_sided_domain",
                mathsdk::limit_str(written, x, point),
                mathsdk::limit_str(written, x, point, side),
                failed
            );
            steps.set_data(0, {{"point", mathsdk::str(point)}, {"direction", side}, {"value", *out_result}});
            steps.append(*trace);
            *trace = steps;
        }
        return status;
    } catch (...) {
        return plain(direction, 0, false);
    }
}

} // namespace

std::optional<mathsdk::Expr> mathsdk::limit_value(const Expr &f, const Var &x, const Expr &target, int side)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = compute_limit(
        str(f).c_str(), str(x).c_str(), str(target).c_str(), side, &result, &error, nullptr
    );
    std::free(error);
    if (status != MATHSDK_STATUS_OK) {
        return std::nullopt;
    }
    const std::string text = result;
    std::free(result);
    return parse(text);
}

namespace
{

struct RealPoint
{
    SymEngine::RCP<const SymEngine::Basic> exact;
    double value;
};

bool within(double value, double lo, double hi)
{
    const auto size = [](double bound) { return std::isfinite(bound) ? std::abs(bound) : 0.0; };
    const auto slack = 1e-12 * std::max({1.0, size(lo), size(hi)});
    return value >= lo - slack && value <= hi + slack;
}

bool real_roots_between(
    const SymEngine::RCP<const SymEngine::Basic> &polynomial,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    double lo,
    double hi,
    std::vector<RealPoint> &points
)
{
    const auto base = SymEngine::is_a<SymEngine::Pow>(*polynomial) ? polynomial->get_args().front() : polynomial;
    std::vector<mathsdk::Expr> roots;
    try {
        roots = mathsdk::polynomial_roots(base, x);
    } catch (const SymEngine::NotImplementedError &) {
        return false;
    }
    const auto ratio = SymEngine::div(base, SymEngine::diff(base, x));
    for (auto root : roots) {
        double value = 0;
        try {
            if (!mathsdk::real_root(root, value)) {
                continue;
            }
        } catch (const SymEngine::NotImplementedError &) {
            // Newton's steps take away the rounding of the complex radicals.
            value = mathsdk::complex_value(root).real();
            for (int i = 0; i < 3; ++i) {
                const SymEngine::map_basic_basic at_value{{x, SymEngine::real_double(value)}};
                const auto step = SymEngine::eval_double(*SymEngine::subs(ratio, at_value));
                value -= std::isfinite(step) ? step : 0.0;
            }
            root = SymEngine::real_double(value);
        }
        if (within(value, lo, hi)) {
            points.push_back({root, value});
        }
    }
    return true;
}

bool trig_poles_between(
    const SymEngine::Basic &trig,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    double lo,
    double hi,
    std::vector<RealPoint> &points
)
{
    const auto arg = SymEngine::down_cast<const SymEngine::OneArgFunction &>(trig).get_arg();
    const auto slope = SymEngine::diff(arg, x);
    const SymEngine::map_basic_basic at_zero{{x, SymEngine::zero}};
    const auto intercept = SymEngine::subs(arg, at_zero);
    if (!SymEngine::free_symbols(*slope).empty() || !SymEngine::free_symbols(*intercept).empty()
        || SymEngine::eq(*slope, *SymEngine::zero)) {
        return false;
    }
    const bool cosine_zero = SymEngine::is_a<SymEngine::Tan>(trig) || SymEngine::is_a<SymEngine::Sec>(trig);
    SymEngine::RCP<const SymEngine::Basic> offset = SymEngine::zero;
    if (cosine_zero) {
        offset = SymEngine::div(SymEngine::pi, SymEngine::integer(2));
    }
    const auto slope_value = SymEngine::eval_double(*slope);
    const auto intercept_value = SymEngine::eval_double(*intercept);
    const auto offset_value = SymEngine::eval_double(*offset);
    const auto pi = std::acos(-1.0);
    const auto first = slope_value * lo + intercept_value;
    const auto last = slope_value * hi + intercept_value;
    const auto k_min = std::ceil((std::min(first, last) - offset_value) / pi - 1e-12);
    const auto k_max = std::floor((std::max(first, last) - offset_value) / pi + 1e-12);
    if (std::abs(k_min) > 1e15 || std::abs(k_max) > 1e15) {
        return false;
    }
    // One confirmed pole is enough, and the quadrature catches the rest.
    for (auto k = k_min; k <= k_max && k < k_min + 64; ++k) {
        const auto exact = SymEngine::div(
            SymEngine::sub(
                SymEngine::add(offset, SymEngine::mul(SymEngine::integer(static_cast<long long>(k)), SymEngine::pi)),
                intercept
            ),
            slope
        );
        points.push_back({exact, SymEngine::eval_double(*exact)});
    }
    return true;
}

struct DomainParts
{
    std::vector<SymEngine::RCP<const SymEngine::Basic>> radicands;
    std::vector<SymEngine::RCP<const SymEngine::Basic>> branch_bases;
    std::vector<SymEngine::RCP<const SymEngine::Basic>> trigs;
};

void collect_domain_parts(const SymEngine::Basic &node, DomainParts &parts)
{
    if (SymEngine::is_a<SymEngine::Pow>(node)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(node);
        if (SymEngine::is_a<SymEngine::Rational>(*power.get_exp())) {
            parts.branch_bases.push_back(power.get_base());
            if (SymEngine::down_cast<const SymEngine::Rational &>(*power.get_exp()).get_den()->as_integer_class() % 2 == 0) {
                parts.radicands.push_back(power.get_base());
            }
        } else if (SymEngine::could_extract_minus(*power.get_exp())) {
            const auto &base = *power.get_base();
            if (SymEngine::is_a<SymEngine::Cos>(base)) {
                parts.trigs.push_back(SymEngine::sec(base.get_args().front()));
            } else if (SymEngine::is_a<SymEngine::Sin>(base)) {
                parts.trigs.push_back(SymEngine::csc(base.get_args().front()));
            } else if (SymEngine::is_a<SymEngine::Cot>(base)) {
                parts.trigs.push_back(SymEngine::tan(base.get_args().front()));
            } else if (SymEngine::is_a<SymEngine::Tan>(base)) {
                parts.trigs.push_back(SymEngine::cot(base.get_args().front()));
            }
        }
    } else if (SymEngine::is_a<SymEngine::Log>(node)) {
        const auto arg = SymEngine::down_cast<const SymEngine::Log &>(node).get_arg();
        parts.branch_bases.push_back(arg);
        if (!SymEngine::is_a<SymEngine::Abs>(*arg)) {
            parts.radicands.push_back(arg);
        }
    } else if (SymEngine::is_a<SymEngine::Tan>(node) || SymEngine::is_a<SymEngine::Sec>(node)
        || SymEngine::is_a<SymEngine::Csc>(node) || SymEngine::is_a<SymEngine::Cot>(node)) {
        parts.trigs.push_back(node.rcp_from_this());
    }
    for (const auto &arg : node.get_args()) {
        collect_domain_parts(*arg, parts);
    }
}

std::complex<double> value_at(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    double point,
    const SymEngine::map_basic_basic &parameters
)
{
    auto values = parameters;
    values[x] = SymEngine::real_double(point);
    try {
        return SymEngine::eval_complex_double(*mathsdk::substitute_real(f, values));
    } catch (const SymEngine::NotImplementedError &) {
        return mathsdk::precise_value_at(SymEngine::subs(f, parameters), x, point)
            .value_or(std::numeric_limits<double>::quiet_NaN());
    } catch (const SymEngine::SymEngineException &) {
        return std::numeric_limits<double>::quiet_NaN();
    }
}

bool is_complex(const std::complex<double> &value)
{
    return std::isfinite(value.real()) && std::isfinite(value.imag())
        && std::abs(value.imag()) > 1e-12 * std::max(1.0, std::abs(value.real()));
}

int order_of_zero(
    SymEngine::RCP<const SymEngine::Basic> polynomial,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const SymEngine::RCP<const SymEngine::Basic> &point
)
{
    int order = 0;
    while (SymEngine::has_symbol(*polynomial, *x)
           && SymEngine::eq(*SymEngine::expand(SymEngine::subs(polynomial, {{x, point}})), *SymEngine::zero)) {
        polynomial = SymEngine::expand(SymEngine::diff(polynomial, x));
        ++order;
    }
    return order;
}

// A steep pole of a fraction of polynomials, such as 0 in 1/(x**3*(3*x - 2)**3),
// is missed by the evaluation in pole_at, but its order is exact.
std::optional<bool> is_pole_of_polynomials(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const SymEngine::RCP<const SymEngine::Basic> &point
)
{
    SymEngine::RCP<const SymEngine::Basic> numerator;
    SymEngine::RCP<const SymEngine::Basic> denominator;
    SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    if (SymEngine::free_symbols(*f).size() != 1 || !SymEngine::is_polynomial(*numerator, {x})
        || !SymEngine::is_polynomial(*denominator, {x})) {
        return std::nullopt;
    }
    if (!SymEngine::is_a_Number(*point) || !SymEngine::down_cast<const SymEngine::Number &>(*point).is_exact()) {
        // An irrational root, such as 2**(1/3), that is far from one of the
        // numerator.
        const SymEngine::map_basic_basic at_point{{x, point}};
        const auto top = std::abs(SymEngine::eval_complex_double(*SymEngine::subs(numerator, at_point)));
        const auto bottom = std::abs(SymEngine::eval_complex_double(*SymEngine::subs(denominator, at_point)));
        return top > 1e-6 && bottom < 1e-9 ? std::optional(true) : std::nullopt;
    }
    return order_of_zero(denominator, x, point) > order_of_zero(numerator, x, point);
}

// A pole is read from the Laurent series at the point, as math_sdk_limit
// does, and confirmed by evaluating toward it from inside the interval.
MathSdkStatus pole_at(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const RealPoint &point,
    double hi
)
{
    static const auto h = SymEngine::symbol("__mathsdk_pole_h");
    try {
        if (const auto is_pole = is_pole_of_polynomials(f, x, point.exact)) {
            return *is_pole ? MATHSDK_STATUS_DOMAIN_ERROR : MATHSDK_STATUS_OK;
        }
        if (SymEngine::is_a<SymEngine::RealDouble>(*point.exact)) {
            return MATHSDK_STATUS_NOT_IMPLEMENTED;
        }
        const SymEngine::map_basic_basic shift{{x, SymEngine::add(point.exact, h)}};
        const auto series = mathsdk::series_at_zero(
            mathsdk::with_expanded_arguments(SymEngine::subs(f, shift)),
            h,
            4
        );
        int order = 0;
        for (const auto &term : series->as_dict()) {
            if (term.first < order && !SymEngine::eq(*term.second, *SymEngine::zero)) {
                order = term.first;
            }
        }
        if (order == 0) {
            return MATHSDK_STATUS_OK;
        }
        const auto direction = point.value < hi ? 1 : -1;
        const auto sign = SymEngine::eval_double(*series->get_coeff(order)) > 0 ? 1 : -1;
        const auto side_sign = direction == -1 && order % 2 != 0 ? -sign : sign;
        const auto infinity = side_sign > 0 ? SymEngine::Inf : SymEngine::NegInf;
        return limit_confirmed_numerically(f, x, point.exact, direction, infinity)
            ? MATHSDK_STATUS_DOMAIN_ERROR
            : MATHSDK_STATUS_NOT_IMPLEMENTED;
    } catch (const std::exception &) {
        return MATHSDK_STATUS_NOT_IMPLEMENTED;
    }
}

// `edges` splits the interval where the integrand may be singular. An
// infinite bound is left out of it.
MathSdkStatus check_interval(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    double lo,
    double hi,
    std::string &reason,
    std::vector<double> &edges,
    std::optional<RealPoint> &diverges_at
)
{
    const auto parameters = sample_parameters(f, x);
    SymEngine::RCP<const SymEngine::Basic> numerator;
    SymEngine::RCP<const SymEngine::Basic> denominator;
    SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    std::vector<SymEngine::RCP<const SymEngine::Basic>> factors;
    if (SymEngine::is_a<SymEngine::Mul>(*denominator)) {
        for (const auto &factor : denominator->get_args()) {
            factors.push_back(factor);
        }
    } else {
        factors.push_back(denominator);
    }
    DomainParts domain;
    collect_domain_parts(*f, domain);
    const auto &radicands = domain.radicands;

    auto parts = factors;
    parts.insert(parts.end(), domain.branch_bases.begin(), domain.branch_bases.end());
    parts.insert(parts.end(), domain.trigs.begin(), domain.trigs.end());
    for (const auto &part : parts) {
        for (const auto &symbol : SymEngine::free_symbols(*part)) {
            if (!SymEngine::eq(*symbol, *x)) {
                reason = "whether the integral exists depends on a parameter";
                return MATHSDK_STATUS_NOT_IMPLEMENTED;
            }
        }
    }

    const SymEngine::set_basic variables{x};
    std::vector<RealPoint> zeros;
    for (const auto &base : domain.branch_bases) {
        if (SymEngine::is_polynomial(*base, variables)) {
            real_roots_between(base, x, lo, hi, zeros);
        }
    }
    const bool bounded = std::isfinite(lo) && std::isfinite(hi);
    for (const auto bound : {lo, hi}) {
        if (std::isfinite(bound)) {
            edges.push_back(bound);
        }
    }
    for (const auto &zero : zeros) {
        edges.push_back(zero.value);
    }
    if (edges.empty()) {
        edges.push_back(0.0);
    }
    std::sort(edges.begin(), edges.end());
    auto samples = edges;
    const auto first = edges.front();
    const auto last = edges.back();
    for (int i = 1; i < 64; ++i) {
        const auto far = i / (64.0 - i);
        if (bounded) {
            samples.push_back(lo + (hi - lo) * i / 64);
        }
        if (!std::isfinite(lo)) {
            samples.push_back(first - far);
        }
        if (!std::isfinite(hi)) {
            samples.push_back(last + far);
        }
    }
    for (std::size_t i = 1; i < edges.size(); ++i) {
        samples.push_back((edges[i - 1] + edges[i]) / 2);
    }
    const auto undefined_at = [&](double sample) {
        return is_complex(value_at(f, x, sample, parameters))
            || std::any_of(radicands.begin(), radicands.end(), [&](const auto &radicand) {
                   const auto value = value_at(radicand, x, sample, parameters);
                   return is_complex(value) || value.real() < -1e-12;
               });
    };
    for (const auto sample : samples) {
        if (undefined_at(sample)) {
            reason = "the integrand is not real on part of the interval";
            return MATHSDK_STATUS_DOMAIN_ERROR;
        }
    }

    std::vector<RealPoint> poles;
    for (const auto &factor : factors) {
        if (SymEngine::has_symbol(*factor, *x) && SymEngine::is_polynomial(*factor, variables)
            && !real_roots_between(factor, x, lo, hi, poles)) {
            reason = "could not find where the integrand is undefined";
            return MATHSDK_STATUS_NOT_IMPLEMENTED;
        }
    }
    // An unbounded interval holds infinitely many of them; any one that is a
    // pole settles that the integral diverges.
    const auto trigs_from = std::isfinite(lo) ? lo : last - 64;
    const auto trigs_to = std::isfinite(hi) ? hi : first + 64;
    for (const auto &trig : domain.trigs) {
        if (!trig_poles_between(*trig, x, std::min(trigs_from, trigs_to), std::max(trigs_from, trigs_to), poles)) {
            reason = "could not find where the integrand is undefined";
            return MATHSDK_STATUS_NOT_IMPLEMENTED;
        }
    }
    for (const auto &pole : poles) {
        const auto status = pole_at(f, x, pole, hi);
        if (status == MATHSDK_STATUS_DOMAIN_ERROR) {
            reason = "the integrand has a pole at " + mathsdk::str(pole.exact) + ", so the integral diverges";
            diverges_at = pole;
            return status;
        }
        // At a bound, the limit of the antiderivative decides.
        if (status != MATHSDK_STATUS_OK && !(within(pole.value, lo, lo) || within(pole.value, hi, hi))) {
            reason = "could not tell whether the integrand has a pole at " + mathsdk::str(pole.exact);
            return status;
        }
        edges.push_back(pole.value);
    }
    if (!bounded && !domain.trigs.empty()) {
        reason = "could not find where the integrand is undefined";
        return MATHSDK_STATUS_NOT_IMPLEMENTED;
    }
    std::sort(edges.begin(), edges.end());
    return MATHSDK_STATUS_OK;
}

double integrate_numerically(
    const std::function<double(double)> &integrand,
    double from,
    double to,
    double &error,
    double &l1
)
{
    auto value = std::numeric_limits<double>::quiet_NaN();
    error = std::numeric_limits<double>::infinity();
    try {
        boost::math::quadrature::tanh_sinh<double> tanh_sinh;
        double tanh_sinh_error = 0.0;
        double tanh_sinh_l1 = 0.0;
        const auto estimate = tanh_sinh.integrate(integrand, from, to, 1e-10, &tanh_sinh_error, &tanh_sinh_l1);
        if (std::isfinite(estimate)) {
            value = estimate;
            error = tanh_sinh_error;
            l1 = tanh_sinh_l1;
        }
    } catch (const std::exception &) {
    }
    if (error <= 1e-8 * l1) {
        return value;
    }
    try {
        double kronrod_error = 0.0;
        double kronrod_l1 = 0.0;
        const auto estimate = boost::math::quadrature::gauss_kronrod<double, 61>::integrate(
            integrand, from, to, 15, 1e-10, &kronrod_error, &kronrod_l1
        );
        if (std::isfinite(estimate) && kronrod_error < error) {
            value = estimate;
            error = kronrod_error;
            l1 = kronrod_l1;
        }
    } catch (const std::exception &) {
    }
    return value;
}

// An antiderivative that is wrong on this interval, or a singularity the
// checks above cannot see, shows as a quadrature that disagrees with it.
// tanh_sinh copes with singular endpoints, so the interval is split where
// the integrand may be singular; Gauss-Kronrod takes over when it oscillates.
bool confirmed_by_quadrature(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const std::vector<double> &edges,
    double sign,
    const SymEngine::RCP<const SymEngine::Basic> &value
)
{
    const auto parameters = sample_parameters(f, x);
    try {
        const auto expected = SymEngine::eval_complex_double(*SymEngine::subs(value, parameters));
        if (is_complex(expected)) {
            return false;
        }
        // The nodes next to 1 in 1/sqrt(1 - x**2) round to 1 itself, where it
        // is infinite but adds nothing to the integral. Those next to 2 in
        // 1/sqrt(-x**2 + 5*x - 6) round to the root of a negative number.
        const auto is_edge = [&](double t) {
            return std::any_of(edges.begin(), edges.end(), [&](double edge) {
                return std::abs(t - edge) <= 8 * std::numeric_limits<double>::epsilon() * std::max(1.0, std::abs(edge));
            });
        };
        const auto integrand = [&](double t) {
            const auto y = value_at(f, x, t, parameters);
            if (y.imag() == 0.0 && std::isfinite(y.real())) {
                return y.real();
            }
            return is_edge(t) ? 0.0 : std::numeric_limits<double>::quiet_NaN();
        };
        double quadrature = 0.0;
        double error = 0.0;
        double l1 = 0.0;
        for (std::size_t i = 1; i < edges.size(); ++i) {
            if (edges[i] > edges[i - 1]) {
                double piece_error = 0.0;
                double piece_l1 = 0.0;
                auto piece = integrate_numerically(integrand, edges[i - 1], edges[i], piece_error, piece_l1);
                if (!(piece_error <= 1e-7 * piece_l1)) {
                    // Singular at both ends, as 1/sqrt(1 - x**2) from -1 to 1.
                    const auto middle = edges[i - 1] + (edges[i] - edges[i - 1]) / 2;
                    double right_error = 0.0;
                    double right_l1 = 0.0;
                    piece = integrate_numerically(integrand, edges[i - 1], middle, piece_error, piece_l1)
                        + integrate_numerically(integrand, middle, edges[i], right_error, right_l1);
                    piece_error += right_error;
                    piece_l1 += right_l1;
                }
                quadrature += sign * piece;
                error += piece_error;
                l1 += piece_l1;
            }
        }
        return std::isfinite(quadrature) && error <= 1e-6 * l1
            && std::abs(quadrature - expected.real()) <= 1e-6 * l1;
    } catch (const std::exception &) {
        return false;
    }
}

bool bound_value(const mathsdk::Expr &bound, double &value)
{
    if (SymEngine::is_a_sub<SymEngine::Infty>(*bound)) {
        const auto &infinity = SymEngine::down_cast<const SymEngine::Infty &>(*bound);
        value = infinity.is_positive() ? HUGE_VAL : -HUGE_VAL;
        return infinity.is_positive() || infinity.is_negative();
    }
    value = SymEngine::eval_double(*bound);
    return std::isfinite(value);
}

// The antiderivative at a bound, or its limit from inside the interval when
// the bound is infinite or it cannot be evaluated there, as x*log(x) at 0.
MathSdkStatus value_at_bound(
    const mathsdk::Expr &antiderivative,
    const mathsdk::Var &x,
    const mathsdk::Expr &bound,
    int direction,
    mathsdk::Expr &value,
    bool &by_limit,
    std::string &reason
)
{
    if (!SymEngine::is_a_sub<SymEngine::Infty>(*bound)) {
        const SymEngine::map_basic_basic at_bound{{x, bound}};
        try {
            value = mathsdk::substitute_real(antiderivative, at_bound);
            if (mathsdk::is_finite_value(value)) {
                return MATHSDK_STATUS_OK;
            }
        } catch (const SymEngine::NotImplementedError &) {
            throw;
        } catch (const SymEngine::SymEngineException &) {
        }
    }
    by_limit = true;
    const auto behavior = mathsdk::behavior_toward(antiderivative, x, bound, direction);
    const auto place = " toward " + mathsdk::str(bound);
    if (behavior.kind == mathsdk::EndBehavior::oscillates) {
        reason = "the integral diverges: its antiderivative keeps oscillating" + place;
        return MATHSDK_STATUS_DOMAIN_ERROR;
    }
    if (behavior.kind == mathsdk::EndBehavior::unknown
        || !growth_confirmed_numerically(antiderivative, x, bound, direction, behavior.value)) {
        reason = "could not tell whether the integral converges" + place;
        return MATHSDK_STATUS_NOT_IMPLEMENTED;
    }
    value = behavior.value;
    if (SymEngine::is_a_sub<SymEngine::Infty>(*value)) {
        reason = "the integral diverges: its antiderivative tends to " + mathsdk::str(value) + place;
        return MATHSDK_STATUS_DOMAIN_ERROR;
    }
    return MATHSDK_STATUS_OK;
}

// The part of the denominator of f that is zero at a point, such as 2*x - 6
// at 3; null when there is none.
mathsdk::Expr vanishing_factor(const mathsdk::Expr &f, const mathsdk::Var &x, const mathsdk::Expr &point)
{
    mathsdk::Expr numerator;
    mathsdk::Expr denominator;
    SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    std::vector<mathsdk::Expr> candidates{denominator};
    if (SymEngine::is_a<SymEngine::Mul>(*denominator)) {
        const auto factors = denominator->get_args();
        candidates.assign(factors.begin(), factors.end());
    }
    DomainParts domain;
    collect_domain_parts(*f, domain);
    for (const auto &trig : domain.trigs) {
        const auto angle = trig->get_args().front();
        const bool cosine = SymEngine::is_a<SymEngine::Tan>(*trig) || SymEngine::is_a<SymEngine::Sec>(*trig);
        candidates.push_back(cosine ? SymEngine::cos(angle) : SymEngine::sin(angle));
    }
    const SymEngine::map_basic_basic at_point{{x, point}};
    for (auto candidate : candidates) {
        if (SymEngine::is_a<SymEngine::Pow>(*candidate)) {
            candidate = SymEngine::down_cast<const SymEngine::Pow &>(*candidate).get_base();
        }
        if (!SymEngine::has_symbol(*candidate, *x)) {
            continue;
        }
        try {
            const auto value = SymEngine::expand(SymEngine::subs(candidate, at_point));
            if (SymEngine::free_symbols(*value).empty() && std::abs(SymEngine::eval_double(*value)) < 1e-9) {
                return candidate;
            }
        } catch (const std::exception &) {
        }
    }
    return mathsdk::Expr();
}

boost::json::object limit_data(const mathsdk::Expr &point, int direction, const std::optional<std::string> &value)
{
    boost::json::object data;
    data["point"] = mathsdk::str(point);
    data["direction"] = SymEngine::is_a_sub<SymEngine::Infty>(*point) ? 0 : direction;
    data["value"] = value ? boost::json::value(*value) : boost::json::value(nullptr);
    return data;
}

struct DefiniteIntegral
{
    mathsdk::Expr integrand;
    mathsdk::Var x;
    mathsdk::Expr lower;
    mathsdk::Expr upper;
    double lower_value;
    double upper_value;

    std::string str() const
    {
        return "Integral(" + mathsdk::str(integrand) + ", " + x->get_name() + ", " + mathsdk::str(lower) + ", "
            + mathsdk::str(upper) + ")";
    }
};

// Where the integral diverges, its antiderivative, the limit there and the
// conclusion. One side is enough. The antiderivative may be null, and its
// limit is left out when it cannot be told.
void trace_divergence(
    const DefiniteIntegral &integral,
    const RealPoint &point,
    const mathsdk::Expr &antiderivative,
    const StepTrace &antiderivative_steps,
    StepTrace &trace
)
{
    const auto at = [&](double bound) {
        return point.value == bound || (std::isfinite(bound) && within(point.value, bound, bound));
    };
    const bool at_lower = at(integral.lower_value);
    const bool at_upper = !at_lower && at(integral.upper_value);
    boost::json::object where;
    where["point"] = mathsdk::str(point.exact);
    where["position"] = at_lower ? "lower_bound" : at_upper ? "upper_bound" : "inside";

    const auto factor = vanishing_factor(integral.integrand, integral.x, point.exact);
    if (!factor.is_null()) {
        const auto name = integral.x->get_name();
        trace.add("singular_point", mathsdk::str(factor) + " = 0", name + " = " + mathsdk::str(point.exact), true);
        trace.set_data(trace.size() - 1, where);
    }
    if (!antiderivative.is_null()) {
        trace.append(antiderivative_steps);
        using mathsdk::EndBehavior;
        const int from_start = integral.lower_value < integral.upper_value ? -1 : 1;
        const auto sides = at_lower ? std::vector<int>{-from_start}
            : at_upper              ? std::vector<int>{from_start}
                                    : std::vector<int>{from_start, -from_start};
        for (const auto side : sides) {
            const auto behavior = mathsdk::behavior_toward(antiderivative, integral.x, point.exact, side);
            const bool infinite = behavior.kind == EndBehavior::limit
                && SymEngine::is_a_sub<SymEngine::Infty>(*behavior.value)
                && growth_confirmed_numerically(antiderivative, integral.x, point.exact, side, behavior.value);
            if (!infinite && behavior.kind != EndBehavior::oscillates) {
                continue;
            }
            const auto value = infinite ? std::optional(mathsdk::str(behavior.value)) : std::nullopt;
            trace.add(
                at_lower ? "limit_at_lower_bound" : at_upper ? "limit_at_upper_bound" : "limit_at_singular_point",
                "Limit(" + mathsdk::str(antiderivative) + ", " + integral.x->get_name() + ", "
                    + mathsdk::str(point.exact) + ")",
                value.value_or("DoesNotExist"),
                true
            );
            trace.set_data(trace.size() - 1, limit_data(point.exact, side, value));
            break;
        }
    }
    trace.add("integral_diverges", integral.str(), "Diverges", true);
    trace.set_data(trace.size() - 1, where);
}

MathSdkStatus compute_integral(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_error,
    StepTrace *trace,
    mathsdk::IntegralMethod method = mathsdk::IntegralMethod::any
) noexcept;

// Without the ones that have another inside, left for the integral of each
// piece.
bool collect_absolute_values(const mathsdk::Expr &expr, const mathsdk::Var &x, std::vector<mathsdk::Expr> &found)
{
    bool has_one = false;
    for (const auto &arg : expr->get_args()) {
        has_one = collect_absolute_values(arg, x, found) || has_one;
    }
    if (has_one || !SymEngine::is_a<SymEngine::Abs>(*expr) || !SymEngine::has_symbol(*expr, *x)) {
        return has_one;
    }
    if (std::none_of(found.begin(), found.end(), [&](const auto &each) { return SymEngine::eq(*each, *expr); })) {
        found.push_back(expr);
    }
    return true;
}

std::vector<mathsdk::Expr> roots_of_variable(const mathsdk::Expr &g, const mathsdk::Var &x)
{
    std::vector<mathsdk::Expr> found;
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*g)) {
        const auto args = power->get_args();
        if (SymEngine::is_a<SymEngine::Rational>(*args.back()) && SymEngine::has_symbol(*args.front(), *x)) {
            found.push_back(power);
        }
    }
    return found;
}

// a**n - (-b)**n*q for a + b*q**(1/n), which is zero wherever that one is and
// maybe at more points; null when it leaves as many roots as there were.
mathsdk::Expr without_root(const mathsdk::Expr &g, const mathsdk::Var &x)
{
    constexpr long max_index = 6;
    static const auto t = SymEngine::symbol("__mathsdk_root");
    const auto roots = roots_of_variable(g, x);
    for (const auto &root : roots) {
        const auto args = root->get_args();
        const auto index = SymEngine::down_cast<const SymEngine::Rational &>(*args.back()).get_den();
        const auto in_root = SymEngine::subs(g, {{root, t}});
        const auto b = SymEngine::diff(in_root, t);
        if (SymEngine::has_symbol(*b, *t) || SymEngine::down_cast<const SymEngine::Integer &>(*index).as_int() > max_index) {
            continue;
        }
        const auto a = SymEngine::subs(in_root, {{t, SymEngine::zero}});
        const auto out = SymEngine::expand(SymEngine::sub(
            SymEngine::pow(a, index),
            SymEngine::mul(SymEngine::pow(SymEngine::neg(b), index), SymEngine::pow(root, index))
        ));
        if (roots_of_variable(out, x).size() < roots.size()) {
            return out;
        }
    }
    return mathsdk::Expr();
}

// Every point between lo and hi where g may change sign. False when they
// cannot be found exactly.
bool zeros_between(
    const mathsdk::Expr &g,
    const mathsdk::Var &x,
    double lo,
    double hi,
    std::vector<RealPoint> &points
)
{
    if (!SymEngine::has_symbol(*g, *x)) {
        return true;
    }
    if (SymEngine::is_a<SymEngine::Mul>(*g)) {
        const auto factors = g->get_args();
        return std::all_of(factors.begin(), factors.end(), [&](const auto &factor) {
            return zeros_between(factor, x, lo, hi, points);
        });
    }
    if (SymEngine::is_a<SymEngine::Pow>(*g)) {
        return zeros_between(SymEngine::down_cast<const SymEngine::Pow &>(*g).get_base(), x, lo, hi, points);
    }
    if (SymEngine::is_polynomial(*g, {x})) {
        return real_roots_between(g, x, lo, hi, points);
    }
    mathsdk::Expr numerator;
    mathsdk::Expr denominator;
    SymEngine::as_numer_denom(g, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    if (SymEngine::has_symbol(*denominator, *x)) {
        return zeros_between(numerator, x, lo, hi, points) && zeros_between(denominator, x, lo, hi, points);
    }
    if (SymEngine::is_a<SymEngine::Add>(*g)) {
        const auto [factor, rest] = mathsdk::without_common_factor(g, x);
        if (!factor.is_null()) {
            return zeros_between(factor, x, lo, hi, points) && zeros_between(rest, x, lo, hi, points);
        }
        const auto rational = without_root(g, x);
        if (!rational.is_null()) {
            return zeros_between(rational, x, lo, hi, points);
        }
    }
    if (SymEngine::is_a<SymEngine::Cot>(*g)) {
        return zeros_between(SymEngine::cos(g->get_args().front()), x, lo, hi, points);
    }
    if (SymEngine::is_a<SymEngine::Log>(*g)) {
        const auto inside = g->get_args().front();
        return zeros_between(SymEngine::expand(SymEngine::sub(inside, SymEngine::one)), x, lo, hi, points);
    }
    if (SymEngine::is_a<SymEngine::ATan>(*g) || SymEngine::is_a<SymEngine::ASin>(*g)
        || SymEngine::is_a<SymEngine::Sinh>(*g) || SymEngine::is_a<SymEngine::Tanh>(*g)) {
        return zeros_between(g->get_args().front(), x, lo, hi, points);
    }

    const auto equation = [](const mathsdk::Expr &expr) { return mathsdk::str(expr) + " = 0"; };
    std::vector<mathsdk::Expr> roots;
    if (mathsdk::exponential_roots(equation(g), g, x, roots, nullptr)
        || mathsdk::logarithmic_roots(equation(g), g, x, roots, nullptr)) {
        for (const auto &root : roots) {
            const auto value = SymEngine::eval_complex_double(*root);
            if (!is_complex(value) && within(value.real(), lo, hi)) {
                points.push_back({root, value.real()});
            }
        }
        return true;
    }
    if (!std::isfinite(lo) || !std::isfinite(hi)) {
        return false;
    }
    for (const auto &family : mathsdk::trigonometric_families(equation(g), {}, x, nullptr)) {
        const auto value = SymEngine::eval_double(*family.value);
        const auto period = SymEngine::eval_double(*family.period);
        for (auto k = std::ceil((lo - value) / period - 1e-9); value + k * period <= hi + 1e-9; ++k) {
            const auto exact = SymEngine::expand(SymEngine::add(
                family.value, SymEngine::mul(SymEngine::integer(static_cast<long long>(k)), family.period)
            ));
            const bool is_decimal = SymEngine::is_a<SymEngine::RealDouble>(*family.value);
            points.push_back({is_decimal ? family.value : exact, value + k * period});
        }
    }
    return true;
}

// 1 or -1, or 0 when g changes sign between lo and hi.
int sign_between(const mathsdk::Expr &g, const mathsdk::Var &x, double lo, double hi)
{
    int sign = 0;
    for (int i = 1; i < 64; ++i) {
        const auto far = i / (64.0 - i);
        const auto t = (i - 32) / 33.0;
        const auto point = std::isfinite(lo) ? (std::isfinite(hi) ? lo + (hi - lo) * i / 64 : lo + far)
            : std::isfinite(hi)              ? hi - far
                                             : t / (1 - std::abs(t));
        const auto value = value_at(g, x, point, {});
        if (is_complex(value) || !(std::abs(value.real()) > 1e-12)) {
            continue;
        }
        const int each = value.real() > 0 ? 1 : -1;
        if (sign != 0 && each != sign) {
            return 0;
        }
        sign = each;
    }
    return sign;
}

// The integral of abs(g) as the sum of the ones of g and -g between the points
// where g changes sign. It is MATHSDK_STATUS_NOT_IMPLEMENTED, with no message,
// when these or one of the integrals cannot be found.
MathSdkStatus integrate_absolute_values(
    const DefiniteIntegral &integral,
    std::vector<double> edges,
    char **out_result,
    char **out_error,
    StepTrace *trace
)
{
    constexpr std::size_t max_pieces = 32;
    const auto &f = integral.integrand;
    const auto &x = integral.x;
    std::vector<mathsdk::Expr> values;
    collect_absolute_values(f, x, values);
    if (values.empty()) {
        return MATHSDK_STATUS_NOT_IMPLEMENTED;
    }
    const auto lo = std::min(integral.lower_value, integral.upper_value);
    const auto hi = std::max(integral.lower_value, integral.upper_value);
    const bool forward = integral.lower_value <= integral.upper_value;
    std::vector<mathsdk::Expr> insides;
    std::vector<RealPoint> zeros;
    for (const auto &value : values) {
        const auto inside = value->get_args().front();
        insides.push_back(
            mathsdk::starts_negative(inside) ? mathsdk::distributed(SymEngine::minus_one, inside) : inside
        );
        try {
            if (SymEngine::free_symbols(*insides.back()).size() != 1
                || !zeros_between(insides.back(), x, lo, hi, zeros)) {
                return MATHSDK_STATUS_NOT_IMPLEMENTED;
            }
            DomainParts domain;
            collect_domain_parts(*insides.back(), domain);
            for (const auto &trig : domain.trigs) {
                if (!std::isfinite(lo) || !std::isfinite(hi) || !trig_poles_between(*trig, x, lo, hi, zeros)) {
                    return MATHSDK_STATUS_NOT_IMPLEMENTED;
                }
            }
        } catch (const SymEngine::SymEngineException &) {
            return MATHSDK_STATUS_NOT_IMPLEMENTED;
        }
    }
    std::sort(zeros.begin(), zeros.end(), [](const auto &a, const auto &b) { return a.value < b.value; });
    std::vector<RealPoint> points{{forward ? integral.lower : integral.upper, lo}};
    for (const auto &zero : zeros) {
        if (!within(zero.value, lo, points.back().value) && !within(zero.value, hi, hi)) {
            points.push_back(zero);
        }
    }
    points.push_back({forward ? integral.upper : integral.lower, hi});

    const auto signs_after = [&](std::size_t i) {
        std::vector<int> signs;
        for (const auto &inside : insides) {
            signs.push_back(sign_between(inside, x, points[i].value, points[i + 1].value));
        }
        return signs;
    };
    std::vector<std::vector<int>> signs{signs_after(0)};
    for (std::size_t i = 1; i + 1 < points.size();) {
        auto next = signs_after(i);
        if (next == signs.back()) {
            points.erase(points.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            signs.push_back(std::move(next));
            ++i;
        }
    }
    const bool is_exact = std::none_of(points.begin(), points.end(), [](const auto &point) {
        return SymEngine::is_a<SymEngine::RealDouble>(*point.exact);
    });
    const bool has_signs = std::all_of(signs.begin(), signs.end(), [](const auto &each) {
        return std::find(each.begin(), each.end(), 0) == each.end();
    });
    if (!is_exact || !has_signs || signs.size() > max_pieces) {
        return MATHSDK_STATUS_NOT_IMPLEMENTED;
    }

    std::vector<DefiniteIntegral> pieces;
    for (std::size_t i = 0; i < signs.size(); ++i) {
        SymEngine::map_basic_basic without;
        for (std::size_t k = 0; k < values.size(); ++k) {
            without[values[k]] = signs[i][k] > 0 ? insides[k] : mathsdk::distributed(SymEngine::minus_one, insides[k]);
        }
        const auto &from = points[forward ? i : i + 1];
        const auto &to = points[forward ? i + 1 : i];
        pieces.push_back({SymEngine::subs(f, without), x, from.exact, to.exact, from.value, to.value});
    }
    if (!forward) {
        std::reverse(pieces.begin(), pieces.end());
    }

    StepTrace steps;
    for (std::size_t k = 0; trace != nullptr && k < values.size(); ++k) {
        std::vector<mathsdk::Expr> changes;
        for (std::size_t i = 1; i < signs.size(); ++i) {
            // It also changes sign where it is undefined, as tan(x) at pi/2.
            const bool is_zero = std::abs(value_at(insides[k], x, points[i].value, {})) < 1e-6;
            if (is_zero && signs[i][k] != signs[i - 1][k]) {
                changes.push_back(points[i].exact);
            }
        }
        if (!changes.empty()) {
            steps.add("absolute_value_zeros", mathsdk::str(insides[k]) + " = 0", mathsdk::roots_str(x, changes), true);
        }
    }
    std::string sum;
    for (const auto &piece : pieces) {
        sum += (sum.empty() ? "" : " + ") + piece.str();
    }
    steps.add("split_absolute_value", integral.str(), sum, true);

    mathsdk::Expr total = SymEngine::zero;
    std::string addition;
    for (const auto &piece : pieces) {
        char *result = nullptr;
        char *error = nullptr;
        StepTrace piece_steps;
        const auto status = compute_integral(
            mathsdk::str(piece.integrand).c_str(),
            x->get_name().c_str(),
            mathsdk::str(piece.lower).c_str(),
            mathsdk::str(piece.upper).c_str(),
            &result,
            &error,
            trace == nullptr ? nullptr : &piece_steps
        );
        const std::string text(result == nullptr ? "" : result);
        std::free(result);
        steps.append(piece_steps);
        if (status == MATHSDK_STATUS_DOMAIN_ERROR) {
            *out_error = error;
            if (trace != nullptr && !piece_steps.empty()) {
                auto where = steps.data(steps.size() - 1);
                const auto *point = where.if_contains("point");
                if (point != nullptr && point->is_string()) {
                    double at = 0.0;
                    bound_value(mathsdk::parse(std::string(point->get_string())), at);
                    where["position"] = at == integral.lower_value ? "lower_bound"
                        : at == integral.upper_value               ? "upper_bound"
                                                                   : "inside";
                }
                steps.add("integral_diverges", integral.str(), "Diverges", true);
                steps.set_data(steps.size() - 1, std::move(where));
                *trace = steps;
            }
            return status;
        }
        std::free(error);
        if (status != MATHSDK_STATUS_OK) {
            return MATHSDK_STATUS_NOT_IMPLEMENTED;
        }
        total = SymEngine::add(total, mathsdk::parse(text));
        addition += (addition.empty() ? "" : " + ") + mathsdk::wrap(text);
    }
    const auto all_values = SymEngine::atoms<SymEngine::Abs>(*f);
    const bool is_nested = std::any_of(all_values.begin(), all_values.end(), [&](const auto &value) {
        return SymEngine::has_symbol(*value, *x)
            && std::none_of(values.begin(), values.end(), [&](const auto &each) { return SymEngine::eq(*each, *value); });
    });
    // One inside another has its own zeros, which the pieces have checked.
    if (!is_nested && !edges.empty() && std::isfinite(lo) && std::isfinite(hi) && lo < hi) {
        for (const auto &point : points) {
            edges.push_back(point.value);
        }
        std::sort(edges.begin(), edges.end());
        if (!confirmed_by_quadrature(f, x, edges, forward ? 1.0 : -1.0, total)) {
            return MATHSDK_STATUS_NOT_IMPLEMENTED;
        }
    }
    const auto result = mathsdk::str(total);
    if (pieces.size() > 1) {
        steps.add("add_pieces", addition, result, true);
    }
    if (trace != nullptr) {
        *trace = steps;
    }
    return write_result(result, out_result, out_error);
}

// What was cancelled while parsing, as sqrt(x)**2 from -1 to 1.
bool is_undefined_between(const std::string &expression, const mathsdk::Var &x, double from, double to)
{
    mathsdk::TypedDomain domain;
    try {
        domain = mathsdk::typed_domain(mathsdk::decimals_as_fractions(expression), {x});
    } catch (const SymEngine::NotImplementedError &) {
        return false;
    }
    const double start = std::max(std::min(from, to), -100.0);
    const double end = std::min(std::max(from, to), 100.0);
    for (const auto *parts : {&domain.radicands, &domain.logarithms}) {
        for (const auto &part : *parts) {
            const auto letters = SymEngine::free_symbols(*part);
            if (letters.size() != 1 || !SymEngine::eq(**letters.begin(), *x)) {
                continue;
            }
            for (int i = 1; i < 256 && start < end; ++i) {
                const double place = start + (end - start) * i / 256;
                const auto value = value_at(part, x, place, {});
                if (!is_complex(value) && value.real() < 0
                    && mathsdk::sign_near(part, x, {mathsdk::typed_fraction(place)}).value_or(0) < 0) {
                    return true;
                }
            }
        }
    }
    return false;
}

MathSdkStatus compute_integral(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_error,
    StepTrace *trace,
    mathsdk::IntegralMethod method
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression and variable are required",
            out_error
        );
    }
    const bool has_lower = !is_blank(lower_bound);
    const bool has_upper = !is_blank(upper_bound);
    if (has_lower != has_upper) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "lower_bound and upper_bound must both be provided or both omitted",
            out_error
        );
    }

    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        StepTrace antiderivative_steps;
        const auto antiderivative = mathsdk::try_integrate(
            parsed_expr,
            symbol,
            trace == nullptr ? nullptr : &antiderivative_steps,
            method
        );
        if (antiderivative.is_null() && method != mathsdk::IntegralMethod::any) {
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "the integral does not have that method", out_error);
        }
        const auto no_antiderivative = [&] {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "No antiderivative found with the supported rule set "
                "(powers, exp/log, trigonometric, hyperbolic and inverse functions, "
                "roots of quadratics, substitution, polynomial division, "
                "partial fractions, integration by parts)",
                out_error
            );
        };
        if (antiderivative.is_null() && !has_lower) {
            return no_antiderivative();
        }

        if (!has_lower) {
            const auto integral = mathsdk::integral_str(parsed_expr, symbol);
            const auto result = mathsdk::str(antiderivative) + " + C";
            explain(trace, "integrate", integral, result, [&](StepTrace &steps) {
                steps = antiderivative_steps;
                steps.add("add_constant", mathsdk::str(antiderivative), result, true);
            });
            return write_result(result, out_result, out_error);
        }

        const auto lower = mathsdk::parse(lower_bound);
        const auto upper = mathsdk::parse(upper_bound);
        if (!SymEngine::free_symbols(*lower).empty() || !SymEngine::free_symbols(*upper).empty()) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "lower_bound and upper_bound must be numbers",
                out_error
            );
        }
        double lower_value = 0.0;
        double upper_value = 0.0;
        if (!bound_value(lower, lower_value) || !bound_value(upper, upper_value)
            || (std::isinf(lower_value) && lower_value == upper_value)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "lower_bound and upper_bound must be numbers, oo or -oo, and not the same infinity",
                out_error
            );
        }
        if (is_undefined_between(expression, symbol, lower_value, upper_value)) {
            return write_error(
                MATHSDK_STATUS_DOMAIN_ERROR, "the integrand is not real on part of the interval", out_error
            );
        }
        const DefiniteIntegral integral{parsed_expr, symbol, lower, upper, lower_value, upper_value};
        std::string reason;
        const auto diverges = [&](const RealPoint &point) {
            explain(trace, "integral_diverges", integral.str(), "Diverges", [&](StepTrace &steps) {
                trace_divergence(integral, point, antiderivative, antiderivative_steps, steps);
            });
            return write_error(MATHSDK_STATUS_DOMAIN_ERROR, reason.c_str(), out_error);
        };
        std::vector<double> edges;
        std::optional<RealPoint> pole;
        const auto domain = check_interval(
            parsed_expr,
            symbol,
            std::min(lower_value, upper_value),
            std::max(lower_value, upper_value),
            reason,
            edges,
            pole
        );
        if (pole) {
            return diverges(*pole);
        }
        if (antiderivative.is_null() && domain != MATHSDK_STATUS_DOMAIN_ERROR) {
            const auto status = integrate_absolute_values(
                integral, domain == MATHSDK_STATUS_OK ? edges : std::vector<double>(), out_result, out_error, trace
            );
            return status == MATHSDK_STATUS_NOT_IMPLEMENTED ? no_antiderivative() : status;
        }
        if (domain != MATHSDK_STATUS_OK) {
            return write_error(domain, reason.c_str(), out_error);
        }

        const bool forward = lower_value < upper_value;
        mathsdk::Expr value_at_upper;
        mathsdk::Expr value_at_lower;
        bool upper_by_limit = false;
        bool lower_by_limit = false;
        const int upper_side = forward ? -1 : 1;
        RealPoint unsettled{upper, upper_value};
        auto settled = value_at_bound(antiderivative, symbol, upper, upper_side, value_at_upper, upper_by_limit, reason);
        if (settled == MATHSDK_STATUS_OK) {
            unsettled = {lower, lower_value};
            settled = value_at_bound(antiderivative, symbol, lower, -upper_side, value_at_lower, lower_by_limit, reason);
        }
        if (settled == MATHSDK_STATUS_DOMAIN_ERROR) {
            return diverges(unsettled);
        }
        if (settled != MATHSDK_STATUS_OK) {
            return write_error(settled, reason.c_str(), out_error);
        }
        const auto definite_value = SymEngine::add(
            value_at_upper, mathsdk::distributed(SymEngine::minus_one, value_at_lower)
        );

        // Past the last edge the integrand has no singularity left, so up to
        // an infinite bound it is enough to check the antiderivative a way in.
        const auto checked_at = [&](double bound, const mathsdk::Expr &value) {
            if (std::isfinite(bound)) {
                return value;
            }
            const auto point = bound > 0 ? edges.back() + 8.0 : edges.front() - 8.0;
            edges.insert(bound > 0 ? edges.end() : edges.begin(), point);
            const SymEngine::map_basic_basic at_point{{symbol, SymEngine::real_double(point)}};
            return mathsdk::substitute_real(antiderivative, at_point);
        };
        const auto checked_upper = checked_at(upper_value, value_at_upper);
        const auto checked_lower = checked_at(lower_value, value_at_lower);
        if (lower_value != upper_value
            && !confirmed_by_quadrature(
                parsed_expr, symbol, edges, forward ? 1.0 : -1.0, SymEngine::sub(checked_upper, checked_lower)
            )) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "the value could not be confirmed by numerical integration",
                out_error
            );
        }

        const auto result = mathsdk::str(definite_value);
        explain(
            trace,
            "integrate",
            integral.str(),
            result,
            [&](StepTrace &steps) {
                steps = antiderivative_steps;
                const auto name = symbol->get_name();
                const auto f = mathsdk::str(antiderivative);
                const auto evaluated = [&](const mathsdk::Expr &bound, bool by_limit) {
                    return by_limit ? "Limit(" + f + ", " + name + ", " + mathsdk::str(bound) + ")"
                                    : mathsdk::replace_symbol(f, name, mathsdk::str(bound));
                };
                steps.add(
                    upper_by_limit ? "limit_at_upper_bound" : "evaluate_upper_bound",
                    evaluated(upper, upper_by_limit),
                    mathsdk::str(value_at_upper),
                    true
                );
                if (upper_by_limit) {
                    steps.set_data(steps.size() - 1, limit_data(upper, upper_side, mathsdk::str(value_at_upper)));
                }
                steps.add(
                    lower_by_limit ? "limit_at_lower_bound" : "evaluate_lower_bound",
                    evaluated(lower, lower_by_limit),
                    mathsdk::str(value_at_lower),
                    true
                );
                if (lower_by_limit) {
                    steps.set_data(steps.size() - 1, limit_data(lower, -upper_side, mathsdk::str(value_at_lower)));
                }
                steps.add(
                    "subtract_bounds",
                    mathsdk::wrap(mathsdk::str(value_at_upper)) + " - "
                        + mathsdk::wrap(mathsdk::str(value_at_lower)),
                    result,
                    true
                );
            }
        );
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

// With the result of `compute_integral`: another path can lead to -cos(x)**2/2
// where that one is sin(x)**2/2.
MathSdkStatus compute_integral_by(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    const char *method,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    using mathsdk::IntegralMethod;
    const std::string chosen = method == nullptr ? "" : method;
    const auto integral_method = chosen == "substitution" ? IntegralMethod::substitution
        : chosen == "by_parts"                            ? IntegralMethod::by_parts
        : chosen == "partial_fractions"                   ? IntegralMethod::partial_fractions
        : chosen == "expansion"                           ? IntegralMethod::expansion
                                                          : IntegralMethod::any;
    if (integral_method == IntegralMethod::any) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "method must be \"substitution\", \"by_parts\", \"partial_fractions\" or \"expansion\"",
            out_error
        );
    }
    char *plain = nullptr;
    auto status = compute_integral(expression, variable, lower_bound, upper_bound, &plain, out_error, nullptr);
    if (status != MATHSDK_STATUS_OK) {
        return status;
    }
    status = compute_integral(
        expression, variable, lower_bound, upper_bound, out_result, out_error, trace, integral_method
    );
    if (status != MATHSDK_STATUS_OK || std::strcmp(plain, *out_result) == 0) {
        std::free(plain);
        return status;
    }
    const std::string reached = *out_result;
    std::free(*out_result);
    *out_result = plain;
    try {
        const std::string wanted = plain;
        const std::string constant = is_blank(lower_bound) ? " + C" : "";
        const auto without_constant = [&](const std::string &text) {
            return mathsdk::parse(text.substr(0, text.size() - constant.size()));
        };
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(mathsdk::parse(variable));
        const auto difference = mathsdk::constant_between(without_constant(reached), without_constant(wanted), symbol);
        const bool is_same = !difference.is_null() && SymEngine::eq(*difference, *SymEngine::zero);
        if (is_same || (!difference.is_null() && !constant.empty())) {
            trace->add(is_same ? "simplify" : "join_constant", reached, wanted, true);
            if (!is_same) {
                trace->set_data(trace->size() - 1, {{"constant", mathsdk::str(difference)}});
            }
            return MATHSDK_STATUS_OK;
        }
    } catch (const std::exception &) {
    }
    std::free(*out_result);
    *out_result = nullptr;
    return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "the method leads to another form of the integral", out_error);
}

// Where a denominator, a radicand or an absolute value may be 0. Any point can be
// one, so those that cannot be found are left out.
std::vector<mathsdk::Expr> possible_cuts(const mathsdk::Expr &f, const mathsdk::Var &x)
{
    std::vector<mathsdk::Expr> cuts{SymEngine::zero};
    SymEngine::set_basic parts;
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*f)) {
        const auto args = power->get_args();
        if (SymEngine::is_a_Number(*args.back())
            && (!SymEngine::is_a<SymEngine::Integer>(*args.back())
                || SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).is_negative())) {
            parts.insert(args.front());
        }
    }
    for (const auto &each : SymEngine::atoms<SymEngine::Abs>(*f)) {
        parts.insert(each->get_args().front());
    }
    for (const auto &part : parts) {
        if (!SymEngine::has_symbol(*part, *x)) {
            continue;
        }
        try {
            for (const auto &zero : mathsdk::zeros_and_breakpoints(part, x).zeros) {
                if (!zero.rounded) {
                    cuts.push_back(zero.value);
                }
            }
        } catch (const std::exception &) {
        }
    }
    std::sort(cuts.begin(), cuts.end(), [](const auto &a, const auto &b) {
        return SymEngine::eval_double(*a) < SymEngine::eval_double(*b);
    });
    return cuts;
}

struct IntegralValue
{
    // Null when only its bounds are known.
    mathsdk::Expr exact;
    mathsdk::Interval bounds;
};

// A definite integral, or why it has no value. It throws too.
MathSdkStatus find_integral_value(
    const std::string &expression,
    const std::string &variable,
    const std::string &lower_bound,
    const std::string &upper_bound,
    IntegralValue &found,
    char **out_error
)
{
    const auto text = mathsdk::decimals_as_fractions(expression);
    const auto lower_text = mathsdk::decimals_as_fractions(lower_bound);
    const auto upper_text = mathsdk::decimals_as_fractions(upper_bound);
    // It says when the integral has no value, and it checks the arguments.
    char *result = nullptr;
    const auto status = compute_integral(
        text.c_str(), variable.c_str(), lower_text.c_str(), upper_text.c_str(), &result, out_error, nullptr
    );
    if (status == MATHSDK_STATUS_OK) {
        const std::string exact = result;
        std::free(result);
        found.exact = mathsdk::parse(exact);
        return status;
    }
    if (status != MATHSDK_STATUS_NOT_IMPLEMENTED) {
        return status;
    }
    std::free(*out_error);
    *out_error = nullptr;

    const auto f = mathsdk::parse(text);
    const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(mathsdk::parse(variable));
    const auto lower = mathsdk::parse(lower_text);
    const auto upper = mathsdk::parse(upper_text);
    for (const auto &part : {f, lower, upper}) {
        for (const auto &symbol : SymEngine::free_symbols(*part)) {
            if (!SymEngine::eq(*symbol, *x)) {
                throw SymEngine::NotImplementedError("the integral depends on " + mathsdk::str(symbol));
            }
        }
    }
    double from = 0;
    double to = 0;
    bound_value(lower, from);
    bound_value(upper, to);
    const bool forward = from < to;
    found.bounds = mathsdk::integral_bounds(
        f, x, forward ? lower : upper, forward ? upper : lower, possible_cuts(f, x)
    );
    if (!forward) {
        found.bounds = -found.bounds;
    }
    return MATHSDK_STATUS_OK;
}

MathSdkStatus write_approximation(const std::pair<std::string, int> &found, char **out_result, char **out_error)
{
    return write_result(
        boost::json::serialize(boost::json::object{{"value", found.first}, {"digits", found.second}}),
        out_result,
        out_error
    );
}

constexpr int exact_digits = 15;

MathSdkStatus compute_integral_numeric(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }
    *out_result = nullptr;
    *out_error = nullptr;
    if (is_blank(expression) || is_blank(variable) || is_blank(lower_bound) || is_blank(upper_bound)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression, variable, lower_bound and upper_bound are required",
            out_error
        );
    }

    try {
        IntegralValue found;
        const auto status = find_integral_value(expression, variable, lower_bound, upper_bound, found, out_error);
        if (status != MATHSDK_STATUS_OK) {
            return status;
        }
        return write_approximation(
            found.exact.is_null() ? mathsdk::proven_digits(found.bounds)
                                  : std::pair(mathsdk::digits_of(found.exact, exact_digits), exact_digits),
            out_result,
            out_error
        );
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

// Takes each `Integral(f, x, a, b)` out of the text, and leaves a name there.
// The same integral has the same name. Every one is found before the text is
// parsed, which would forget one that is cancelled or multiplied by 0.
std::string without_integrals(const std::string &text, std::map<std::vector<std::string>, std::string> &names)
{
    const std::string head = "Integral(";
    std::string out;
    for (std::size_t i = 0; i < text.size();) {
        const bool is_start = i == 0 || !(std::isalnum(static_cast<unsigned char>(text[i - 1])) || text[i - 1] == '_');
        if (!is_start || text.compare(i, head.size(), head) != 0) {
            out += text[i++];
            continue;
        }
        std::vector<std::string> parts{""};
        int depth = 1;
        for (i += head.size(); i < text.size(); ++i) {
            const char c = text[i];
            depth += c == '(' ? 1 : c == ')' ? -1 : 0;
            if (depth == 0) {
                break;
            }
            if (c == ',' && depth == 1) {
                parts.emplace_back();
            } else {
                parts.back() += c;
            }
        }
        if (depth != 0 || parts.size() != 4) {
            throw SymEngine::ParseError("an integral is written as Integral(f, x, a, b)");
        }
        for (const auto &part : parts) {
            if (part.find(head) != std::string::npos) {
                throw SymEngine::NotImplementedError("an integral inside another one");
            }
        }
        ++i;
        const auto name = names.emplace(parts, "mathsdk_integral_" + std::to_string(names.size())).first->second;
        out += "(" + name + ")";
    }
    return out;
}

MathSdkStatus compute_evaluate_integrals(const char *expression, char **out_result, char **out_error) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }
    *out_result = nullptr;
    *out_error = nullptr;
    if (is_blank(expression)) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "expression is required", out_error);
    }

    try {
        if (std::string(expression).find("mathsdk_integral_") != std::string::npos) {
            throw SymEngine::NotImplementedError("mathsdk_integral_ is a reserved name");
        }
        std::map<std::vector<std::string>, std::string> names;
        const auto text = mathsdk::decimals_as_fractions(without_integrals(expression, names));
        const auto outline = mathsdk::parse(text);
        std::vector<mathsdk::Var> unknowns;
        for (const auto &[parts, name] : names) {
            unknowns.push_back(SymEngine::symbol(name));
        }
        for (const auto &symbol : SymEngine::free_symbols(*outline)) {
            if (std::none_of(unknowns.begin(), unknowns.end(), [&](const auto &each) {
                    return SymEngine::eq(*each, *symbol);
                })) {
                throw SymEngine::NotImplementedError("the expression depends on " + mathsdk::str(symbol));
            }
        }

        SymEngine::map_basic_basic exact;
        std::map<std::string, mathsdk::Interval> bounds;
        for (const auto &[parts, name] : names) {
            IntegralValue found;
            const auto status = find_integral_value(parts[0], parts[1], parts[2], parts[3], found, out_error);
            if (status != MATHSDK_STATUS_OK) {
                return status;
            }
            if (found.exact.is_null()) {
                bounds.emplace(name, found.bounds);
            } else if (!SymEngine::free_symbols(*found.exact).empty()) {
                throw SymEngine::NotImplementedError("an integral has letters");
            } else {
                exact.emplace(SymEngine::symbol(name), found.exact);
            }
        }

        // What was cancelled while parsing, as the same integral over itself.
        const auto size_of = [&](const mathsdk::Expr &part) {
            return mathsdk::value_bounds(SymEngine::subs(part, exact), bounds);
        };
        const auto domain = mathsdk::typed_domain(text, unknowns);
        bool has_value = domain.unknown.empty();
        for (const auto *parts : {&domain.denominators, &domain.poles, &domain.others}) {
            for (const auto &part : *parts) {
                has_value = has_value && !size_of(part).has_zero();
            }
        }
        for (const auto &part : domain.radicands) {
            has_value = has_value && size_of(part).lower >= 0;
        }
        for (const auto &part : domain.logarithms) {
            has_value = has_value && size_of(part).lower > 0;
        }
        for (const auto &part : domain.real) {
            size_of(part);
        }
        if (!has_value) {
            throw SymEngine::NotImplementedError("it is not proven that the expression has a real value");
        }

        const auto value = SymEngine::subs(outline, exact);
        return write_approximation(
            SymEngine::free_symbols(*value).empty()
                ? std::pair(mathsdk::digits_of(value, exact_digits), exact_digits)
                : mathsdk::proven_digits(mathsdk::value_bounds(value, bounds)),
            out_result,
            out_error
        );
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_series(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable) || is_blank(around_point)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression, variable, and around_point are required",
            out_error
        );
    }
    if (order < 1 || order > 20) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "order must be between 1 and 20",
            out_error
        );
    }

    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        const auto point = mathsdk::parse(around_point);

        static const auto h = SymEngine::symbol("__mathsdk_series_h");
        const SymEngine::map_basic_basic shift{{symbol, SymEngine::add(point, h)}};
        const auto shifted = SymEngine::subs(parsed_expr, shift);

        const auto series = mathsdk::checked_series(shifted, h, order);

        const SymEngine::RCP<const SymEngine::Basic> offset = SymEngine::eq(*point, *SymEngine::zero)
            ? SymEngine::RCP<const SymEngine::Basic>(symbol)
            : SymEngine::sub(symbol, point);

        std::map<int, SymEngine::RCP<const SymEngine::Basic>> terms;
        for (const auto &[exponent, coefficient] : series->as_dict()) {
            if (exponent >= order) {
                continue;
            }
            mathsdk::check_coefficient(coefficient);
            terms[exponent] = SymEngine::mul(coefficient, SymEngine::pow(offset, SymEngine::integer(exponent)));
        }

        SymEngine::RCP<const SymEngine::Basic> expansion = SymEngine::zero;
        std::string shown;
        for (const auto &[exponent, term] : terms) {
            if (SymEngine::eq(*term, *SymEngine::zero)) {
                continue;
            }
            expansion = SymEngine::add(expansion, term);
            const auto text = mathsdk::str(term);
            if (shown.empty()) {
                shown = text;
            } else {
                shown += text[0] == '-' ? " - " + text.substr(1) : " + " + text;
            }
        }

        const auto order_term = "O(" + mathsdk::wrap(mathsdk::str(offset)) + "**" + std::to_string(order) + ")";
        const auto result = shown.empty() ? order_term : shown + " + " + order_term;

        explain(trace, "series_expansion", mathsdk::str(parsed_expr), result, [&](StepTrace &steps) {
            mathsdk::trace_series(parsed_expr, symbol, point, order, expansion, result, steps);
        });
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

// SymEngine divides by one pivot after another, which leaves letters and roots
// as (1 + b*c/(a*(d - b*c/a)))/a. The adjugate over the determinant is
// d/(a*d - b*c).
SymEngine::DenseMatrix inverse_of(const SymEngine::DenseMatrix &a)
{
    const auto n = a.nrows();
    SymEngine::DenseMatrix inverse(n, n);
    const auto entries = a.as_vec_basic();
    if (std::all_of(entries.begin(), entries.end(), [](const auto &entry) { return SymEngine::is_a_Number(*entry); })) {
        a.inv(inverse);
        return inverse;
    }
    const auto determinant = determinant_of(a);
    for (unsigned i = 0; i < n; ++i) {
        for (unsigned j = 0; j < n; ++j) {
            mathsdk::Expr minor = SymEngine::one;
            if (n > 1) {
                auto rest = a;
                rest.row_del(j);
                rest.col_del(i);
                minor = determinant_of(rest);
            }
            const auto cofactor = (i + j) % 2 == 0 ? minor : SymEngine::neg(minor);
            inverse.set(i, j, mathsdk::fraction_in_letters(SymEngine::div(cofactor, determinant)));
        }
    }
    return inverse;
}

MathSdkStatus compute_matrix_op(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    char **out_result,
    char **out_error,
    StepTrace *trace,
    std::optional<mathsdk::DeterminantMethod> method = std::nullopt
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(operation) || is_blank(matrix_a)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "operation and matrix_a are required",
            out_error
        );
    }

    const std::string op(operation);
    const bool needs_b = (op == "add" || op == "multiply");
    if (needs_b && is_blank(matrix_b)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "matrix_b is required for \"add\" and \"multiply\"",
            out_error
        );
    }

    try {
        const auto a = parse_matrix(matrix_a);
        const auto finish = [&](const std::string &result, const std::string &shown, const SymEngine::DenseMatrix *b, const SymEngine::DenseMatrix *inverse = nullptr) {
            explain(trace, op.c_str(), mathsdk::matrix_str(a), shown, [&](StepTrace &steps) {
                mathsdk::trace_matrix_op(op, a, b, inverse, shown, steps);
            });
            return write_result(result, out_result, out_error);
        };

        if (op == "determinant") {
            if (!a.is_square()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "determinant requires a square matrix",
                    out_error
                );
            }
            const auto determinant = a.det();
            const auto result = mathsdk::equivalent(determinant, SymEngine::zero) ? "0" : mathsdk::str(determinant);
            if (method) {
                explain_by_method(trace, [&](StepTrace &steps) {
                    const auto value = mathsdk::trace_determinant_by(*method, a, steps);
                    if (!mathsdk::equivalent(value, determinant)) {
                        throw std::runtime_error("the method disagrees with SymEngine");
                    }
                    steps.add("simplify", mathsdk::str(value), result);
                });
                return write_result(result, out_result, out_error);
            }
            return finish(result, result, nullptr);
        }

        if (op == "inverse") {
            if (!a.is_square()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "inverse requires a square matrix",
                    out_error
                );
            }
            if (mathsdk::equivalent(a.det(), SymEngine::zero)) {
                const auto label = mathsdk::matrix_str(a);
                explain(trace, "singular_matrix", label, "det(" + label + ") = 0", [&](StepTrace &steps) {
                    mathsdk::trace_matrix_op(op, a, nullptr, nullptr, "", steps);
                });
                return write_error(
                    MATHSDK_STATUS_DOMAIN_ERROR,
                    "the matrix has no inverse: its determinant is 0",
                    out_error
                );
            }
            const auto result = inverse_of(a);
            return finish(serialize_matrix(result), mathsdk::matrix_str(result), nullptr, &result);
        }

        if (op == "transpose") {
            SymEngine::DenseMatrix result(a.ncols(), a.nrows());
            a.transpose(result);
            return finish(serialize_matrix(result), mathsdk::matrix_str(result), nullptr);
        }

        if (op == "add") {
            const auto b = parse_matrix(matrix_b);
            if (a.nrows() != b.nrows() || a.ncols() != b.ncols()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "add requires matrices of the same dimensions",
                    out_error
                );
            }
            SymEngine::DenseMatrix result(a.nrows(), a.ncols());
            a.add_matrix(b, result);
            return finish(serialize_matrix(result), mathsdk::matrix_str(result), &b);
        }

        if (op == "multiply") {
            const auto b = parse_matrix(matrix_b);
            if (a.ncols() != b.nrows()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "multiply requires A.cols == B.rows",
                    out_error
                );
            }
            SymEngine::DenseMatrix result(a.nrows(), b.ncols());
            a.mul_matrix(b, result);
            return finish(serialize_matrix(result), mathsdk::matrix_str(result), &b);
        }

        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "operation must be one of: determinant, inverse, transpose, add, multiply",
            out_error
        );
    } catch (const std::invalid_argument &error) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, error.what(), out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_determinant_by(
    const char *matrix,
    const char *method,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    using mathsdk::DeterminantMethod;
    const std::string chosen = method == nullptr ? "" : method;
    if (chosen != "sarrus" && chosen != "cofactors" && chosen != "row_reduction") {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT, "method must be \"sarrus\", \"cofactors\" or \"row_reduction\"", out_error
        );
    }
    return compute_matrix_op(
        "determinant", matrix, nullptr, out_result, out_error, trace,
        chosen == "sarrus"          ? DeterminantMethod::sarrus
            : chosen == "cofactors" ? DeterminantMethod::cofactors
                                    : DeterminantMethod::row_reduction
    );
}

MathSdkStatus compute_ode_solve_separable(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(f_of_x) || is_blank(g_of_y) || is_blank(x_variable) || is_blank(y_variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "f_of_x, g_of_y, x_variable, and y_variable are all required",
            out_error
        );
    }

    try {
        const auto parsed_x = mathsdk::parse(x_variable);
        const auto parsed_y = mathsdk::parse(y_variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_x)
            || !SymEngine::is_a<SymEngine::Symbol>(*parsed_y)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "x_variable and y_variable must each be a single symbol",
                out_error
            );
        }
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_x);
        const auto y = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_y);
        if (SymEngine::eq(*x, *y)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "x_variable and y_variable must be different symbols",
                out_error
            );
        }

        const auto parsed_f = mathsdk::parse(f_of_x);
        const auto parsed_g = mathsdk::parse(g_of_y);
        if (SymEngine::has_symbol(*parsed_f, *y) || SymEngine::has_symbol(*parsed_g, *x)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "f_of_x cannot contain y_variable, nor g_of_y x_variable",
                out_error
            );
        }
        if (SymEngine::eq(*parsed_g, *SymEngine::zero)) {
            return write_error(
                MATHSDK_STATUS_DIVISION_BY_ZERO,
                "g_of_y cannot be identically zero",
                out_error
            );
        }
        StepTrace integration_steps;
        auto *integration_trace = trace == nullptr ? nullptr : &integration_steps;
        const auto inverse_g = SymEngine::div(SymEngine::one, parsed_g);
        const auto y_side = mathsdk::try_integrate(inverse_g, y, integration_trace);
        if (y_side.is_null()) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "could not integrate 1/g_of_y with respect to y_variable "
                "using the supported rule set",
                out_error
            );
        }

        const auto x_side = mathsdk::try_integrate(parsed_f, x, integration_trace);
        if (x_side.is_null()) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "could not integrate f_of_x with respect to x_variable "
                "using the supported rule set",
                out_error
            );
        }

        std::string constant;
        for (const auto *name : {"C2", "C1", "K", "C"}) {
            const auto letter = SymEngine::symbol(name);
            const bool is_used = SymEngine::eq(*letter, *x) || SymEngine::eq(*letter, *y)
                || SymEngine::has_symbol(*parsed_f, *letter) || SymEngine::has_symbol(*parsed_g, *letter);
            constant = is_used ? constant : name;
        }
        if (constant.empty()) {
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "C, K, C1 and C2 are already letters of it", out_error);
        }
        const auto result = mathsdk::str(y_side) + " = " + mathsdk::str(x_side) + " + " + constant;
        const auto equation = "Derivative(" + y->get_name() + ", " + x->get_name() + ") = "
            + mathsdk::wrap(mathsdk::str(parsed_f)) + "*" + mathsdk::wrap(mathsdk::str(parsed_g));
        const auto separated = mathsdk::integral_str(inverse_g, y) + " = "
            + mathsdk::integral_str(parsed_f, x);
        explain(trace, "separate_and_integrate", equation, result, [&](StepTrace &steps) {
            steps.add("separate_variables", equation, separated, true);
            steps.append(integration_steps);
            steps.add("integrate_both_sides", separated, result, true);
        });
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_series_convergence(
    const char *term,
    const char *variable,
    const char *start,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(term) || is_blank(variable) || is_blank(start)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT, "term, variable and start are required", out_error
        );
    }

    try {
        const auto variable_value = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*variable_value)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT, "variable must be a single symbol, e.g. \"n\"", out_error
            );
        }
        const auto n = SymEngine::rcp_static_cast<const SymEngine::Symbol>(variable_value);
        long long first = 0;
        if (!mathsdk::small_integer(mathsdk::parse(start), first) || std::abs(first) > 1000000) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT, "start must be a whole number, e.g. \"1\"", out_error
            );
        }
        const auto text = mathsdk::decimals_as_fractions(term);
        const auto f = mathsdk::parse(text);
        for (const auto &symbol : SymEngine::free_symbols(*f)) {
            if (!SymEngine::eq(*symbol, *n)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED, "the series has other letters", out_error
                );
            }
        }
        return write_result(
            mathsdk::series_convergence(f, mathsdk::typed_domain(text, {n}), n, static_cast<long>(first), trace),
            out_result,
            out_error
        );
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_ode_solve(
    const char *equation,
    const char *x_variable,
    const char *y_variable,
    const char *initial_x,
    const char *initial_y,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equation) || is_blank(x_variable) || is_blank(y_variable) || is_blank(initial_x) != is_blank(initial_y)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equation, x_variable and y_variable are required, and the two initial values or none",
            out_error
        );
    }
    const std::string text(equation);
    if (std::count(text.begin(), text.end(), '=') != 1 || text.find_first_of("<>!;") != std::string::npos) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "an equation with one = is required, e.g. \"Derivative(y, x) = x*y\"",
            out_error
        );
    }

    try {
        const auto x = mathsdk::parse(x_variable);
        const auto y = mathsdk::parse(y_variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*x) || !SymEngine::is_a<SymEngine::Symbol>(*y) || SymEngine::eq(*x, *y)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "x_variable and y_variable must be two different symbols",
                out_error
            );
        }
        const auto initial = [](const char *value) {
            return is_blank(value) ? mathsdk::Expr() : mathsdk::parse(mathsdk::decimals_as_fractions(value));
        };
        const auto x0 = initial(initial_x);
        const auto y0 = initial(initial_y);
        for (const auto &value : {x0, y0}) {
            if (!value.is_null() && (SymEngine::has_symbol(*value, *x) || SymEngine::has_symbol(*value, *y)
                                     || !mathsdk::is_finite_value(value))) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT, "the initial values must be numbers or other letters", out_error
                );
            }
        }
        const auto result = mathsdk::differential_equation_solution(
            text,
            SymEngine::rcp_static_cast<const SymEngine::Symbol>(x),
            SymEngine::rcp_static_cast<const SymEngine::Symbol>(y),
            x0,
            y0,
            trace
        );
        explain(trace, "separate_and_integrate", text, result, [](StepTrace &) {});
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

double real_value_at(const mathsdk::Expr &f, const mathsdk::Var &x, double point)
{
    const auto value = value_at(f, x, point, {});
    return is_complex(value) ? std::numeric_limits<double>::quiet_NaN() : value.real();
}

// Throws for a function with no numeric values, such as zeta, which would
// otherwise read as one that is nowhere defined.
void check_has_values(const mathsdk::Expr &f, const mathsdk::Var &x)
{
    for (const auto &function : SymEngine::atoms<SymEngine::Function>(*f)) {
        SymEngine::map_basic_basic values;
        for (const auto &arg : function->get_args()) {
            if (SymEngine::has_symbol(*arg, *x)) {
                values[arg] = SymEngine::real_double(0.382);
            }
        }
        const auto value = mathsdk::substitute_real(function, values);
        try {
            SymEngine::eval_complex_double(*value);
        } catch (const SymEngine::NotImplementedError &) {
            if (!mathsdk::precise_value_at(value, x, 0)) {
                throw;
            }
        }
    }
}

bool real_bound(const char *text, double &out)
{
    try {
        const auto value = mathsdk::parse(text);
        if (!SymEngine::free_symbols(*value).empty()) {
            return false;
        }
        out = SymEngine::eval_double(*value);
        return std::isfinite(out);
    } catch (const SymEngine::SymEngineException &) {
        return false;
    }
}

// A sign change across a pole or a jump, such as tan(x) at pi/2, closes on a
// point where the value is far from 0, so it is not reported as a root.
std::optional<double> crossing(const std::function<double(double)> &f, double lo, double hi, double f_lo, double f_hi)
{
    const double a = lo;
    const double b = hi;
    const double scale = std::max({1.0, std::abs(f_lo), std::abs(f_hi)});
    for (int step = 0; step < 100; ++step) {
        const double mid = lo + (hi - lo) / 2;
        if (mid <= lo || mid >= hi) {
            break;
        }
        const double f_mid = f(mid);
        if (!std::isfinite(f_mid)) {
            return std::nullopt;
        }
        if (f_mid == 0) {
            return mid;
        }
        if ((f_mid < 0) == (f_lo < 0)) {
            lo = mid;
            f_lo = f_mid;
        } else {
            hi = mid;
        }
    }
    double root = lo + (hi - lo) / 2;
    const double f_root = f(root);
    if (!std::isfinite(f_root) || std::abs(f_root) > 1e-8 * scale) {
        return std::nullopt;
    }
    if (a < 0 && 0 < b && std::abs(root) < 1e-10 && std::abs(f(0)) <= std::abs(f_root)) {
        root = 0;
    }
    return root;
}

} // namespace

namespace mathsdk
{

namespace
{

// The roots of f that show between consecutive points. When the values are
// `precise`, a change of sign is not rounding noise.
void scan(
    const Expr &f,
    const TypedDomain &domain,
    const Var &x,
    const std::function<double(double)> &at,
    const std::vector<double> &points,
    const std::vector<double> &values,
    bool precise,
    std::vector<std::string> &roots
)
{
    const int last = static_cast<int>(points.size()) - 1;
    const auto known = roots.size();
    const auto keep = [&](double root, int from, int to) {
        const bool is_known = std::any_of(roots.begin(), roots.begin() + known, [&](const auto &each) {
            const double value = std::stod(each);
            return points[from] <= value && value <= points[to];
        });
        if (is_known) {
            return;
        }
        if (const auto polished = polished_root(f, domain, x, root, points[from], points[to])) {
            roots.push_back(*polished);
        }
    };
    // Whether f may reach 0 between the neighbors of k without changing
    // sign at any of them. Within a step it falls about as much as it
    // does from one point to the next.
    const auto dips = [&](int k, int from, int to) {
        const double y = std::abs(values[k]);
        const double before = std::abs(values[from]);
        const double after = std::abs(values[to]);
        // The smallest one stands for anything below it, as exp(-1000).
        return std::isfinite(before) && y > (std::numeric_limits<double>::min)() && std::isfinite(after)
            && (values[from] < 0) == (values[k] < 0) && (values[to] < 0) == (values[k] < 0)
            && values[from] != 0 && values[to] != 0
            && (from == k || y < before) && y <= after && y <= 4 * (std::max(before, after) - y);
    };
    for (int k = 0; k <= last; ++k) {
        const int from = std::max(k - 1, 0);
        const int to = std::min(k + 1, last);
        if (values[k] != 0 && dips(k, from, to)) {
            const auto found = roots_in_dip(f, domain, x, points[from], points[k], points[to]);
            roots.insert(roots.end(), found.begin(), found.end());
        }
        if (values[k] == 0) {
            keep(points[k], std::max(k - 1, 0), std::min(k + 1, last));
            continue;
        }
        if (k < last && std::isfinite(values[k]) && std::isfinite(values[k + 1]) && values[k + 1] != 0
            && (values[k] < 0) != (values[k + 1] < 0)) {
            const auto root = precise ? std::optional((points[k] + points[k + 1]) / 2)
                : crossing(at, points[k], points[k + 1], values[k], values[k + 1]);
            if (root) {
                keep(*root, k, k + 1);
            }
        }
    }
}

// The two consecutive doubles where something stops being true.
template <class Holds>
std::pair<double, double> boundary(const Holds &holds, double left, double right)
{
    for (;;) {
        const double middle = left + (right - left) / 2;
        if (middle <= left || middle >= right) {
            return {left, right};
        }
        (holds(middle) ? left : right) = middle;
    }
}

} // namespace

std::vector<std::string> numeric_roots(
    const Expr &f,
    const TypedDomain &domain,
    const Var &x,
    double a,
    double b
)
{
    if (!std::isfinite(b - a)) {
        throw SymEngine::NotImplementedError("the interval is too long for a double");
    }
    check_has_values(f, x);
    const auto at = compiled_function(f, x, [&](double point) { return real_value_at(f, x, point); });
    constexpr int intervals = 1000;
    std::vector<double> points(intervals + 1);
    std::vector<double> values(intervals + 1);
    double largest = -1;
    for (int k = 0; k <= intervals; ++k) {
        points[k] = a + (b - a) * k / intervals;
        values[k] = at(points[k]);
        if (std::isfinite(values[k])) {
            largest = std::max(largest, std::abs(values[k]));
        }
        if (k > 0 && values[k] == 0 && values[k - 1] == 0) {
            throw SymEngine::NotImplementedError(mathsdk::fills_an_interval);
        }
    }
    if (largest >= 0 && largest <= 1e-12) {
        throw SymEngine::NotImplementedError("every value tried is a solution; only isolated roots are listed");
    }

    std::vector<std::string> roots;
    scan(f, domain, x, at, points, values, false, roots);

    const auto approach = [&](double from, double edge) {
        std::vector<double> closer{from};
        for (int step = 0; step < 100; ++step) {
            const double next = edge + (closer.back() - edge) / 2;
            if (next == closer.back()) {
                break;
            }
            closer.push_back(next);
        }
        std::sort(closer.begin(), closer.end());
        std::vector<double> rough(closer.size());
        std::transform(closer.begin(), closer.end(), rough.begin(), at);
        // Next to 0, sin(1/x) has roots without end, and no list holds them all.
        int turns = 0;
        for (std::size_t i = 1; i + 1 < rough.size(); ++i) {
            turns += (rough[i] - rough[i - 1]) * (rough[i + 1] - rough[i]) < 0;
        }
        if (turns > 8) {
            return;
        }
        // Only where there may be a root, because the precise values are slow.
        std::vector<double> heights(closer.size(), std::numeric_limits<double>::quiet_NaN());
        bool is_precise = true;
        for (std::size_t i = 1; i + 1 < closer.size(); ++i) {
            const double y = std::abs(rough[i]);
            if (rough[i - 1] * rough[i] > 0 && rough[i] * rough[i + 1] > 0
                && (y > std::abs(rough[i - 1]) || y > std::abs(rough[i + 1]))) {
                continue;
            }
            for (const auto near : {i - 1, i, i + 1}) {
                if (std::isnan(heights[near])) {
                    const auto height = precise_value_at(f, x, closer[near]);
                    is_precise = is_precise && height;
                    heights[near] = height ? *height : rough[near];
                }
            }
        }
        // Two in a row are too small for a number, as exp(cot(x)) next to pi.
        for (std::size_t i = 1; i < heights.size(); ++i) {
            if (heights[i] == 0 && (heights[i - 1] == 0 || std::isnan(heights[i - 1]))) {
                heights[i - 1] = heights[i] = std::numeric_limits<double>::quiet_NaN();
            }
        }
        const auto known = roots.size();
        scan(f, domain, x, at, closer, heights, is_precise, roots);
        const auto is_the_edge = [&](const auto &root) { return std::abs(std::stod(root) - edge) <= 1e-13 * std::abs(edge); };
        roots.erase(std::remove_if(roots.begin() + known, roots.end(), is_the_edge), roots.end());
    };
    SymEngine::set_basic denominators(domain.denominators.begin(), domain.denominators.end());
    denominators.insert(domain.poles.begin(), domain.poles.end());
    std::vector<std::pair<double, double>> poles;
    for (const auto &each : denominators) {
        if (!SymEngine::has_symbol(*each, *x)) {
            continue;
        }
        const auto pole = compiled_function(each, x, [&](double point) { return real_value_at(each, x, point); });
        std::vector<double> heights(points.size());
        std::transform(points.begin(), points.end(), heights.begin(), pole);
        for (int k = 0; k < intervals; ++k) {
            if (std::isfinite(values[k]) && std::isfinite(values[k + 1]) && heights[k] * heights[k + 1] < 0) {
                poles.push_back(boundary(
                    [&](double point) { return pole(point) * heights[k] > 0; }, points[k], points[k + 1]
                ));
            }
        }
    }
    // With this many, the points no longer tell one pole from the next.
    if (poles.size() <= intervals / 3) {
        for (const auto &[left, right] : poles) {
            approach(*std::prev(std::upper_bound(points.begin(), points.end(), left)), left);
            approach(*std::lower_bound(points.begin(), points.end(), right), right);
        }
    }
    for (int k = 0; k < intervals; ++k) {
        const bool starts = std::isfinite(values[k]);
        const bool ends = std::isfinite(values[k + 1]);
        if (starts != ends) {
            auto sides = boundary(
                [&](double point) { return std::isfinite(at(point)) == starts; }, points[k], points[k + 1]
            );
            // In doubles (-1e-8)**(3/2) is so close to 0 that it passes for a real number.
            const auto is_real = [&](double point) { return std::isfinite(precise_value_at(f, x, point).value_or(at(point))); };
            if (!is_real(starts ? sides.first : sides.second)) {
                sides = boundary([&](double point) { return is_real(point) == starts; }, points[k], points[k + 1]);
            }
            // The step before too, because the edge may be the last point.
            const int inside = starts ? std::max(k - 1, 0) : std::min(k + 2, intervals);
            const double outside = starts ? points[k + 1] : points[k];
            const double edge = starts ? sides.first : sides.second;
            approach(points[inside], edge);
            if (!(std::abs(at(edge)) >= std::abs(values[inside]))) {
                if (const auto root = root_at_edge(f, domain, x, edge, outside, 1e-9 * (points[k + 1] - points[k]))) {
                    roots.push_back(*root);
                }
            }
        }
    }

    std::sort(roots.begin(), roots.end(), [](const auto &a, const auto &b) { return std::stod(a) < std::stod(b); });
    roots.erase(std::unique(roots.begin(), roots.end()), roots.end());
    return roots;
}

} // namespace mathsdk

namespace
{

// The roots of A*u**n + c = 0 with a large n are those of u = (-c/A)**(1/n):
// sin(x)**(9**9) = 1 only leaves 0 in a peak narrower than the samples.
std::vector<std::string> numeric_roots_of_powers(
    const mathsdk::Expr &f, const mathsdk::TypedDomain &domain, const mathsdk::Var &x, double a, double b
)
{
    constexpr long long narrow = 100;
    const auto terms = f->get_args();
    if (SymEngine::is_a<SymEngine::Add>(*f) && terms.size() == 2 && SymEngine::is_a_Number(*terms.front())) {
        mathsdk::Expr power = terms.back();
        mathsdk::Expr value = SymEngine::neg(terms.front());
        if (SymEngine::is_a<SymEngine::Mul>(*power)) {
            const auto coefficient = SymEngine::down_cast<const SymEngine::Mul &>(*power).get_coef();
            power = SymEngine::div(power, coefficient);
            value = SymEngine::div(value, coefficient);
        }
        if (SymEngine::is_a<SymEngine::Pow>(*power) && SymEngine::is_a_Number(*power->get_args().back())
            && SymEngine::is_a<SymEngine::Integer>(*power->get_args().back()) && !SymEngine::is_a_Complex(*value)) {
            const auto args = power->get_args();
            const auto &n = SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).as_integer_class();
            const bool is_even = n % 2 == 0;
            const bool is_negative = SymEngine::down_cast<const SymEngine::Number &>(*value).is_negative();
            if (n > narrow && !(is_even && is_negative)) {
                const auto root = SymEngine::pow(
                    is_negative ? SymEngine::neg(value) : value, SymEngine::div(SymEngine::one, args.back())
                );
                std::set<std::string> seen;
                for (const auto &side : {root, mathsdk::Expr(SymEngine::neg(root))}) {
                    if (!is_even && SymEngine::eq(*side, *root) == is_negative) {
                        continue;
                    }
                    const auto found = mathsdk::numeric_roots(SymEngine::sub(args.front(), side), domain, x, a, b);
                    seen.insert(found.begin(), found.end());
                }
                std::vector<std::string> roots(seen.begin(), seen.end());
                std::sort(roots.begin(), roots.end(), [](const auto &left, const auto &right) {
                    return std::stod(left) < std::stod(right);
                });
                return roots;
            }
        }
    }
    return mathsdk::numeric_roots(f, domain, x, a, b);
}

MathSdkStatus compute_solve_numeric(
    const char *equation,
    const char *variable,
    const char *lower,
    const char *upper,
    char **out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equation) || is_blank(variable) || is_blank(lower) || is_blank(upper)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equation, variable, lower and upper are required",
            out_error
        );
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        double a = 0;
        double b = 0;
        if (!real_bound(lower, a) || !real_bound(upper, b) || !(a < b)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "lower and upper must be real numbers with lower < upper",
                out_error
            );
        }
        const auto f = parse_zero_form(equation);
        for (const auto &symbol : SymEngine::free_symbols(*f)) {
            if (!SymEngine::eq(*symbol, *x)) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    ("the equation can only contain " + x->get_name()).c_str(),
                    out_error
                );
            }
        }
        mathsdk::Expr numerator;
        mathsdk::Expr denominator;
        SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        auto domain = mathsdk::typed_domain_without_letters(equation, {x});
        domain.denominators.push_back(denominator);

        boost::json::array json_roots;
        for (const auto &root : numeric_roots_of_powers(f, domain, x, a, b)) {
            json_roots.push_back(boost::json::string(root));
        }
        return write_result(boost::json::serialize(json_roots), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_sample(
    const char *expression,
    const char *variable,
    const char *lower,
    const char *upper,
    int points,
    char **out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable) || is_blank(lower) || is_blank(upper)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression, variable, lower and upper are required",
            out_error
        );
    }
    if (points < 2 || points > 2000) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "points must be between 2 and 2000", out_error);
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        double a = 0;
        double b = 0;
        if (!real_bound(lower, a) || !real_bound(upper, b) || !(a < b)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "lower and upper must be real numbers with lower < upper",
                out_error
            );
        }
        const auto f = mathsdk::parse(expression);
        if (SymEngine::is_a_Boolean(*f)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "expression cannot be an equation or an inequality",
                out_error
            );
        }
        for (const auto &symbol : SymEngine::free_symbols(*f)) {
            if (!SymEngine::eq(*symbol, *x)) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    ("the expression can only contain " + x->get_name()).c_str(),
                    out_error
                );
            }
        }
        check_has_values(f, x);
        const auto stretches = mathsdk::sample_curve(
            mathsdk::compiled_function(f, x, [&](double point) { return real_value_at(f, x, point); }),
            a,
            b,
            points
        );
        boost::json::array json;
        for (const auto &stretch : stretches) {
            boost::json::array pairs;
            for (const auto &point : stretch) {
                pairs.push_back(boost::json::array{point.x, point.y});
            }
            json.push_back(std::move(pairs));
        }
        return write_result(boost::json::serialize(json), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

std::string bound_str(const mathsdk::Expr &bound, const char *infinity)
{
    return bound.is_null() ? infinity : mathsdk::str(bound);
}

MathSdkStatus compute_solve_inequality(
    const char *inequality,
    const char *variable,
    bool repeats,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(inequality) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "inequality and variable are required",
            out_error
        );
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        const auto text = mathsdk::decimals_as_fractions(inequality);
        const auto relation = text.find_first_of("<>");
        const std::size_t length = relation != std::string::npos && text.compare(relation + 1, 1, "=") == 0 ? 2 : 1;
        if (relation == std::string::npos
            || text.find_first_of("<>=!", relation + length) != std::string::npos
            || text.find_first_of("=!") < relation) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "the inequality needs exactly one of <, <=, > or >=",
                out_error
            );
        }
        const auto lhs_text = text.substr(0, relation);
        const auto rhs_text = text.substr(relation + length);
        mathsdk::Inequality problem{
            mathsdk::parse(lhs_text),
            mathsdk::parse(rhs_text),
            text.substr(relation, length),
            mathsdk::typed_domain_without_letters(lhs_text + "=" + rhs_text, {symbol}),
            text,
        };
        for (const auto *not_zero : {&problem.domain.poles, &problem.domain.others}) {
            problem.domain.denominators.insert(problem.domain.denominators.end(), not_zero->begin(), not_zero->end());
        }
        const auto symbols = SymEngine::free_symbols(*SymEngine::sub(problem.lhs, problem.rhs));
        const auto other_symbol = std::find_if(symbols.begin(), symbols.end(), [&](const auto &each) {
            return !SymEngine::eq(*each, *symbol);
        });
        if (other_symbol != symbols.end()) {
            const auto message = "the solution depends on " + mathsdk::str(*other_symbol)
                + "; the inequality can only contain " + symbol->get_name();
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, message.c_str(), out_error);
        }

        const auto solve = [&](StepTrace *steps) {
            return repeats
                ? mathsdk::trigonometric_inequality_solution(problem, symbol, steps)
                : mathsdk::PeriodicIntervals{mathsdk::Expr(), mathsdk::inequality_solution(problem, symbol, steps)};
        };
        const auto found = solve(nullptr);
        auto solution = found;
        if (text != inequality) {
            for (auto &interval : solution.intervals) {
                for (auto *bound : {&interval.lower, &interval.upper}) {
                    const bool is_part_of_pi = repeats && !bound->is_null()
                        && SymEngine::is_a_Number(*SymEngine::div(*bound, SymEngine::pi));
                    *bound = bound->is_null() || is_part_of_pi ? *bound : mathsdk::decimal_of(*bound);
                }
            }
        }
        const auto result = mathsdk::intervals_str(solution, symbol);
        explain(trace, "solve_inequality", inequality, result, [&](StepTrace &steps) {
            const auto printed = [&](const std::string &each) {
                const auto at = each.find_first_of("<>");
                return mathsdk::str(mathsdk::parse(each.substr(0, at))) + " " + problem.relation + " "
                    + mathsdk::str(mathsdk::parse(each.substr(at + length)));
            };
            trace_with_fractions(
                steps, printed(inequality), printed(text), mathsdk::intervals_str(found, symbol), result,
                [&] { solve(&steps); }
            );
        });

        boost::json::array intervals;
        for (const auto &interval : solution.intervals) {
            intervals.push_back(boost::json::object{
                {"lower", bound_str(interval.lower, "-oo")},
                {"upper", bound_str(interval.upper, "oo")},
                {"lower_closed", interval.lower_closed},
                {"upper_closed", interval.upper_closed},
            });
        }
        return write_result(
            repeats
                ? boost::json::serialize(boost::json::object{
                    {"period", mathsdk::str(solution.period)}, {"intervals", intervals}
                })
                : boost::json::serialize(intervals),
            out_result,
            out_error
        );
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_study(
    const char *expression,
    const char *variable,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression and variable are required",
            out_error
        );
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        const auto text = mathsdk::decimals_as_fractions(expression);
        const auto f = mathsdk::parse(text);
        for (const auto &each : SymEngine::free_symbols(*f)) {
            if (!SymEngine::eq(*each, *x)) {
                const auto message = "the study depends on " + mathsdk::str(each)
                    + "; the function can only contain " + x->get_name();
                return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, message.c_str(), out_error);
            }
        }
        const auto domain = mathsdk::typed_domain_without_letters(text, {x});
        const bool has_decimals = text != expression;
        const auto result = mathsdk::function_study(f, domain, x, has_decimals, nullptr);
        explain(trace, "function_study", expression, result, [&](StepTrace &steps) {
            mathsdk::function_study(f, domain, x, has_decimals, &steps);
        });
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_eigen(const char *matrix, char **out_result, char **out_error, StepTrace *trace) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(matrix)) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "matrix is required", out_error);
    }

    try {
        const auto a = parse_matrix(mathsdk::decimals_as_fractions(matrix));
        if (!a.is_square()) {
            return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "eigenvalues require a square matrix", out_error);
        }
        const auto result = mathsdk::eigenvalues(a, nullptr);
        explain(trace, "eigenvalues", mathsdk::matrix_str(a), result, [&](StepTrace &steps) {
            mathsdk::eigenvalues(a, &steps);
        });
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::invalid_argument &error) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_solve_parametric(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equation) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equation and variable are required",
            out_error
        );
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        const auto roots = mathsdk::parametric_roots(equation, symbol, nullptr);
        explain(
            trace,
            "solve_parametric",
            std::string(equation),
            mathsdk::parametric_roots_str(roots, symbol, mathsdk::symbols_of(equation)),
            [&](StepTrace &steps) { mathsdk::parametric_roots(equation, symbol, &steps); }
        );
        boost::json::array json_roots;
        for (const auto &root : roots) {
            boost::json::array conditions;
            for (const auto &condition : root.conditions) {
                conditions.push_back(boost::json::string(condition));
            }
            boost::json::object json_root{{"value", mathsdk::str(root.value)}};
            if (!root.period.is_null()) {
                json_root["period"] = mathsdk::str(root.period);
            }
            json_root["conditions"] = conditions;
            if (!root.name.is_null()) {
                json_root["where"] = boost::json::object{{mathsdk::str(root.name), mathsdk::str(root.definition)}};
            }
            json_roots.push_back(json_root);
        }
        return write_result(boost::json::serialize(json_roots), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_solve_trigonometric(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equation) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equation and variable are required",
            out_error
        );
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        const auto exact = mathsdk::decimals_as_fractions(equation);
        const auto domain = mathsdk::typed_domain_without_letters(exact, {symbol});
        const auto found = mathsdk::trigonometric_families(exact, domain, symbol, nullptr);
        auto families = found;
        if (exact != equation) {
            for (auto &family : families) {
                const bool is_part_of_pi = SymEngine::is_a_Number(*SymEngine::div(family.value, SymEngine::pi));
                family.value = is_part_of_pi ? family.value : mathsdk::decimal_of(family.value);
            }
        }
        const auto result = mathsdk::families_str(families, symbol);
        explain(trace, "solve_trigonometric", equation, result, [&](StepTrace &steps) {
            trace_with_fractions(
                steps, printed_equation(equation), printed_equation(exact), mathsdk::families_str(found, symbol), result,
                [&] { mathsdk::trigonometric_families(exact, domain, symbol, &steps); }
            );
        });
        boost::json::array json_families;
        for (const auto &family : families) {
            json_families.push_back(boost::json::object{
                {"value", mathsdk::str(family.value)},
                {"period", mathsdk::str(family.period)},
            });
        }
        return write_result(boost::json::serialize(json_families), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_evaluate_digits(
    const char *expression,
    int digits,
    char **out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression)) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "Expression cannot be empty", out_error);
    }
    if (digits < 1 || digits > 100) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "digits must be from 1 to 100", out_error);
    }

    try {
        const auto parsed = mathsdk::parse(expression);
        if (SymEngine::eq(*parsed, *SymEngine::ComplexInf)) {
            return write_error(MATHSDK_STATUS_DIVISION_BY_ZERO, "Division by zero", out_error);
        }
        if (SymEngine::eq(*parsed, *SymEngine::Nan)) {
            return write_error(MATHSDK_STATUS_DOMAIN_ERROR, "Expression is undefined", out_error);
        }
        return write_result(mathsdk::digits_of(parsed, static_cast<unsigned>(digits)), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

std::vector<std::pair<unsigned long long, unsigned>> prime_factorization(unsigned long long n)
{
    std::vector<std::pair<unsigned long long, unsigned>> factors;
    for (unsigned long long p = 2; p * p <= n; ++p) {
        unsigned exponent = 0;
        for (; n % p == 0; n /= p) {
            ++exponent;
        }
        if (exponent > 0) {
            factors.emplace_back(p, exponent);
        }
    }
    if (n > 1) {
        factors.emplace_back(n, 1);
    }
    return factors;
}

// Trial division up to 10**12 stays under a million divisions. SymEngine's
// own factorization fills a process-wide prime sieve without a lock, which
// two isolates calling at once would race on.
MathSdkStatus compute_prime_factors(
    const char *number,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(number)) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "number is required", out_error);
    }

    try {
        const auto parsed = mathsdk::parse(number);
        if (!SymEngine::is_a<SymEngine::Integer>(*parsed)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "number must be an integer, e.g. \"360\"",
                out_error
            );
        }
        const auto &integer = SymEngine::down_cast<const SymEngine::Integer &>(*parsed);
        if (!integer.is_positive()) {
            return write_error(
                MATHSDK_STATUS_DOMAIN_ERROR,
                "only integers greater than 0 have a prime factorization",
                out_error
            );
        }
        if (integer.as_integer_class() > 1000000000000LL) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "numbers above 10**12 are not factored",
                out_error
            );
        }
        const auto value = std::stoull(integer.__str__());
        const auto factors = prime_factorization(value);

        boost::json::array json_factors;
        std::string product;
        for (const auto &[prime, exponent] : factors) {
            boost::json::object entry;
            entry["prime"] = std::to_string(prime);
            entry["exponent"] = exponent;
            json_factors.push_back(std::move(entry));
            product += (product.empty() ? "" : "*") + std::to_string(prime)
                + (exponent > 1 ? "**" + std::to_string(exponent) : "");
        }
        const auto shown = product.empty() ? std::string("1") : product;
        explain(trace, "prime_factorization", std::to_string(value), shown, [&](StepTrace &steps) {
            auto rest = value;
            for (const auto &[prime, exponent] : factors) {
                for (unsigned i = 0; i < exponent; ++i) {
                    steps.operation(
                        "divide_by_prime",
                        std::to_string(rest),
                        std::to_string(rest / prime),
                        std::to_string(prime)
                    );
                    rest /= prime;
                }
            }
            steps.add("prime_factorization", std::to_string(value), shown, true);
        });
        return write_result(boost::json::serialize(json_factors), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_divide_polynomials(
    const char *dividend,
    const char *divisor,
    const char *variable,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(dividend) || is_blank(divisor) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "dividend, divisor, and variable are required",
            out_error
        );
    }

    try {
        const auto parsed_dividend = mathsdk::parse(dividend);
        const auto parsed_divisor = mathsdk::parse(divisor);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        const auto division = mathsdk::divide_polynomials(parsed_dividend, parsed_divisor, x, trace);
        const auto fraction = mathsdk::wrap(mathsdk::ordered(parsed_dividend, x)) + "/"
            + mathsdk::wrap(mathsdk::ordered(parsed_divisor, x));
        explain(trace, "polynomial_division", fraction, fraction, [](StepTrace &) {});

        boost::json::object result;
        result["quotient"] = mathsdk::ordered(division.quotient, x);
        result["remainder"] = mathsdk::ordered(division.remainder, x);
        return write_result(boost::json::serialize(result), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

// A difference that does not reduce to 0 can still be 0 through an identity
// SymEngine does not apply, such as sqrt(x**2) = abs(x), so two
// expressions are reported as different only where they evaluate apart.
bool differ_numerically(
    const SymEngine::RCP<const SymEngine::Basic> &a,
    const SymEngine::RCP<const SymEngine::Basic> &b
)
{
    const double samples[] = {0.6180339887, 1.4142135624, -2.2360679775};
    const mathsdk::Expr exact_samples[] = {
        SymEngine::rational(8, 13), SymEngine::rational(17, 12), SymEngine::rational(-38, 17)
    };
    const auto symbols = SymEngine::free_symbols(*SymEngine::sub(a, b));
    bool is_computed = false;
    for (std::size_t i = 0; i < 3; ++i) {
        SymEngine::map_basic_basic at;
        auto k = i;
        for (const auto &symbol : symbols) {
            at[symbol] = exact_samples[k++ % 3];
        }
        try {
            const auto left = mathsdk::substitute_real(a, at);
            const auto right = mathsdk::substitute_real(b, at);
            if (mathsdk::rough_value(left) && mathsdk::rough_value(right)) {
                is_computed = true;
                if (!mathsdk::is_zero_to_100_digits(SymEngine::sub(left, right))) {
                    return true;
                }
            }
        } catch (const std::exception &) {
        }
    }
    if (is_computed) {
        return false;
    }
    // For the functions that only have doubles, as erf.
    for (std::size_t i = 0; i < 3; ++i) {
        SymEngine::map_basic_basic at;
        auto k = i;
        for (const auto &symbol : symbols) {
            at[symbol] = SymEngine::real_double(samples[k++ % 3]);
        }
        try {
            const auto left = SymEngine::eval_double(*mathsdk::substitute_real(a, at));
            const auto right = SymEngine::eval_double(*mathsdk::substitute_real(b, at));
            const auto scale = std::max({1.0, std::abs(left), std::abs(right)});
            if (std::isfinite(left) && std::isfinite(right) && std::abs(left - right) > 1e-9 * scale) {
                return true;
            }
        } catch (const std::exception &) {
        }
    }
    return false;
}

bool same_terms(const std::vector<mathsdk::Expr> &a, const std::vector<mathsdk::Expr> &b)
{
    const auto covered = [](const auto &terms, const auto &by) {
        return std::all_of(terms.begin(), terms.end(), [&](const auto &term) {
            return std::any_of(by.begin(), by.end(), [&](const auto &other) { return SymEngine::eq(*term, *other); });
        });
    };
    return covered(a, b) && covered(b, a);
}

bool differing_domain(
    const mathsdk::Expr &a,
    const std::string &typed_a,
    const mathsdk::Expr &b,
    const std::string &typed_b,
    const mathsdk::Var &x,
    std::vector<mathsdk::Expr> &differing
)
{
    std::vector<mathsdk::Expr> excluded_a;
    std::vector<mathsdk::Expr> excluded_b;
    if (!mathsdk::excluded_values(a, typed_a, x, excluded_a) || !mathsdk::excluded_values(b, typed_b, x, excluded_b)) {
        return false;
    }
    const auto add_unshared = [&](const auto &values, const auto &others) {
        for (const auto &value : values) {
            bool shared = false;
            for (const auto &other : others) {
                shared = shared || mathsdk::equivalent(value, other);
            }
            if (!shared) {
                differing.push_back(value);
            }
        }
    };
    add_unshared(excluded_a, excluded_b);
    add_unshared(excluded_b, excluded_a);
    mathsdk::sort_values(differing);
    return true;
}

// In doubles alone sqrt(10**20 + 1) - 10**10 is 0. SymEngine has no doubles for
// lambertw, and only doubles for erf.
double double_value(const std::string &text, const mathsdk::Expr &parsed)
{
    auto constant = parsed;
    try {
        constant = mathsdk::parse(mathsdk::decimals_as_fractions(text));
    } catch (const SymEngine::SymEngineException &) {
    }
    if (!mathsdk::rough_value(constant)) {
        return SymEngine::eval_double(*parsed);
    }
    return mathsdk::is_zero_to_100_digits(constant) ? 0 : std::strtod(mathsdk::digits_of(constant, 25).c_str(), nullptr);
}

} // namespace

const char *math_sdk_version(void) noexcept
{
    return MATHSDK_VERSION;
}

MathSdkStatus math_sdk_evaluate(
    const char *expression,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_evaluate(expression, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_evaluate_steps(
    const char *expression,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_evaluate(expression, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_substitute(
    const char *expression,
    const char *variable,
    const char *value,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_substitute(expression, variable, value, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_substitute_steps(
    const char *expression,
    const char *variable,
    const char *value,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_substitute(expression, variable, value, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_evaluate_numeric(
    const char *expression,
    double *out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = 0.0;
    *out_error = nullptr;

    if (is_blank(expression)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "Expression cannot be empty",
            out_error
        );
    }

    SymEngine::RCP<const SymEngine::Basic> parsed;
    try {
        parsed = mathsdk::parse(expression);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }

    if (SymEngine::eq(*parsed, *SymEngine::ComplexInf)) {
        return write_error(MATHSDK_STATUS_DIVISION_BY_ZERO, "Division by zero", out_error);
    }
    if (SymEngine::eq(*parsed, *SymEngine::Nan)) {
        return write_error(MATHSDK_STATUS_DOMAIN_ERROR, "Expression is undefined", out_error);
    }

    try {
        if (!SymEngine::free_symbols(*parsed).empty()) {
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "Expression has free symbols", out_error);
        }
        const auto value = double_value(expression, parsed);
        if (std::isnan(value)) {
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "Expression has no real value", out_error);
        }
        if (std::isinf(value)) {
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "Expression is too large for a double", out_error);
        }
        *out_result = value;
        return MATHSDK_STATUS_OK;
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus math_sdk_derivative(
    const char *expression,
    const char *variable,
    int order,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_derivative(expression, variable, order, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_derivative_steps(
    const char *expression,
    const char *variable,
    int order,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_derivative(expression, variable, order, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_implicit_derivative(
    const char *equation,
    const char *variable,
    const char *dependent,
    int order,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_implicit_derivative(equation, variable, dependent, order, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_implicit_derivative_steps(
    const char *equation,
    const char *variable,
    const char *dependent,
    int order,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_implicit_derivative(equation, variable, dependent, order, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve(equation, variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_steps(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve(equation, variable, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve_method_steps(
    const char *equation,
    const char *variable,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve(equation, variable, out_result, out_error, trace, method == nullptr ? "" : method);
    });
}

MathSdkStatus math_sdk_solve_linear_system(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_linear_system(equations, variables, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_linear_system_steps(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_linear_system(equations, variables, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve_linear_system_method_steps(
    const char *equations,
    const char *variables,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_linear_system(
            equations, variables, out_result, out_error, trace, method == nullptr ? "" : method
        );
    });
}

MathSdkStatus math_sdk_solve_nonlinear_system(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_nonlinear_system(equations, variables, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_nonlinear_system_steps(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_nonlinear_system(equations, variables, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_limit(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_limit(expression, variable, target, direction, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_limit_steps(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_limit(expression, variable, target, direction, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_limit_method_steps(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    const std::string chosen = method == nullptr ? "" : method;
    const auto limit_method = chosen == "factoring" ? LimitMethod::factoring
        : chosen == "conjugate"                     ? LimitMethod::conjugate
        : chosen == "highest_power"                 ? LimitMethod::highest_power
        : chosen == "notable_limit"                 ? LimitMethod::notable_limit
        : chosen == "lhopital"                      ? LimitMethod::lhopital
                                                    : LimitMethod::any;
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return limit_method == LimitMethod::any
            ? write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "method must be \"factoring\", \"conjugate\", \"highest_power\", \"notable_limit\" or \"lhopital\"",
                out_error
            )
            : compute_limit(expression, variable, target, direction, out_result, out_error, trace, limit_method);
    });
}

MathSdkStatus math_sdk_integral(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_integral(expression, variable, lower_bound, upper_bound, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_integral_steps(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_integral(expression, variable, lower_bound, upper_bound, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_integral_method_steps(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_integral_by(expression, variable, lower_bound, upper_bound, method, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_integral_numeric(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_integral_numeric(expression, variable, lower_bound, upper_bound, out_result, out_error);
}

MathSdkStatus math_sdk_evaluate_integrals(
    const char *expression,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_evaluate_integrals(expression, out_result, out_error);
}

MathSdkStatus math_sdk_series(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_series(expression, variable, around_point, order, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_series_steps(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_series(expression, variable, around_point, order, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_determinant_method_steps(
    const char *matrix,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_determinant_by(matrix, method, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_matrix_op(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_matrix_op(operation, matrix_a, matrix_b, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_matrix_op_steps(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_matrix_op(operation, matrix_a, matrix_b, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_ode_solve_separable(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_ode_solve_separable(f_of_x, g_of_y, x_variable, y_variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_ode_solve_separable_steps(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_ode_solve_separable(f_of_x, g_of_y, x_variable, y_variable, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_equivalent(
    const char *expression_a,
    const char *expression_b,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression_a) || is_blank(expression_b) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression_a, expression_b, and variable are required",
            out_error
        );
    }

    try {
        const auto a = mathsdk::parse(expression_a);
        const auto b = mathsdk::parse(expression_b);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        const bool equivalent = SymEngine::eq(*a, *b) || mathsdk::equivalent(
            mathsdk::without_factorial_quotients(a), mathsdk::without_factorial_quotients(b)
        );
        if (!equivalent && !differ_numerically(a, b)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "could not decide whether the expressions are equivalent",
                out_error
            );
        }
        std::vector<mathsdk::Expr> differing;
        const bool same_domain = SymEngine::eq(*a, *b)
            && same_terms(mathsdk::typed_denominators(expression_a), mathsdk::typed_denominators(expression_b));
        if (!same_domain && !differing_domain(a, expression_a, b, expression_b, symbol, differing)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "could not find every value where the expressions are undefined",
                out_error
            );
        }
        boost::json::array differ_at;
        for (const auto &value : differing) {
            differ_at.push_back(boost::json::string(mathsdk::str(value)));
        }

        boost::json::object result;
        result["equivalent"] = equivalent;
        result["differ_at"] = differ_at;
        return write_result(boost::json::serialize(result), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus math_sdk_solve_numeric(
    const char *equation,
    const char *variable,
    const char *lower,
    const char *upper,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_numeric(equation, variable, lower, upper, out_result, out_error);
}

MathSdkStatus math_sdk_sample(
    const char *expression,
    const char *variable,
    const char *lower,
    const char *upper,
    int points,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_sample(expression, variable, lower, upper, points, out_result, out_error);
}

MathSdkStatus math_sdk_solve_inequality(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_inequality(inequality, variable, false, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_inequality_steps(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_inequality(inequality, variable, false, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve_trigonometric_inequality(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_inequality(inequality, variable, true, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_trigonometric_inequality_steps(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_inequality(inequality, variable, true, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_series_convergence(
    const char *term,
    const char *variable,
    const char *start,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_series_convergence(term, variable, start, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_series_convergence_steps(
    const char *term,
    const char *variable,
    const char *start,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_series_convergence(term, variable, start, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_ode_solve(
    const char *equation,
    const char *x_variable,
    const char *y_variable,
    const char *initial_x,
    const char *initial_y,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_ode_solve(equation, x_variable, y_variable, initial_x, initial_y, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_ode_solve_steps(
    const char *equation,
    const char *x_variable,
    const char *y_variable,
    const char *initial_x,
    const char *initial_y,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_ode_solve(equation, x_variable, y_variable, initial_x, initial_y, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_study(
    const char *expression,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_study(expression, variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_study_steps(
    const char *expression,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_study(expression, variable, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_eigen(const char *matrix, char **out_result, char **out_error) noexcept
{
    return compute_eigen(matrix, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_eigen_steps(const char *matrix, char **out_result, char **out_steps, char **out_error) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_eigen(matrix, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve_parametric(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_parametric(equation, variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_parametric_steps(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_parametric(equation, variable, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve_trigonometric(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_trigonometric(equation, variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_trigonometric_steps(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_trigonometric(equation, variable, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_evaluate_digits(
    const char *expression,
    int digits,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_evaluate_digits(expression, digits, out_result, out_error);
}

MathSdkStatus math_sdk_prime_factors(
    const char *number,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_prime_factors(number, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_prime_factors_steps(
    const char *number,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_prime_factors(number, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_divide_polynomials(
    const char *dividend,
    const char *divisor,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_divide_polynomials(dividend, divisor, variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_divide_polynomials_steps(
    const char *dividend,
    const char *divisor,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_divide_polynomials(dividend, divisor, variable, out_result, out_error, trace);
    });
}

void math_sdk_free_string(char *value) noexcept
{
    std::free(value);
}
