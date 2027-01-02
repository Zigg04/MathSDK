#ifndef MATHSDK_TRIPLE_CENTER_CUBIC_H
#define MATHSDK_TRIPLE_CENTER_CUBIC_H

#include <symengine/add.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>

namespace mathsdk
{

SymEngine::RCP<const SymEngine::Basic> without_hidden_zeros(const SymEngine::RCP<const SymEngine::Basic> &sum);

// sqrt(2) from 2*sqrt(2): only what is a positive number leaves the root.
inline SymEngine::RCP<const SymEngine::Basic> cube_root(const SymEngine::RCP<const SymEngine::Basic> &cube)
{
    using namespace SymEngine;
    const auto third = div(one, integer(3));
    const auto is_positive = [](const RCP<const Basic> &value) {
        return (is_a<Integer>(*value) || is_a<Rational>(*value)) && down_cast<const Number &>(*value).is_positive();
    };
    RCP<const Basic> outside = one;
    RCP<const Basic> inside = one;
    for (const auto &factor : is_a<Mul>(*cube) ? cube->get_args() : vec_basic{cube}) {
        const auto parts = is_a<Pow>(*factor) ? factor->get_args() : vec_basic{factor, one};
        if (is_positive(parts[0]) && is_a_Number(*parts[1])) {
            outside = mul(outside, pow(parts[0], mul(parts[1], third)));
        } else {
            inside = mul(inside, factor);
        }
    }
    return mul(outside, pow(inside, third));
}

// The roots of (x + b/3)**3 = cube.
inline SymEngine::vec_basic triple_center_roots(
    const SymEngine::RCP<const SymEngine::Basic> &b, const SymEngine::RCP<const SymEngine::Basic> &cube
)
{
    using namespace SymEngine;
    const auto center = expand(div(neg(b), integer(3)));
    const auto root = could_extract_minus(*cube) ? neg(cube_root(neg(cube))) : cube_root(cube);
    const auto half = div(mul(I, sqrt(integer(3))), integer(2));
    vec_basic roots{add(center, root)};
    for (const auto &turn : {add(div(minus_one, integer(2)), half), sub(div(minus_one, integer(2)), half)}) {
        const auto turned = mul(root, turn);
        roots.push_back(add(center, is_a_Number(*root) ? expand(turned) : turned));
    }
    return roots;
}

} // namespace mathsdk

#endif
