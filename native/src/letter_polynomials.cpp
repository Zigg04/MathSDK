#include "parametric_equations.h"

#include <algorithm>
#include <map>

#include <symengine/add.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/subs.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{

// The solution near a numeric one is a power series in the letters, whose terms
// come one degree at a time, and it stops when it is a polynomial. leading*v
// always is one when v is a fraction.
std::optional<std::pair<Expr, Expr>> root_in_letters(const Expr &poly, const Var &v)
{
    constexpr long points[] = {7, 11, 13, 17};
    constexpr std::size_t max_degree = 12;
    static const auto h = SymEngine::symbol("__mathsdk_h");
    std::vector<Var> letters;
    for (const auto &each : SymEngine::free_symbols(*poly)) {
        if (!SymEngine::eq(*each, *v)) {
            letters.push_back(SymEngine::rcp_static_cast<const SymEngine::Symbol>(each));
        }
    }
    if (letters.empty() || letters.size() > std::size(points) || !SymEngine::is_polynomial(*poly, {letters.begin(), letters.end()})) {
        return std::nullopt;
    }
    const auto coefficients = coefficients_of(poly, v);
    const auto n = coefficients.size() - 1;
    const auto &leading = coefficients.back();
    SymEngine::map_basic_basic scaled;
    SymEngine::map_basic_basic near;
    SymEngine::map_basic_basic back{{h, SymEngine::one}};
    for (std::size_t i = 0; i < letters.size(); ++i) {
        const auto point = SymEngine::integer(points[i]);
        scaled[letters[i]] = SymEngine::mul(h, letters[i]);
        near[letters[i]] = SymEngine::add(point, SymEngine::mul(h, letters[i]));
        back[letters[i]] = SymEngine::sub(letters[i], point);
    }
    Expr monic = SymEngine::pow(v, SymEngine::integer(static_cast<long>(n)));
    std::size_t highest = 0;
    for (std::size_t power = 0; power < n; ++power) {
        const auto each = SymEngine::expand(SymEngine::mul(
            coefficients[power], SymEngine::pow(leading, SymEngine::integer(static_cast<long>(n - 1 - power)))
        ));
        const auto by_degree = coefficients_of(SymEngine::expand(SymEngine::subs(each, scaled)), h);
        if (!by_degree.empty()) {
            highest = std::max(highest, (by_degree.size() - 1 + n - power - 1) / (n - power));
        }
        monic = SymEngine::add(monic, SymEngine::mul(each, SymEngine::pow(v, SymEngine::integer(static_cast<long>(power)))));
    }
    if (highest > max_degree) {
        return std::nullopt;
    }
    const auto around = SymEngine::expand(SymEngine::subs(monic, near));
    auto numeric = SymEngine::expand(SymEngine::subs(around, {{h, SymEngine::zero}}));
    std::map<std::string, std::pair<Expr, long>> starts;
    while (SymEngine::has_symbol(*numeric, *v)) {
        const auto root = rational_root(numeric, v, coefficients_of(numeric, v));
        if (root.is_null()) {
            break;
        }
        ++starts.emplace(str(root), std::pair{root, 0L}).first->second.second;
        numeric = divide_by_root(numeric, v, root);
    }
    for (const auto &[text, start] : starts) {
        // A root that is there twice is a simple one of the derivative.
        Expr simple = around;
        for (long times = 1; times < start.second; ++times) {
            simple = SymEngine::expand(simple->diff(v));
        }
        const auto slope = SymEngine::expand(SymEngine::subs(simple->diff(v), {{h, SymEngine::zero}, {v, start.first}}));
        auto root = start.first;
        for (std::size_t degree = 1; degree <= highest; ++degree) {
            const auto left = coefficients_of(SymEngine::expand(SymEngine::subs(simple, {{v, root}})), h);
            if (degree < left.size()) {
                const auto term = SymEngine::div(SymEngine::neg(left[degree]), slope);
                root = SymEngine::expand(SymEngine::add(root, SymEngine::mul(term, SymEngine::pow(h, SymEngine::integer(static_cast<long>(degree))))));
            }
        }
        const auto found = SymEngine::expand(SymEngine::subs(root, back));
        if (SymEngine::eq(*SymEngine::expand(SymEngine::subs(monic, {{v, found}})), *SymEngine::zero)) {
            return std::pair{found, leading};
        }
    }
    return std::nullopt;
}

} // namespace mathsdk
