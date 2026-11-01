#include "steps.h"

#include <algorithm>
#include <cctype>
#include <memory>
#include <stdexcept>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/ntheory.h>
#include <symengine/parser.h>
#include <symengine/rational.h>

namespace mathsdk
{

namespace
{

enum class Kind { Number, Symbol, Call, Negate, Add, Subtract, Multiply, Divide, Power };

struct Node {
    Kind kind;
    std::string text;
    std::vector<std::unique_ptr<Node>> args;
};

using NodePtr = std::unique_ptr<Node>;

NodePtr make(Kind kind, std::string text = {})
{
    auto node = std::make_unique<Node>();
    node->kind = kind;
    node->text = std::move(text);
    return node;
}

NodePtr make(Kind kind, NodePtr left, NodePtr right)
{
    auto node = make(kind);
    node->args.push_back(std::move(left));
    node->args.push_back(std::move(right));
    return node;
}

std::vector<std::string> tokenize(const std::string &input)
{
    std::vector<std::string> tokens;
    std::size_t i = 0;
    while (i < input.size()) {
        const auto c = static_cast<unsigned char>(input[i]);
        if (std::isspace(c)) {
            ++i;
        } else if (std::isdigit(c) || c == '.') {
            const auto start = i;
            while (i < input.size()
                   && (std::isdigit(static_cast<unsigned char>(input[i])) || input[i] == '.')) {
                ++i;
            }
            tokens.push_back(input.substr(start, i - start));
        } else if (std::isalpha(c) || c == '_') {
            const auto start = i;
            while (i < input.size()
                   && (std::isalnum(static_cast<unsigned char>(input[i])) || input[i] == '_')) {
                ++i;
            }
            tokens.push_back(input.substr(start, i - start));
        } else if (input.compare(i, 2, "**") == 0) {
            tokens.emplace_back("**");
            i += 2;
        } else if (std::string("+-*/^(),").find(input[i]) != std::string::npos) {
            tokens.emplace_back(1, input[i]);
            ++i;
        } else {
            throw std::runtime_error("unsupported character");
        }
    }
    return tokens;
}

class Parser
{
public:
    explicit Parser(std::vector<std::string> tokens) : tokens_(std::move(tokens)) {}

    NodePtr parse()
    {
        auto node = expression();
        if (pos_ != tokens_.size()) {
            throw std::runtime_error("unexpected token");
        }
        return node;
    }

private:
    std::vector<std::string> tokens_;
    std::size_t pos_ = 0;

    bool at(const char *token) const
    {
        return pos_ < tokens_.size() && tokens_[pos_] == token;
    }

    const std::string &next()
    {
        if (pos_ >= tokens_.size()) {
            throw std::runtime_error("unexpected end");
        }
        return tokens_[pos_++];
    }

    void expect(const char *token)
    {
        if (next() != token) {
            throw std::runtime_error("unbalanced expression");
        }
    }

    NodePtr expression()
    {
        auto left = term();
        while (at("+") || at("-")) {
            const auto kind = next() == "+" ? Kind::Add : Kind::Subtract;
            left = make(kind, std::move(left), term());
        }
        return left;
    }

    NodePtr term()
    {
        auto left = unary();
        while (at("*") || at("/")) {
            const auto kind = next() == "*" ? Kind::Multiply : Kind::Divide;
            left = make(kind, std::move(left), unary());
        }
        return left;
    }

    NodePtr unary()
    {
        if (at("-")) {
            next();
            auto node = make(Kind::Negate);
            node->args.push_back(unary());
            return node;
        }
        if (at("+")) {
            next();
            return unary();
        }
        return power();
    }

    NodePtr power()
    {
        auto base = primary();
        if (at("**") || at("^")) {
            next();
            return make(Kind::Power, std::move(base), unary());
        }
        return base;
    }

    NodePtr primary()
    {
        const auto token = next();
        if (token == "(") {
            auto node = expression();
            expect(")");
            return node;
        }
        const auto first = static_cast<unsigned char>(token[0]);
        if (std::isdigit(first) || token[0] == '.') {
            return make(Kind::Number, token);
        }
        if (!std::isalpha(first) && token[0] != '_') {
            throw std::runtime_error("unexpected token");
        }
        if (!at("(")) {
            return make(Kind::Symbol, token);
        }
        next();
        auto call = make(Kind::Call, token);
        if (!at(")")) {
            call->args.push_back(expression());
            while (at(",")) {
                next();
                call->args.push_back(expression());
            }
        }
        expect(")");
        return call;
    }
};

bool is_sum(const std::string &text)
{
    int depth = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = text[i];
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
        } else if (depth == 0 && i > 0 && (c == '+' || c == '-') && text[i - 1] == ' ') {
            return true;
        }
    }
    return false;
}

// Same symbols in a different order, such as `x + 1` and `1 + x`: a
// rewrite, not a computation worth a step.
bool reordered(const std::string &before, const std::string &after)
{
    std::string a;
    std::string b;
    for (const auto c : before) {
        if (!std::isspace(static_cast<unsigned char>(c)) && c != '(' && c != ')') {
            a += c;
        }
    }
    for (const auto c : after) {
        if (!std::isspace(static_cast<unsigned char>(c)) && c != '(' && c != ')') {
            b += c;
        }
    }
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}

