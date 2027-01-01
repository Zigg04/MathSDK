#include "steps.h"

#include <algorithm>
#include <cstdlib>
#include <exception>
#include <functional>
#include <stdexcept>
#include <tuple>
#include <utility>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/ntheory.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/symengine_exception.h>

namespace mathsdk
{
namespace
{

using SymEngine::DenseMatrix;
using Number = SymEngine::RCP<const SymEngine::Number>;

// A polynomial with rational coefficients, indexed by power and without zeros at
// the end.
using Poly = std::vector<Number>;

Number whole(long value) { return SymEngine::integer(value); }

Number number_of(const Expr &value)
{
    if (!SymEngine::is_a<SymEngine::Integer>(*value) && !SymEngine::is_a<SymEngine::Rational>(*value)) {
        throw SymEngine::NotImplementedError("only rational entries are supported");
    }
    return SymEngine::rcp_static_cast<const SymEngine::Number>(value);
}

void trim(Poly &p)
{
    while (!p.empty() && p.back()->is_zero()) {
        p.pop_back();
    }
}

Poly plus(const Poly &a, const Poly &b, const Number &factor)
{
    Poly out = a;
    out.resize(std::max(a.size(), b.size()), whole(0));
    for (std::size_t i = 0; i < b.size(); ++i) {
        out[i] = addnum(out[i], mulnum(b[i], factor));
    }
    trim(out);
    return out;
}

Poly times(const Poly &a, const Poly &b)
{
    if (a.empty() || b.empty()) {
        return {};
    }
    Poly out(a.size() + b.size() - 1, whole(0));
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (std::size_t j = 0; j < b.size(); ++j) {
            out[i + j] = addnum(out[i + j], mulnum(a[i], b[j]));
        }
    }
    trim(out);
    return out;
}

std::pair<Poly, Poly> divided(Poly a, const Poly &b)
{
    Poly quotient;
    while (a.size() >= b.size()) {
        const auto shift = a.size() - b.size();
        const auto factor = divnum(a.back(), b.back());
        quotient.resize(std::max(quotient.size(), shift + 1), whole(0));
        quotient[shift] = factor;
        for (std::size_t i = 0; i < b.size(); ++i) {
            a[shift + i] = subnum(a[shift + i], mulnum(b[i], factor));
        }
        trim(a);
    }
    return {quotient, a};
}

Poly monic(const Poly &p)
{
    return p.empty() ? p : times(p, {divnum(whole(1), p.back())});
}

Poly common_divisor(Poly a, Poly b)
{
    while (!b.empty()) {
        a = divided(a, b).second;
        std::swap(a, b);
    }
    return monic(a);
}

Poly slope_of(const Poly &p)
{
    Poly out;
    for (std::size_t i = 1; i < p.size(); ++i) {
        out.push_back(mulnum(p[i], whole(static_cast<long>(i))));
    }
    return out;
}

Expr expression_of(const Poly &p, const Var &t)
{
    return polynomial_from(SymEngine::vec_basic(p.begin(), p.end()), t);
}

Poly poly_of(const Expr &expr, const Var &t)
{
    Poly out;
    for (const auto &coefficient : coefficients_of(expr, t)) {
        out.push_back(number_of(coefficient));
    }
    return out;
}

// The numbers a + b*t + ..., where t is a root of `modulus`. They are a field when
// the modulus cannot be factored; when it can, the first number without an inverse
// tells a factor.
struct Field
{
    struct Split
    {
        Poly factor;
    };

    Poly modulus;

    Poly product(const Poly &a, const Poly &b) const { return divided(times(a, b), modulus).second; }

