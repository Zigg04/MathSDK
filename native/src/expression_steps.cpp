#include "steps.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/eval_double.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/ntheory.h>
#include <symengine/parser.h>
#include <symengine/rational.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/visitor.h>

namespace mathsdk
{

namespace
{

enum class Kind { Number, Symbol, Call, Negate, Add, Subtract, Multiply, Divide, Power };

struct Node {
    Kind kind;
    std::string text;
    std::vector<std::unique_ptr<Node>> args;
    std::string value;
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

constexpr const char *implicit_product = " ";

bool is_digit(const std::string &text, std::size_t i)
{
    return i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]));
}

bool is_letter(const std::string &text, std::size_t i)
{
    if (i >= text.size()) {
        return false;
    }
    const auto c = static_cast<unsigned char>(text[i]);
    return std::isalpha(c) || c == '_' || c >= 0x80;
}

std::vector<std::string> tokenize(const std::string &input)
{
    std::vector<std::string> tokens;
    std::size_t i = 0;
    while (i < input.size()) {
        const auto c = static_cast<unsigned char>(input[i]);
        if (std::isspace(c)) {
            ++i;
        } else if (is_digit(input, i) || c == '.') {
            const auto start = i;
            while (is_digit(input, i) || input.compare(i, 1, ".") == 0) {
                ++i;
            }
            if (input.compare(i, 1, "e") == 0 || input.compare(i, 1, "E") == 0) {
                const auto exponent = i + (input.compare(i + 1, 1, "+") == 0 || input.compare(i + 1, 1, "-") == 0 ? 2 : 1);
                for (i = is_digit(input, exponent) ? exponent : i; is_digit(input, i);) {
                    ++i;
                }
            }
            tokens.push_back(input.substr(start, i - start));
            if (is_letter(input, i)) {
                tokens.emplace_back(implicit_product);
            }
        } else if (is_letter(input, i)) {
            const auto start = i;
            while (is_letter(input, i) || is_digit(input, i)) {
                ++i;
            }
            tokens.push_back(input.substr(start, i - start));
        } else if (input.compare(i, 2, "**") == 0) {
            tokens.emplace_back("**");
            i += 2;
        } else if (c == '@') {
            tokens.emplace_back("**");
            ++i;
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
        // 2x**3 is 2*x**3, and 1/2x is 1/(2*x).
        if (at(implicit_product)) {
            next();
            return make(Kind::Multiply, std::move(base), power());
        }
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
        if (is_digit(token, 0) || token[0] == '.') {
            return make(Kind::Number, token);
        }
        if (!is_letter(token, 0)) {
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
        if (token == "pow" && call->args.size() == 2) {
            return make(Kind::Power, std::move(call->args[0]), std::move(call->args[1]));
        }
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

// Same symbols in a different order, such as `x + 1` and `1 + x`, or
// `x - 1` and `-1 + x`: a rewrite, not a computation worth a step.
bool reordered(const std::string &before, const std::string &after)
{
    const auto layout = [](char c) {
        return std::isspace(static_cast<unsigned char>(c)) || c == '(' || c == ')' || c == '+';
    };
    std::string a;
    std::string b;
    for (const auto c : before) {
        if (!layout(c)) {
            a += c;
        }
    }
    for (const auto c : after) {
        if (!layout(c)) {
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
    const auto value = mathsdk::parse(text);
    if (!SymEngine::is_a<SymEngine::Integer>(*value) && !SymEngine::is_a<SymEngine::Rational>(*value)) {
        return false;
    }
    SymEngine::as_numer_denom(value, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    return true;
}

enum class Binding { Sum, Negative, Product, Power, Atom };

Binding binding_of(const std::string &text)
{
    if (is_sum(text)) {
        return Binding::Sum;
    }
    if (!text.empty() && text[0] == '-') {
        return Binding::Negative;
    }
    if (is_atom(text)) {
        return Binding::Atom;
    }
    int depth = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = text[i];
        if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
        } else if (depth == 0 && text.compare(i, 2, "**") == 0) {
            ++i;
        } else if (depth == 0 && (c == '*' || c == '/')) {
            return Binding::Product;
        }
    }
    return Binding::Power;
}

// Prints the whole expression a step belongs to, with `focus` written as
// `text` and every part already worked out as its value. Parentheses depend
// only on the operators around `focus` and on `text`, so two prints that
// differ in `text` are the same outside `start`..`end`.
class ContextPrinter
{
public:
    ContextPrinter(const Node &root, const Node &focus, const std::string &text) : focus_(focus), text_(text)
    {
        child(root, false, true);
    }

    const std::string &out() const { return out_; }
    boost::json::array range() const { return {start_, end_}; }

private:
    const Node &focus_;
    const std::string &text_;
    std::string out_;
    std::size_t start_ = 0;
    std::size_t end_ = 0;

    const std::string &fixed_text(const Node &node) const
    {
        return &node == &focus_ ? text_ : node.value;
    }

    Binding binding(const Node &node) const
    {
        const auto &fixed = fixed_text(node);
        if (!fixed.empty()) {
            return binding_of(fixed);
        }
        switch (node.kind) {
        case Kind::Add:
        case Kind::Subtract:
            return Binding::Sum;
        case Kind::Negate:
            return Binding::Negative;
        case Kind::Multiply:
        case Kind::Divide:
            return Binding::Product;
        case Kind::Power:
            return Binding::Power;
        default:
            return Binding::Atom;
        }
    }

    void child(const Node &node, bool parenthesized, bool leading)
    {
        const auto start = out_.size();
        out_ += parenthesized ? "(" : "";
        print(node, leading || parenthesized);
        out_ += parenthesized ? ")" : "";
        if (&node == &focus_) {
            start_ = start;
            end_ = out_.size();
        }
    }

    void print(const Node &node, bool leading)
    {
        const auto &fixed = fixed_text(node);
        if (!fixed.empty()) {
            out_ += fixed;
            return;
        }
        const auto left = node.args.empty() ? Binding::Atom : binding(*node.args[0]);
        const auto right = node.args.size() < 2 ? Binding::Atom : binding(*node.args[1]);
        switch (node.kind) {
        case Kind::Number:
        case Kind::Symbol:
            out_ += node.text;
            break;
        case Kind::Negate:
            out_ += "-";
            child(*node.args[0], left < Binding::Power, false);
            break;
        case Kind::Add:
        case Kind::Subtract:
            child(*node.args[0], false, leading);
            out_ += node.kind == Kind::Add ? " + " : " - ";
            child(*node.args[1], right < Binding::Product, false);
            break;
        case Kind::Multiply:
        case Kind::Divide:
            child(*node.args[0], left == Binding::Sum || (left == Binding::Negative && !leading), leading);
            out_ += node.kind == Kind::Multiply ? "*" : "/";
            child(*node.args[1], right < Binding::Power, false);
            break;
        case Kind::Power:
            child(*node.args[0], left != Binding::Atom, false);
            out_ += "**";
            child(*node.args[1], right != Binding::Atom, false);
            break;
        case Kind::Call:
            out_ += node.text + "(";
            for (std::size_t i = 0; i < node.args.size(); ++i) {
                out_ += i == 0 ? "" : ", ";
                child(*node.args[i], false, true);
            }
            out_ += ")";
            break;
        }
    }
};

class Reducer
{
public:
    Reducer(StepTrace &trace, Node &root) : trace_(trace), root_(root) {}

    std::string reduce() { return reduce(root_); }

private:
    StepTrace &trace_;
    Node &root_;

    std::string reduce(Node &node)
    {
        return value_of(node);
    }

    void record(
        Node &node,
        const char *rule,
        const std::string &before,
        const std::string &after,
        bool force = false
    )
    {
        const auto size = trace_.size();
        trace_.add(rule, before, after, force);
        if (trace_.size() == size) {
            return;
        }
        const ContextPrinter whole_before(root_, node, node.value);
        const ContextPrinter whole_after(root_, node, after);
        node.value = after;
        trace_.set_context(size, {
            {"before", whole_before.out()},
            {"before_range", whole_before.range()},
            {"after", whole_after.out()},
            {"after_range", whole_after.range()},
        });
    }

    std::string value_of(Node &node)
    {
        switch (node.kind) {
        case Kind::Number:
        case Kind::Symbol:
            return canonical(node.text);
        case Kind::Negate:
            return step(node, "negate", "-" + wrap(reduce(*node.args[0])));
        case Kind::Add: {
            const auto left = reduce(*node.args[0]);
            const auto right = reduce(*node.args[1]);
            const auto sum = fractions(node, left, right, true);
            if (!sum.empty()) {
                return sum;
            }
            const auto before = trace_.size();
            const auto result = step(node, "add", left + " + " + factor(right, false));
            columns(left, right, true, result, before);
            return result;
        }
        case Kind::Subtract: {
            const auto left = reduce(*node.args[0]);
            const auto right = reduce(*node.args[1]);
            const auto difference = fractions(node, left, right, false);
            if (!difference.empty()) {
                return difference;
            }
            const auto before = trace_.size();
            const auto result = step(node, "subtract", left + " - " + factor(right, false));
            columns(left, right, false, result, before);
            return result;
        }
        case Kind::Multiply: {
            const auto left = reduce(*node.args[0]);
            const auto right = reduce(*node.args[1]);
            const auto multiplier = binding_of(right) < Binding::Power ? "(" + right + ")" : right;
            return step(node, "multiply", factor(left, true) + "*" + multiplier);
        }
        case Kind::Divide: {
            const auto left = reduce(*node.args[0]);
            const auto right = reduce(*node.args[1]);
            return step(node, "divide", factor(left, true) + "/" + wrap(right));
        }
        case Kind::Power: {
            const auto base = reduce(*node.args[0]);
            const auto exponent = reduce(*node.args[1]);
            return step(node, "power", wrap(base) + "**" + wrap(exponent));
        }
        case Kind::Call: {
            std::string call = node.text + "(";
            std::string last;
            for (std::size_t i = 0; i < node.args.size(); ++i) {
                last = reduce(*node.args[i]);
                call += (i == 0 ? "" : ", ") + last;
            }
            call += ")";
            if (node.text == "sqrt" && node.args.size() == 1) {
                const auto extracted = extract_square_factor(node, call, last);
                if (!extracted.empty()) {
                    return extracted;
                }
            }
            long long base = 0;
            int exponent = 0;
            if (node.text == "log" && node.args.size() == 1 && perfect_power(parse(last), base, exponent)) {
                const auto after = canonical(call);
                record(node, "log_of_power", call, after, true);
                return after;
            }
            return step(node, node.text == "sqrt" ? "square_root" : "evaluate_function", call);
        }
        }
        throw std::runtime_error("unknown node");
    }

    std::string fractions(Node &node, const std::string &left, const std::string &right, bool adding)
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
            record(node, "common_denominator", left + sign + factor(right, false), over_common, true);
        }
        const auto total = adding ? SymEngine::add(scaled_left, scaled_right)
                                  : SymEngine::sub(scaled_left, scaled_right);
        const bool negative = SymEngine::down_cast<const SymEngine::Integer &>(*total).is_negative();
        const auto combined = (negative ? "-" : "") + str(negative ? SymEngine::neg(total) : total)
            + "/" + str(common);
        record(node, adding ? "add_numerators" : "subtract_numerators", over_common, combined, true);
        const auto after = canonical(combined);
        record(node, "simplify_fraction", combined, after);
        return after;
    }

    void columns(const std::string &left, const std::string &right, bool adding, const std::string &result_text, std::size_t before)
    {
        auto top = decimal_digits(left);
        auto bottom = decimal_digits(right);
        if (trace_.size() == before || !top || !bottom) {
            return;
        }
        const auto decimals = std::max(top->second.size(), bottom->second.size());
        const auto places = std::max(top->first.size(), bottom->first.size()) + decimals;
        const auto digit_at = [&](const auto &number, std::size_t place) -> int {
            const auto &[whole, fraction] = number;
            const auto &digits = place < decimals ? fraction : whole;
            const auto index = place < decimals ? static_cast<std::ptrdiff_t>(decimals - 1 - place)
                                                : static_cast<std::ptrdiff_t>(whole.size() - 1 - (place - decimals));
            return index >= 0 && index < static_cast<std::ptrdiff_t>(digits.size()) ? digits[index] - '0' : -1;
        };
        const auto padded = [&](const auto &number) {
            std::string digits;
            for (auto place = places; place-- > 0;) {
                digits += static_cast<char>('0' + std::max(digit_at(number, place), 0));
            }
            return digits;
        };
        const bool swapped = !adding && padded(*top) < padded(*bottom);
        if (swapped) {
            std::swap(top, bottom);
        }
        boost::json::array result;
        std::string written;
        int carry = 0;
        for (std::size_t place = 0; place < places; ++place) {
            const auto upper = digit_at(*top, place);
            const auto lower = digit_at(*bottom, place);
            boost::json::object column{
                {"top", upper < 0 ? boost::json::value(nullptr) : boost::json::value(upper)},
                {"bottom", lower < 0 ? boost::json::value(nullptr) : boost::json::value(lower)},
            };
            const auto value = adding ? std::max(upper, 0) + std::max(lower, 0) + carry
                                      : std::max(upper, 0) - std::max(lower, 0) - carry;
            const auto write = (value + 10) % 10;
            carry = adding ? value / 10 : value < 0;
            column["write"] = write;
            column[adding ? "carry" : "borrow"] = carry;
            result.push_back(std::move(column));
            written.insert(written.begin(), static_cast<char>('0' + write));
        }
        if (decimals > 0) {
            written.insert(places - decimals, ".");
        }
        // Decimals are doubles: past their 15 digits the engine's result is
        // rounded and the columns would end in a different number.
        if (significant((carry == 1 ? "1" : "") + written) != significant(result_text.substr(swapped ? 1 : 0))) {
            return;
        }
        boost::json::object data{{"columns", std::move(result)}};
        if (decimals > 0) {
            data["decimals"] = decimals;
        }
        if (swapped) {
            data["swapped"] = true;
        }
        trace_.set_data(trace_.size() - 1, std::move(data));
    }

    static std::string significant(std::string number)
    {
        if (number.find('.') != std::string::npos) {
            number.erase(number.find_last_not_of('0') + 1);
            if (number.back() == '.') {
                number.pop_back();
            }
        }
        return number.erase(0, std::min(number.find_first_not_of('0'), number.size()));
    }

    static std::optional<std::pair<std::string, std::string>> decimal_digits(const std::string &text)
    {
        const auto point = text.find('.');
        const auto whole = text.substr(0, point);
        const auto fraction = point == std::string::npos ? "" : text.substr(point + 1);
        const auto digits = [](const std::string &part) {
            return std::all_of(part.begin(), part.end(), [](char c) {
                return std::isdigit(static_cast<unsigned char>(c)) != 0;
            });
        };
        if (whole.empty() || !digits(whole) || !digits(fraction)) {
            return std::nullopt;
        }
        return std::pair{whole, fraction};
    }

    std::string extract_square_factor(Node &node, const std::string &call, const std::string &radicand)
    {
        long long outside = 1;
        long long inside = 1;
        if (!split_square(mathsdk::parse(radicand), outside, inside) || inside == 1) {
            return {};
        }
        const auto factored = "sqrt(" + std::to_string(outside * outside) + "*"
            + std::to_string(inside) + ")";
        record(node, "factor_radicand", call, factored, true);
        const auto after = canonical(factored);
        record(node, "extract_square_factor", factored, after, true);
        return after;
    }

    std::string step(Node &node, const char *rule, const std::string &before)
    {
        const auto after = canonical(before);
        if (!reordered(before, after)) {
            record(node, rule, before, after);
        }
        return after;
    }
};

std::string text_of(const Node &node)
{
    std::string op;
    switch (node.kind) {
    case Kind::Number:
    case Kind::Symbol:
        return node.text;
    case Kind::Negate:
        return "(-" + text_of(*node.args[0]) + ")";
    case Kind::Call: {
        std::string call = node.text + "(";
        for (std::size_t i = 0; i < node.args.size(); ++i) {
            call += (i == 0 ? "" : ", ") + text_of(*node.args[i]);
        }
        return call + ")";
    }
    case Kind::Add:
        op = " + ";
        break;
    case Kind::Subtract:
        op = " - ";
        break;
    case Kind::Multiply:
        op = "*";
        break;
    case Kind::Divide:
        op = "/";
        break;
    case Kind::Power:
        op = "**";
        break;
    }
    const auto is_sum = [](const Node &each) { return each.kind == Kind::Add || each.kind == Kind::Subtract; };
    const auto is_product = [](const Node &each) { return each.kind == Kind::Multiply || each.kind == Kind::Divide; };
    auto left = text_of(*node.args[0]);
    if ((is_sum(node) && is_sum(*node.args[0])) || (is_product(node) && is_product(*node.args[0]))) {
        left = left.substr(1, left.size() - 2);
    }
    return "(" + left + op + text_of(*node.args[1]) + ")";
}

void collect_call_domain(const Node &call, TypedDomain &domain)
{
    using Part = std::vector<Expr> TypedDomain::*;
    constexpr Part radicands = &TypedDomain::radicands;
    constexpr Part logarithms = &TypedDomain::logarithms;
    constexpr Part poles = &TypedDomain::poles;
    constexpr Part others = &TypedDomain::others;
    static const std::multimap<std::pair<std::string, std::size_t>, std::pair<Part, const char *>> needs{
        {{"sqrt", 1}, {radicands, "u"}},
        {{"log", 1}, {logarithms, "u"}},
        {{"ln", 1}, {logarithms, "u"}},
        {{"log", 2}, {logarithms, "u"}},
        {{"log", 2}, {logarithms, "v"}},
        {{"log", 2}, {poles, "v - 1"}},
        {{"asin", 1}, {radicands, "1 - u**2"}},
        {{"acos", 1}, {radicands, "1 - u**2"}},
        {{"asec", 1}, {radicands, "u**2 - 1"}},
        {{"acsc", 1}, {radicands, "u**2 - 1"}},
        {{"acosh", 1}, {radicands, "u - 1"}},
        {{"atanh", 1}, {logarithms, "1 - u**2"}},
        {{"acoth", 1}, {logarithms, "u**2 - 1"}},
        {{"asech", 1}, {logarithms, "u"}},
        {{"asech", 1}, {radicands, "1 - u"}},
        {{"acsch", 1}, {poles, "u"}},
        {{"tan", 1}, {poles, "cos(u)"}},
        {{"sec", 1}, {poles, "cos(u)"}},
        {{"cot", 1}, {poles, "sin(u)"}},
        {{"csc", 1}, {poles, "sin(u)"}},
        {{"coth", 1}, {poles, "u"}},
        {{"csch", 1}, {poles, "u"}},
        {{"factorial", 1}, {radicands, "u"}},
        // 0 only for 0, -1, -2...
        {{"gamma", 1}, {others, "abs(u) + u + abs(sin(pi*u))"}},
        {{"loggamma", 1}, {logarithms, "u"}},
        {{"atan2", 2}, {others, "abs(u) + abs(v)"}},
        {{"lambertw", 1}, {radicands, "u + exp(-1)"}},
        {{"lambertw", 2}, {radicands, "u + exp(-1)"}},
        {{"lambertw", 2}, {logarithms, "-u"}},
    };
    static const std::set<std::string> anywhere{
        "sin", "cos", "atan", "acot", "sinh", "cosh", "tanh", "sech", "asinh", "exp", "erf", "erfc",
        "abs", "sign", "floor", "ceiling", "max", "min",
    };
    const auto name = call.text.compare(0, 3, "arc") == 0 ? "a" + call.text.substr(3) : call.text;
    const auto [first, last] = needs.equal_range({name, call.args.size()});
    if (first == last && anywhere.count(name) == 0) {
        domain.unknown.push_back(parse(text_of(call)));
    }
    for (auto need = first; need != last; ++need) {
        SymEngine::map_basic_basic arguments{{SymEngine::symbol("u"), parse(text_of(*call.args.front()))}};
        arguments[SymEngine::symbol("v")] = parse(text_of(*call.args.back()));
        const auto &[part, condition] = need->second;
        (domain.*part).push_back(SymEngine::subs(parse(condition), arguments));
        if (part == radicands || part == logarithms) {
            domain.real.push_back((domain.*part).back());
        }
    }
}

void collect_power_domain(const Node &power, const Expr &exponent, TypedDomain &domain)
{
    const auto base = parse(text_of(*power.args[0]));
    const auto letters = SymEngine::free_symbols(*parse(text_of(power)));
    if (letters.size() != 1 || (SymEngine::free_symbols(*base).empty() && SymEngine::eval_double(*base) > 0)) {
        return;
    }
    const bool is_constant = SymEngine::free_symbols(*exponent).empty();
    if (is_constant) {
        (SymEngine::eval_double(*exponent) < 0 ? domain.logarithms : domain.radicands).push_back(base);
    } else {
        domain.others.push_back(parse("1/" + text_of(power)));
    }
    domain.real.push_back(base);
}

void collect_domain(const Node &node, TypedDomain &domain)
{
    if (node.kind == Kind::Divide) {
        domain.denominators.push_back(parse(text_of(*node.args[1])));
    } else if (node.kind == Kind::Power) {
        const auto exponent = typed_exponent(parse(text_of(*node.args[1])));
        if (SymEngine::is_a_Number(*exponent)
            && SymEngine::down_cast<const SymEngine::Number &>(*exponent).is_negative()) {
            domain.denominators.push_back(parse(text_of(*node.args[0])));
        }
        if (SymEngine::is_a<SymEngine::Rational>(*exponent)) {
            domain.real.push_back(parse(text_of(*node.args[0])));
            const auto index = SymEngine::down_cast<const SymEngine::Rational &>(*exponent).get_den();
            if (index->as_integer_class() % 2 == 0) {
                domain.radicands.push_back(domain.real.back());
            }
        }
        if (!SymEngine::is_a_Number(*exponent)) {
            collect_power_domain(node, exponent, domain);
        }
    } else if (node.kind == Kind::Call) {
        collect_call_domain(node, domain);
    }
    for (const auto &arg : node.args) {
        collect_domain(*arg, domain);
    }
}

} // namespace

void trace_evaluation(
    const std::string &expression,
    const std::string &result,
    StepTrace &trace
)
{
    const auto tree = Parser(tokenize(expression)).parse();
    const auto reduced = Reducer(trace, *tree).reduce();
    trace.add("simplify", reduced, result);
    if (trace.empty()) {
        trace.add("identity", expression, result, true);
    }
}

static TypedDomain domain_as_typed(const std::string &text)
{
    check_nesting(text);
    TypedDomain domain;
    const auto equals = text.find('=');
    try {
        collect_domain(*Parser(tokenize(text.substr(0, equals))).parse(), domain);
        if (equals != std::string::npos) {
            collect_domain(*Parser(tokenize(text.substr(equals + 1))).parse(), domain);
        }
    } catch (const std::runtime_error &error) {
        throw SymEngine::NotImplementedError(std::string("the domain cannot be read: ") + error.what());
    }
    return domain;
}

// SymEngine cancels while parsing, so `x**2/x` reaches every operation as
// `x`; the typed text still has the denominator.
TypedDomain typed_domain(const std::string &text, const std::vector<Var> &unknowns)
{
    auto domain = domain_as_typed(text);
    for (const auto &call : domain.unknown) {
        for (const auto &x : unknowns) {
            if (SymEngine::has_symbol(*call, *x)) {
                throw SymEngine::NotImplementedError("it is not known where " + str(call) + " has a value");
            }
        }
    }
    return domain;
}

TypedDomain typed_domain_without_letters(const std::string &text, const std::vector<Var> &unknowns)
{
    const auto domain = typed_domain(text, unknowns);
    for (const auto *part : {&domain.denominators, &domain.radicands, &domain.logarithms, &domain.poles, &domain.others}) {
        for (const auto &each : *part) {
            const auto symbols = SymEngine::free_symbols(*each);
            const auto known = std::count_if(unknowns.begin(), unknowns.end(), [&](const auto &x) {
                return SymEngine::has_symbol(*each, *x);
            });
            if (known > 0 && static_cast<std::size_t>(known) < symbols.size()) {
                throw SymEngine::NotImplementedError("where " + str(each) + " has a value depends on its letters");
            }
        }
    }
    return domain;
}

std::vector<Expr> typed_denominators(const std::string &text)
{
    return domain_as_typed(text).denominators;
}

} // namespace mathsdk