std::string factor(const std::string &text, bool leading)
{
    const bool negative = !text.empty() && text[0] == '-';
    return is_sum(text) || (negative && !leading) ? "(" + text + ")" : text;
}

bool fraction_parts(const std::string &text, Expr &numerator, Expr &denominator)
{
    const auto value = SymEngine::parse(text);
    if (!SymEngine::is_a<SymEngine::Integer>(*value) && !SymEngine::is_a<SymEngine::Rational>(*value)) {
        return false;
    }
    SymEngine::as_numer_denom(value, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    return true;
}

class Reducer
{
public:
    explicit Reducer(StepTrace &trace) : trace_(trace) {}

    std::string reduce(const Node &node)
    {
        switch (node.kind) {
        case Kind::Number:
        case Kind::Symbol:
            return canonical(node.text);
        case Kind::Negate:
            return step("negate", "-" + wrap(reduce(*node.args[0])));
        case Kind::Add: {
            const auto left = reduce(*node.args[0]);
            const auto right = reduce(*node.args[1]);
            const auto sum = fractions(left, right, true);
            return sum.empty() ? step("add", left + " + " + factor(right, false)) : sum;
        }
        case Kind::Subtract: {
            const auto left = reduce(*node.args[0]);
            const auto right = reduce(*node.args[1]);
            const auto difference = fractions(left, right, false);
            return difference.empty() ? step("subtract", left + " - " + factor(right, false)) : difference;
        }
        case Kind::Multiply: {
            const auto left = reduce(*node.args[0]);
            const auto right = reduce(*node.args[1]);
            return step("multiply", factor(left, true) + "*" + factor(right, false));
        }
        case Kind::Divide: {
            const auto left = reduce(*node.args[0]);
            const auto right = reduce(*node.args[1]);
            return step("divide", factor(left, true) + "/" + wrap(right));
        }
        case Kind::Power: {
            const auto base = reduce(*node.args[0]);
            const auto exponent = reduce(*node.args[1]);
            return step("power", wrap(base) + "**" + wrap(exponent));
        }
        case Kind::Call: {
            std::string call = node.text + "(";
            for (std::size_t i = 0; i < node.args.size(); ++i) {
                call += (i == 0 ? "" : ", ") + reduce(*node.args[i]);
            }
            call += ")";
            return step(node.text == "sqrt" ? "square_root" : "evaluate_function", call);
        }
        }
        throw std::runtime_error("unknown node");
    }

private:
    StepTrace &trace_;

    std::string fractions(const std::string &left, const std::string &right, bool adding)
    {
        Expr left_numerator;
        Expr left_denominator;
        Expr right_numerator;
        Expr right_denominator;
        if (!fraction_parts(left, left_numerator, left_denominator)
            || !fraction_parts(right, right_numerator, right_denominator)
            || (SymEngine::eq(*left_denominator, *SymEngine::one)
                && SymEngine::eq(*right_denominator, *SymEngine::one))) {
            return {};
        }
        const Expr common = SymEngine::lcm(
            SymEngine::down_cast<const SymEngine::Integer &>(*left_denominator),
            SymEngine::down_cast<const SymEngine::Integer &>(*right_denominator)
        );
        const auto scaled_left = SymEngine::mul(left_numerator, SymEngine::div(common, left_denominator));
        const auto scaled_right = SymEngine::mul(right_numerator, SymEngine::div(common, right_denominator));
        const auto sign = adding ? " + " : " - ";
        const auto over_common = wrap(str(scaled_left)) + "/" + str(common) + sign
            + wrap(str(scaled_right)) + "/" + str(common);
        if (!SymEngine::eq(*left_denominator, *common) || !SymEngine::eq(*right_denominator, *common)) {
            trace_.add("common_denominator", left + sign + factor(right, false), over_common, true);
        }
        const auto total = adding ? SymEngine::add(scaled_left, scaled_right)
                                  : SymEngine::sub(scaled_left, scaled_right);
        const bool negative = SymEngine::down_cast<const SymEngine::Integer &>(*total).is_negative();
        const auto combined = (negative ? "-" : "") + str(negative ? SymEngine::neg(total) : total)
            + "/" + str(common);
        trace_.add(adding ? "add_numerators" : "subtract_numerators", over_common, combined, true);
        const auto after = canonical(combined);
        trace_.add("simplify_fraction", combined, after);
        return after;
    }

    std::string step(const char *rule, const std::string &before)
    {
        const auto after = canonical(before);
        if (!reordered(before, after)) {
            trace_.add(rule, before, after);
        }
        return after;
    }
};

} // namespace

void trace_evaluation(
    const std::string &expression,
    const std::string &result,
    StepTrace &trace
)
{
    const auto tree = Parser(tokenize(expression)).parse();
    const auto reduced = Reducer(trace).reduce(*tree);
    trace.add("simplify", reduced, result);
    if (trace.empty()) {
        trace.add("identity", expression, result, true);
    }
}

} // namespace mathsdk