    Poly inverse(const Poly &a) const
    {
        Poly r0 = modulus;
        Poly r1 = a;
        Poly s0;
        Poly s1{whole(1)};
        while (!r1.empty()) {
            const auto [quotient, rest] = divided(r0, r1);
            auto s2 = plus(s0, times(quotient, s1), whole(-1));
            r0 = std::exchange(r1, rest);
            s0 = std::exchange(s1, s2);
        }
        if (r0.size() > 1) {
            throw Split{monic(r0)};
        }
        return divided(times(s0, {divnum(whole(1), r0[0])}), modulus).second;
    }
};

const Poly the_root{whole(0), whole(1)};
const Field rationals{the_root};

using Rows = std::vector<std::vector<Poly>>;

bool is_number(const Poly &value, long number)
{
    return number == 0 ? value.empty() : value.size() == 1 && eq(*value[0], *whole(number));
}

Rows rows_of(const DenseMatrix &matrix)
{
    if (matrix.nrows() > 10) {
        throw std::runtime_error("the steps are only written up to 10 rows");
    }
    Rows rows(matrix.nrows());
    for (unsigned i = 0; i < matrix.nrows(); ++i) {
        for (unsigned j = 0; j < matrix.ncols(); ++j) {
            Poly entry{number_of(matrix.get(i, j))};
            trim(entry);
            rows[i].push_back(entry);
        }
    }
    return rows;
}

using Value = std::function<Expr(const Poly &)>;

Expr rational_value(const Poly &value) { return value.empty() ? Expr(SymEngine::zero) : Expr(value[0]); }

std::string text_of(const Rows &rows, const Value &value)
{
    DenseMatrix matrix(static_cast<unsigned>(rows.size()), static_cast<unsigned>(rows[0].size()));
    for (unsigned i = 0; i < matrix.nrows(); ++i) {
        for (unsigned j = 0; j < matrix.ncols(); ++j) {
            matrix.set(i, j, value(rows[i][j]));
        }
    }
    return matrix_str(matrix);
}

// Row operations on a matrix, each one a step. Only the first `columns` have
// pivots; the rest are the right side of a system or the identity.
struct Reduction
{
    Rows rows;
    std::size_t columns;
    const Field &field;
    Value value;
    StepTrace *trace;
    std::vector<std::size_t> pivots;
    bool changes_sign = false;

    std::string text() const { return text_of(rows, value); }

    void done(const char *rule, const std::string &before, std::size_t row, std::optional<std::size_t> with, const Poly &factor) const
    {
        if (trace == nullptr) {
            return;
        }
        trace->add(rule, before, text(), true);
        boost::json::object data;
        data["row"] = row + 1;
        if (with) {
            data["with"] = *with + 1;
        }
        if (!factor.empty()) {
            data["factor"] = str(value(factor));
        }
        if (columns < rows[0].size()) {
            data["columns"] = columns;
        }
        trace->set_data(trace->size() - 1, std::move(data));
    }

    std::string shown() const { return trace == nullptr ? "" : text(); }

    void swap(std::size_t row, std::size_t with)
    {
        const auto before = shown();
        std::swap(rows[row], rows[with]);
        changes_sign = !changes_sign;
        done("swap_rows", before, row, with, {});
    }

    void scale(std::size_t row, const Poly &factor)
    {
        const auto before = shown();
        for (auto &entry : rows[row]) {
            entry = field.product(entry, factor);
        }
        done("scale_row", before, row, std::nullopt, factor);
    }

    void add(std::size_t row, std::size_t with, const Poly &factor)
    {
        const auto before = shown();
        for (std::size_t j = 0; j < rows[row].size(); ++j) {
            rows[row][j] = plus(rows[row][j], field.product(rows[with][j], factor), whole(1));
        }
        done("add_row_multiple", before, row, with, factor);
    }

    // 1 takes no work, -1 a change of sign, and a divisor of its row no fractions.
    int cost(std::size_t row, std::size_t column) const
    {
        const auto &pivot = rows[row][column];
        if (is_number(pivot, 1)) {
            return 0;
        }
        if (is_number(pivot, -1)) {
            return 1;
        }
        const auto inverse = field.inverse(pivot);
        const bool is_clean = std::all_of(rows[row].begin(), rows[row].end(), [&](const Poly &entry) {
            const auto scaled = field.product(entry, inverse);
            return std::all_of(scaled.begin(), scaled.end(), [](const Number &part) {
                return SymEngine::is_a<SymEngine::Integer>(*part);
            });
        });
        return is_clean ? 2 : 3;
    }

