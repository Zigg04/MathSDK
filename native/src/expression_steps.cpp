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
    return "(" + text_of(*node.args[0]) + op + text_of(*node.args[1]) + ")";
}

void collect_denominators(const Node &node, std::vector<Expr> &out)
{
    if (node.kind == Kind::Divide) {
        out.push_back(parse(text_of(*node.args[1])));
    } else if (node.kind == Kind::Power) {
        const auto exponent = parse(text_of(*node.args[1]));
        if (SymEngine::is_a_Number(*exponent)
            && SymEngine::down_cast<const SymEngine::Number &>(*exponent).is_negative()) {
            out.push_back(parse(text_of(*node.args[0])));
        }
    }
    for (const auto &arg : node.args) {
        collect_denominators(*arg, out);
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

// SymEngine cancels while parsing, so `x**2/x` reaches every operation as
// `x`; the typed text still has the denominator. Text this parser cannot
// read yields none, and only the parsed form's denominators remain.
std::vector<Expr> typed_denominators(const std::string &text)
{
    std::vector<Expr> denominators;
    try {
        const auto equals = text.find('=');
        collect_denominators(*Parser(tokenize(text.substr(0, equals))).parse(), denominators);
        if (equals != std::string::npos) {
            collect_denominators(*Parser(tokenize(text.substr(equals + 1))).parse(), denominators);
        }
    } catch (const std::exception &) {
        denominators.clear();
    }
    return denominators;
}

} // namespace mathsdk
