#include "steps.h"

#include <cctype>
#include <regex>

#ifndef BOOST_ALL_NO_LIB
#define BOOST_ALL_NO_LIB
#endif
#include <boost/json.hpp>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/parser.h>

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

void StepTrace::append(const StepTrace &other)
{
    steps_.insert(steps_.end(), other.steps_.begin(), other.steps_.end());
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
        entry["rule"] = step.rule;
        if (!step.operand.empty()) {
            entry["operand"] = step.operand;
        }
        steps.push_back(std::move(entry));
    }
    return boost::json::serialize(steps);
}

std::string str(const Expr &expr)
{
    return expr->__str__();
}

std::string canonical(const std::string &expression)
{
    return str(SymEngine::parse(expression));
}

bool same_text(const std::string &a, const std::string &b)
{
    return without_spaces(a) == without_spaces(b);
}

bool equivalent(const Expr &a, const Expr &b)
{
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(SymEngine::sub(a, b), SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    return SymEngine::eq(*SymEngine::expand(numerator), *SymEngine::zero);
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