    void down(bool with_ones)
    {
        for (std::size_t column = 0; column < columns && pivots.size() < rows.size(); ++column) {
            const auto row = pivots.size();
            std::optional<std::size_t> best;
            for (auto i = row; i < rows.size(); ++i) {
                if (!rows[i][column].empty() && (!best || cost(i, column) < cost(*best, column))) {
                    best = i;
                }
            }
            if (!best) {
                continue;
            }
            if (*best != row) {
                swap(row, *best);
            }
            const auto inverse = field.inverse(rows[row][column]);
            if (with_ones && !is_number(inverse, 1)) {
                scale(row, inverse);
            }
            for (auto i = row + 1; i < rows.size(); ++i) {
                if (!rows[i][column].empty()) {
                    const auto factor = with_ones ? rows[i][column] : field.product(rows[i][column], inverse);
                    add(i, row, times(factor, {whole(-1)}));
                }
            }
            pivots.push_back(column);
        }
    }

    void up()
    {
        for (auto row = pivots.size(); row-- > 1;) {
            for (auto i = row; i-- > 0;) {
                if (!rows[i][pivots[row]].empty()) {
                    add(i, row, times(rows[i][pivots[row]], {whole(-1)}));
                }
            }
        }
    }

    // The ones with a free column equal to 1 and the other ones to 0, for a reduced
    // matrix without a right side.
    std::vector<std::vector<Poly>> kernel() const
    {
        std::vector<std::vector<Poly>> vectors;
        for (std::size_t column = 0; column < columns; ++column) {
            if (std::find(pivots.begin(), pivots.end(), column) != pivots.end()) {
                continue;
            }
            std::vector<Poly> vector(columns);
            vector[column] = {whole(1)};
            for (std::size_t row = 0; row < pivots.size(); ++row) {
                vector[pivots[row]] = times(rows[row][column], {whole(-1)});
            }
            vectors.push_back(vector);
        }
        return vectors;
    }
};

// det(t*I - a), by Faddeev and LeVerrier.
Poly characteristic_polynomial(const Rows &a)
{
    const auto n = a.size();
    std::vector<std::vector<Number>> m(n, std::vector<Number>(n, whole(0)));
    Poly out(n + 1, whole(0));
    out[n] = whole(1);
    const auto entry = [&](std::size_t i, std::size_t j) { return a[i][j].empty() ? whole(0) : a[i][j][0]; };
    for (std::size_t k = 1; k <= n; ++k) {
        for (std::size_t i = 0; i < n; ++i) {
            m[i][i] = addnum(m[i][i], out[n - k + 1]);
        }
        std::vector<std::vector<Number>> next(n, std::vector<Number>(n, whole(0)));
        Number sum = whole(0);
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                for (std::size_t l = 0; l < n; ++l) {
                    next[i][j] = addnum(next[i][j], mulnum(entry(i, l), m[l][j]));
                }
            }
            sum = addnum(sum, next[i][i]);
        }
        m = next;
        out[n - k] = divnum(mulnum(sum, whole(-1)), whole(static_cast<long>(k)));
    }
    return out;
}

// Each factor once, without its repetitions.
std::vector<Poly> factors_of(Poly p, const Var &t)
{
    p = monic(divided(p, common_divisor(p, slope_of(p))).first);
    std::vector<Poly> out;
    while (p.size() > 2) {
        const auto expr = expression_of(p, t);
        const auto coefficients = coefficients_of(expr, t);
        const auto root = rational_root(expr, t, coefficients);
        Poly factor;
        if (!root.is_null()) {
            factor = {mulnum(number_of(root), whole(-1)), whole(1)};
        } else if (p.size() > 3) {
            auto other = binomial_factor(expr, t);
            if (other.is_null()) {
                other = quadratic_factor(expr, t);
            }
            if (!other.is_null()) {
                factor = monic(poly_of(SymEngine::expand(other), t));
            }
        }
        if (factor.empty() || factor.size() == p.size()) {
            break;
        }
        const auto [quotient, rest] = divided(p, factor);
        if (!rest.empty()) {
            throw std::runtime_error("a factor of the characteristic polynomial does not divide it");
        }
        out.push_back(factor);
        p = quotient;
    }
    if (p.size() > 1) {
        out.push_back(p);
    }
    return out;
}

// A root of a factor: p + q*unit for the ones of a quadratic, and digits for the
// ones without a short exact form.
struct Root
{
    Number offset = whole(0);
    Number step = whole(0);
    Expr unit = SymEngine::one;
    Expr digits;
    Expr imaginary;
    bool holds_i = false;

    bool is_rounded() const { return !digits.is_null(); }

    // a + b*t as its rational part and the one that multiplies `unit`.
    std::pair<Number, Number> parts(const Poly &value) const
    {
        const auto a = value.empty() ? whole(0) : value[0];
        const auto b = value.size() < 2 ? whole(0) : value[1];
        return {addnum(a, mulnum(b, offset)), mulnum(b, step)};
    }

    Expr exact(const Poly &value) const
    {
        const auto [a, b] = parts(value);
        return SymEngine::add(a, SymEngine::mul(b, unit));
    }

    std::pair<Expr, Expr> rounded(const Poly &value) const
    {
        Number real = whole(0);
        Number other = whole(0);
        const auto x = number_of(digits);
        const auto y = imaginary.is_null() ? whole(0) : number_of(imaginary);
        for (auto i = value.size(); i-- > 0;) {
            const auto next = addnum(subnum(mulnum(real, x), mulnum(other, y)), value[i]);
            other = addnum(mulnum(real, y), mulnum(other, x));
            real = next;
        }
        // Only the digits that are missing.
        const auto clean = [](const Number &number) {
            return std::abs(rough_value(number).value_or(0)) < 1e-90 ? Expr(SymEngine::zero) : Expr(number);
        };
        return {clean(real), clean(other)};
    }

    std::string text(const Poly &value) const
    {
        if (!is_rounded()) {
            return str(exact(value));
        }
        const auto [real, other] = rounded(value);
        const auto shown = [](const Expr &number) {
            return SymEngine::is_a<SymEngine::Integer>(*number) ? str(number) : str(printed_value({number, true}));
        };
        if (eq(*other, *SymEngine::zero)) {
            return shown(real);
        }
        const auto i = shown(other) + "*I";
        if (eq(*real, *SymEngine::zero)) {
            return i;
        }
        return shown(real) + (i[0] == '-' ? " - " + i.substr(1) : " + " + i);
    }

    bool is_real() const { return is_rounded() ? imaginary.is_null() : !holds_i; }

    double position() const
    {
        return rough_value(is_rounded() ? digits : is_real() ? exact({whole(0), whole(1)}) : Expr(offset)).value_or(0);
    }
};

// To 160 digits after the point.
Number precise_square_root(const Number &value)
{
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(value, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    const auto scale = SymEngine::integer(10)->powint(*SymEngine::integer(160));
    const auto whole_part = SymEngine::quotient(
        SymEngine::down_cast<const SymEngine::Integer &>(*mulnum(number_of(numerator), mulnum(scale, scale))),
        SymEngine::down_cast<const SymEngine::Integer &>(*denominator)
    );
    SymEngine::RCP<const SymEngine::Integer> root;
    SymEngine::i_nth_root(SymEngine::outArg(root), *whole_part, 2);
    return divnum(root, scale);
}

std::vector<Root> roots_of(const Poly &factor, const Var &t)
{
    const auto minus = [](const Number &value) { return mulnum(value, whole(-1)); };
    std::vector<Root> roots;
    if (factor.size() == 2) {
        Root root;
        root.offset = minus(factor[0]);
        return {root};
    }
    if (factor.size() == 3) {
        Root root;
        root.offset = divnum(minus(factor[1]), whole(2));
        const auto square = subnum(mulnum(root.offset, root.offset), factor[0]);
        root.holds_i = square->is_negative();
        const auto length = SymEngine::sqrt(root.holds_i ? Expr(minus(square)) : Expr(square));
        if (SymEngine::is_a_Number(*length)) {
            root.step = number_of(length);
        } else if (SymEngine::is_a<SymEngine::Mul>(*length)) {
            root.step = SymEngine::down_cast<const SymEngine::Mul &>(*length).get_coef();
            root.unit = SymEngine::div(length, root.step);
        } else {
            root.step = whole(1);
            root.unit = length;
        }
        if (root.holds_i) {
            root.unit = SymEngine::mul(root.unit, SymEngine::I);
        }
        auto other = root;
        other.step = minus(root.step);
        return {root, other};
    }

    for (const auto &coefficient : factor) {
        if (str(coefficient).size() > 20) {
            throw SymEngine::NotImplementedError("the eigenvalues have no short exact form and the numbers are too long");
        }
    }
    auto rest = factor;
    for (const auto &each : precise_roots(expression_of(factor, t), t)) {
        Root root;
        root.digits = each;
        roots.push_back(root);
        rest = divided(rest, {minus(number_of(each)), whole(1)}).first;
    }
    if (rest.size() == 3) {
        Root root;
        root.digits = divnum(minus(rest[1]), whole(2));
        const auto center = number_of(root.digits);
        root.imaginary = precise_square_root(subnum(rest[0], mulnum(center, center)));
        auto other = root;
        other.imaginary = minus(number_of(root.imaginary));
        roots.push_back(root);
        roots.push_back(other);
    } else if (rest.size() != 1) {
        throw SymEngine::NotImplementedError("the eigenvalues have no short exact form");
    }
    return roots;
}

// 2, 4 for 1/3, 2/3: without fractions or common factors, and the first number
// positive. The numbers of a rounded root stay as they are.
std::vector<std::string> shown_vector(const std::vector<Poly> &vector, const Root &root)
{
    std::vector<std::string> out;
    if (root.is_rounded()) {
        for (const auto &entry : vector) {
            out.push_back(root.text(entry));
        }
        return out;
    }
    std::vector<std::pair<Number, Number>> entries;
    SymEngine::RCP<const SymEngine::Integer> divisor = SymEngine::zero;
    SymEngine::RCP<const SymEngine::Integer> multiple = SymEngine::one;
    Number first = whole(0);
    for (const auto &entry : vector) {
        entries.push_back(root.parts(entry));
        for (const auto &part : {entries.back().first, entries.back().second}) {
            Expr numerator;
            Expr denominator;
            SymEngine::as_numer_denom(part, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
            divisor = SymEngine::gcd(*divisor, SymEngine::down_cast<const SymEngine::Integer &>(*numerator));
            multiple = SymEngine::lcm(*multiple, SymEngine::down_cast<const SymEngine::Integer &>(*denominator));
            if (first->is_zero()) {
                first = part;
            }
        }
    }
    auto factor = divnum(multiple, divisor);
    if (first->is_negative()) {
        factor = mulnum(factor, whole(-1));
    }
    for (const auto &[a, b] : entries) {
        out.push_back(str(SymEngine::add(mulnum(a, factor), SymEngine::mul(mulnum(b, factor), root.unit))));
    }
    return out;
}

Rows without_identity(Rows rows, const Field &field)
{
    for (std::size_t i = 0; i < rows.size(); ++i) {
        rows[i][i] = divided(plus(rows[i][i], {whole(0), whole(1)}, whole(-1)), field.modulus).second;
    }
    return rows;
}

struct Eigenvalue
{
    Root root;
    Poly factor;
    int multiplicity;
    std::vector<std::vector<Poly>> vectors;
};

// For every root of the factor at once, or for the ones of its factors when it has.
void solve_factor(const Rows &a, const Poly &polynomial, const Poly &factor, const Var &t, std::vector<Eigenvalue> &out)
{
    const Field field{factor};
    std::vector<std::vector<Poly>> vectors;
    try {
        Reduction reduction{without_identity(a, field), a.size(), field, rational_value, nullptr, {}};
        reduction.down(true);
        reduction.up();
        vectors = reduction.kernel();
        for (const auto &vector : vectors) {
            for (const auto &entry : vector) {
                if (!entry.empty()) {
                    field.inverse(entry);
                }
            }
        }
    } catch (const Field::Split &split) {
        solve_factor(a, polynomial, split.factor, t, out);
        solve_factor(a, polynomial, divided(factor, split.factor).first, t, out);
        return;
    }
    int multiplicity = 0;
    for (auto [quotient, rest] = divided(polynomial, factor); rest.empty(); std::tie(quotient, rest) = divided(quotient, factor)) {
        ++multiplicity;
    }
    for (const auto &vector : vectors) {
        for (std::size_t i = 0; i < a.size(); ++i) {
            Poly image;
            for (std::size_t j = 0; j < a.size(); ++j) {
                image = plus(image, times(a[i][j], vector[j]), whole(1));
            }
            if (!plus(image, field.product(vector[i], the_root), whole(-1)).empty()) {
                throw std::runtime_error("an eigenvector does not meet its equation");
            }
        }
    }
    if (vectors.empty() || static_cast<int>(vectors.size()) > multiplicity) {
        throw std::runtime_error("an eigenvalue has a wrong number of eigenvectors");
    }
    for (const auto &root : roots_of(factor, t)) {
        out.push_back({root, factor, multiplicity, vectors});
    }
}

std::string columns_str(const std::vector<std::vector<Poly>> &vectors, const Root &root)
{
    std::string out;
    for (const auto &vector : vectors) {
        std::string column;
        for (const auto &entry : shown_vector(vector, root)) {
            column += (column.empty() ? "[" : ", [") + entry + "]";
        }
        out += (out.empty() ? "" : ", ") + ("Matrix([" + column + "])");
    }
    return out;
}

void trace_eigen(const DenseMatrix &a, const Poly &polynomial, const std::vector<Eigenvalue> &values, const Var &t, StepTrace &trace)
{
    const auto n = a.nrows();
    auto shifted = a;
    for (unsigned i = 0; i < n; ++i) {
        shifted.set(i, i, SymEngine::sub(a.get(i, i), t));
    }
    const auto expr = SymEngine::expand(SymEngine::mul(SymEngine::integer(n % 2 == 0 ? 1 : -1), expression_of(polynomial, t)));
    const auto equation = ordered(expr, t) + " = 0";
    const auto shifted_text = matrix_str(shifted);
    trace.add("characteristic_matrix", matrix_str(a), shifted_text, true);
    if (n == 1) {
        trace.add("characteristic_equation", "det(" + shifted_text + ") = 0", equation, true);
    } else {
        if (n <= 3) {
            const auto value = trace_determinant(shifted, trace);
            trace.add("expand", str(value), ordered(expr, t));
        }
        trace.add("characteristic_equation", "det(" + shifted_text + ") = 0", equation, true);
    }

    std::string list;
    std::vector<Expr> roots;
    bool is_rounded = false;
    for (const auto &value : values) {
        list += (list.empty() ? "" : ", ") + t->get_name() + " = " + value.root.text(the_root);
        is_rounded = is_rounded || value.root.is_rounded();
        if (!value.root.is_rounded()) {
            roots.push_back(value.root.exact(the_root));
        }
    }
    const auto start = trace.size();
    if (!is_rounded) {
        try {
            trace_solve(equation, t, expr, roots, trace, false);
        } catch (const std::exception &) {
            trace.truncate(start);
        }
    }
    if (trace.size() == start) {
        trace.add("solve_polynomial", equation, list, true);
    }

    for (const auto &each : values) {
        const Field field{each.factor};
        const Value value = [&](const Poly &entry) { return each.root.exact(entry); };
        const auto name = t->get_name() + " = " + each.root.text(the_root);
        const auto vectors = columns_str(each.vectors, each.root);
        std::string before = shifted_text;
        if (!each.root.is_rounded()) {
            Reduction reduction{without_identity(rows_of(a), field), n, field, value, &trace, {}};
            trace.operation("use_eigenvalue", shifted_text, reduction.text(), name);
            reduction.down(true);
            reduction.up();
            before = reduction.text();
        }
        trace.add("read_eigenvectors", before, vectors, true);
        boost::json::object data;
        data["eigenvalue"] = each.root.text(the_root);
        trace.set_data(trace.size() - 1, std::move(data));
    }
}

void check_reduced(const Reduction &reduction, const DenseMatrix &expected)
{
    if (reduction.text() != matrix_str(expected)) {
        throw std::runtime_error("the row operations disagree with SymEngine");
    }
}

} // namespace

bool rational_entries(const DenseMatrix &matrix)
{
    const auto entries = matrix.as_vec_basic();
    return std::all_of(entries.begin(), entries.end(), [](const Expr &entry) {
        return SymEngine::is_a<SymEngine::Integer>(*entry) || SymEngine::is_a<SymEngine::Rational>(*entry);
    });
}

std::string eigenvalues(const DenseMatrix &a, StepTrace *trace)
{
    const auto n = a.nrows();
    if (n > 8) {
        throw SymEngine::NotImplementedError("eigenvalues are only found up to 8x8");
    }
    const auto t = SymEngine::symbol("t");
    const auto rows = rows_of(a);
    const auto polynomial = characteristic_polynomial(rows);
    std::vector<Eigenvalue> values;
    for (const auto &factor : factors_of(polynomial, t)) {
        solve_factor(rows, polynomial, factor, t, values);
    }
    std::stable_sort(values.begin(), values.end(), [](const Eigenvalue &one, const Eigenvalue &other) {
        return one.root.is_real() != other.root.is_real() ? one.root.is_real() : one.root.position() < other.root.position();
    });
    int total = 0;
    std::size_t independent = 0;
    boost::json::array list;
    for (const auto &each : values) {
        total += each.multiplicity;
        independent += each.vectors.size();
        boost::json::array vectors;
        for (const auto &vector : each.vectors) {
            boost::json::array entries;
            for (const auto &entry : shown_vector(vector, each.root)) {
                entries.emplace_back(entry);
            }
            vectors.push_back(std::move(entries));
        }
        boost::json::object value;
        value["value"] = each.root.text(the_root);
        value["multiplicity"] = each.multiplicity;
        value["vectors"] = std::move(vectors);
        list.push_back(std::move(value));
    }
    if (total != static_cast<int>(n)) {
        throw std::runtime_error("the eigenvalues are not as many as the rows");
    }
    if (trace != nullptr) {
        trace_eigen(a, polynomial, values, t, *trace);
    }
    boost::json::object result;
    const auto shown = SymEngine::mul(SymEngine::integer(n % 2 == 0 ? 1 : -1), expression_of(polynomial, t));
    result["polynomial"] = ordered(SymEngine::expand(shown), t);
    result["variable"] = t->get_name();
    result["eigenvalues"] = std::move(list);
    result["diagonalizable"] = independent == n;
    return boost::json::serialize(result);
}

Expr trace_determinant_by_rows(const DenseMatrix &a, StepTrace &trace)
{
    Reduction reduction{rows_of(a), a.ncols(), rationals, rational_value, &trace, {}};
    reduction.down(false);
    Number product = whole(reduction.changes_sign ? -1 : 1);
    boost::json::array diagonal;
    for (std::size_t i = 0; i < reduction.rows.size(); ++i) {
        const auto entry = rational_value(reduction.rows[i][i]);
        product = mulnum(product, number_of(entry));
        diagonal.emplace_back(str(entry));
    }
    trace.add(
        "triangular_determinant",
        std::string(reduction.changes_sign ? "-" : "") + "det(" + reduction.text() + ")",
        str(product),
        true
    );
    boost::json::object data;
    data["diagonal"] = std::move(diagonal);
    trace.set_data(trace.size() - 1, std::move(data));
    return product;
}

// With the identity next to it. A matrix without an inverse, which is null, ends
// with a row of zeros.
void trace_inverse_by_rows(const DenseMatrix &a, const DenseMatrix *inverse, StepTrace &trace)
{
    const auto n = a.nrows();
    DenseMatrix both(n, 2 * n);
    for (unsigned i = 0; i < n; ++i) {
        for (unsigned j = 0; j < n; ++j) {
            both.set(i, j, a.get(i, j));
            both.set(i, n + j, SymEngine::integer(i == j ? 1 : 0));
        }
    }
    Reduction reduction{rows_of(both), n, rationals, rational_value, &trace, {}};
    trace.add("join_identity", matrix_str(a), reduction.text(), true);
    boost::json::object data;
    data["columns"] = n;
    trace.set_data(trace.size() - 1, std::move(data));
    reduction.down(true);
    if (reduction.pivots.size() < n) {
        trace.add("singular_matrix", reduction.text(), "det(" + matrix_str(a) + ") = 0", true);
        boost::json::object row;
        row["row"] = n;
        row["columns"] = n;
        trace.set_data(trace.size() - 1, std::move(row));
        return;
    }
    reduction.up();
    DenseMatrix expected(n, 2 * n);
    for (unsigned i = 0; i < n; ++i) {
        for (unsigned j = 0; j < n; ++j) {
            expected.set(i, j, SymEngine::integer(i == j ? 1 : 0));
            expected.set(i, n + j, inverse->get(i, j));
        }
    }
    check_reduced(reduction, expected);
    trace.add("read_inverse", reduction.text(), matrix_str(*inverse), true);
    boost::json::object read;
    read["columns"] = n;
    trace.set_data(trace.size() - 1, std::move(read));
}

void trace_row_reduction(
    const std::vector<std::string> &equations,
    const DenseMatrix &augmented,
    const DenseMatrix &reduced,
    const SymEngine::vec_sym &free_variables,
    const std::string &solution,
    StepTrace &trace
)
{
    const std::size_t columns = augmented.ncols() - 1;
    Reduction reduction{rows_of(augmented), columns, rationals, rational_value, &trace, {}};
    trace.add("augmented_matrix", typed_equations(equations), reduction.text(), true);
    boost::json::object join;
    join["columns"] = columns;
    trace.set_data(trace.size() - 1, std::move(join));
    reduction.down(true);
    for (auto row = reduction.pivots.size(); row < reduction.rows.size(); ++row) {
        const auto &rest = reduction.rows[row][columns];
        if (!rest.empty()) {
            trace.add("inconsistent_row", reduction.text(), "0 = " + str(rational_value(rest)), true);
            boost::json::object data;
            data["row"] = row + 1;
            data["columns"] = columns;
            trace.set_data(trace.size() - 1, std::move(data));
            return;
        }
    }
    reduction.up();
    check_reduced(reduction, reduced);
    trace.add("read_solution", reduction.text(), solution, true);
    if (!free_variables.empty()) {
        boost::json::array names;
        for (const auto &symbol : free_variables) {
            names.push_back(boost::json::string(symbol->get_name()));
        }
        boost::json::object data;
        data["free_variables"] = std::move(names);
        trace.set_data(trace.size() - 1, std::move(data));
    }
}

} // namespace mathsdk
