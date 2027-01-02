#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include <Tiger/Complex.h>
#include <Tiger/MathOperators.h>
#include <Tiger/Matrix.h>

using namespace hmma;

namespace {

int g_checks = 0;

void fail(const std::string &msg) {
    std::cerr << "FAIL: " << msg << std::endl;
    std::exit(EXIT_FAILURE);
}

void require(bool cond, const std::string &msg) {
    ++g_checks;
    if (!cond)
        fail(msg);
}

struct Rng {
    uint64_t state;
    explicit Rng(uint64_t seed) : state(seed) {}
    uint64_t next_u64() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return state;
    }
    double next_double() {
        const int64_t v = static_cast<int64_t>((next_u64() >> 33) % 2001) - 1000;
        return static_cast<double>(v) / 250.0;
    }
    int next_int() {
        return static_cast<int>((next_u64() >> 33) % 21) - 10;
    }
};

template <class T>
Matrix<DenseMatrixBase, T> make_dense(unsigned int rows, unsigned int cols,
                                      Rng &rng, bool diag_dom = false) {
    Matrix<DenseMatrixBase, T> m(rows, cols);
    for (unsigned int c = 0; c < cols; ++c) {
        for (unsigned int r = 0; r < rows; ++r) {
            double v = rng.next_double();
            if (diag_dom && rows == cols && r == c)
                v += static_cast<double>(rows) * 1.5 + 3.0;
            m(r, c) = static_cast<T>(v);
        }
    }
    return m;
}

template <class T>
Matrix<DenseMatrixBase, T> ref_matmul(const Matrix<DenseMatrixBase, T> &a,
                                      const Matrix<DenseMatrixBase, T> &b) {
    const unsigned int m = a.rows();
    const unsigned int k = b.rows();
    const unsigned int n = b.columns();
    Matrix<DenseMatrixBase, T> c(m, n);
    for (unsigned int i = 0; i < m; ++i) {
        for (unsigned int j = 0; j < n; ++j) {
            T acc {};
            for (unsigned int kk = 0; kk < k; ++kk)
                acc += a(i, kk) * b(kk, j);
            c(i, j) = acc;
        }
    }
    return c;
}

template <class T>
void ref_lud(const Matrix<DenseMatrixBase, T> &a,
             Matrix<DenseMatrixBase, T> &L,
             Matrix<DenseMatrixBase, T> &U,
             std::vector<unsigned int> &perm) {
    const unsigned int n = a.rows();
    Matrix<DenseMatrixBase, T> work = a;
    perm.resize(n);
    for (unsigned int i = 0; i < n; ++i)
        perm[i] = i;

    for (unsigned int c = 0; c < n; ++c) {
        unsigned int p = c;
        for (unsigned int r = c + 1; r < n; ++r) {
            if (std::fabs(static_cast<double>(work(r, c))) >
                std::fabs(static_cast<double>(work(p, c))))
                p = r;
        }
        if (p != c) {
            std::swap(perm[p], perm[c]);
            for (unsigned int cc = 0; cc < n; ++cc)
                std::swap(work(p, cc), work(c, cc));
        }
        if (work(c, c) != static_cast<T>(0.0)) {
            for (unsigned int r = c + 1; r < n; ++r) {
                work(r, c) /= work(c, c);
                for (unsigned int cc = c + 1; cc < n; ++cc)
                    work(r, cc) -= work(r, c) * work(c, cc);
            }
        }
    }

    L.resize(n, n);
    U.resize(n, n);
    for (unsigned int r = 0; r < n; ++r) {
        for (unsigned int c = 0; c < n; ++c) {
            if (r > c)
                L(r, c) = work(r, c);
            else if (r == c)
                L(r, c) = static_cast<T>(1.0);
            if (r <= c)
                U(r, c) = work(r, c);
        }
    }
}

template <class T>
T ref_determinant(const Matrix<DenseMatrixBase, T> &a) {
    const unsigned int n = a.rows();
    Matrix<DenseMatrixBase, T> work = a;
    T det = static_cast<T>(1.0);
    for (unsigned int r = 0; r < n; ++r) {
        unsigned int max_row = r;
        double max_val = -1.0;
        for (unsigned int rr = r; rr < n; ++rr) {
            const double av = std::fabs(static_cast<double>(work(rr, r)));
            if (av > max_val && av != 0.0) {
                max_val = av;
                max_row = rr;
            }
        }
        if (work(max_row, r) == static_cast<T>(0.0))
            return static_cast<T>(0.0);
        if (max_row != r) {
            for (unsigned int c = 0; c < n; ++c)
                std::swap(work(r, c), work(max_row, c));
            det = -det;
        }
        const T diag = work(r, r);
        det *= diag;
        for (unsigned int rr = r + 1; rr < n; ++rr) {
            const T piv = work(rr, r) / diag;
            for (unsigned int c = r + 1; c < n; ++c)
                work(rr, c) -= piv * work(r, c);
        }
    }
    return det;
}

template <class T>
Matrix<DenseMatrixBase, T> ref_invert(const Matrix<DenseMatrixBase, T> &a) {
    const unsigned int n = a.rows();
    Matrix<DenseMatrixBase, T> work = a;
    Matrix<DenseMatrixBase, T> inv(n, n);
    inv.identity();
    for (unsigned int r = 0; r < n; ++r) {
        unsigned int max_row = r;
        double max_val = -1.0;
        for (unsigned int rr = r; rr < n; ++rr) {
            const double av = std::fabs(static_cast<double>(work(rr, r)));
            if (av > max_val && av != 0.0) {
                max_val = av;
                max_row = rr;
            }
        }
        if (work(max_row, r) == static_cast<T>(0.0))
            throw Singular();
        if (max_row != r) {
            for (unsigned int c = 0; c < n; ++c) {
                std::swap(work(r, c), work(max_row, c));
                std::swap(inv(r, c), inv(max_row, c));
            }
        }
        const T diag = work(r, r);
        for (unsigned int c = 0; c < n; ++c) {
            work(r, c) /= diag;
            inv(r, c) /= diag;
        }
        for (unsigned int rr = 0; rr < n; ++rr) {
            if (rr != r) {
                const T off = work(rr, r);
                for (unsigned int c = 0; c < n; ++c) {
                    work(rr, c) -= off * work(r, c);
                    inv(rr, c) -= off * inv(r, c);
                }
            }
        }
    }
    return inv;
}

template <class T>
double max_abs_diff(const Matrix<DenseMatrixBase, T> &a,
                    const Matrix<DenseMatrixBase, T> &b) {
    require(a.rows() == b.rows() && a.columns() == b.columns(),
            "shape mismatch in max_abs_diff");
    double worst = 0.0;
    for (unsigned int c = 0; c < a.columns(); ++c) {
        for (unsigned int r = 0; r < a.rows(); ++r) {
            const double d = std::fabs(static_cast<double>(a(r, c)) -
                                       static_cast<double>(b(r, c)));
            if (std::isnan(d) || std::isinf(d))
                return 1e300;
            if (d > worst)
                worst = d;
        }
    }
    return worst;
}

template <class T>
void test_matmul_float_type(const std::string &label, double tol) {
    Rng rng(1001);
    const unsigned int shapes[][3] = {
        {1, 1, 1},
        {1, 4, 1},
        {4, 1, 4},
        {3, 2, 3},
        {2, 3, 5},
        {5, 7, 6},
        {8, 8, 8},
        {17, 13, 19},
        {63, 65, 67},
        {64, 64, 64},
        {129, 127, 131}
    };

    for (const auto &sh : shapes) {
        const unsigned int m = sh[0], k = sh[1], n = sh[2];
        const auto a = make_dense<T>(m, k, rng);
        const auto b = make_dense<T>(k, n, rng);
        const auto expected = ref_matmul(a, b);

        // operator*
        const Matrix<DenseMatrixBase, T> got = a * b;
        require(max_abs_diff(got, expected) <= tol,
                label + " matmul mismatch for " + std::to_string(m) + "x" +
                std::to_string(k) + "x" + std::to_string(n));

        // operator*=
        Matrix<DenseMatrixBase, T> got_inplace = a;
        got_inplace *= b;
        require(max_abs_diff(got_inplace, expected) <= tol,
                label + " matmul*= mismatch for " + std::to_string(m) + "x" +
                std::to_string(k) + "x" + std::to_string(n));
    }

    // Identity multiply
    {
        const unsigned int n = 19;
        const auto a = make_dense<T>(n, n, rng);
        Matrix<DenseMatrixBase, T> eye(n, n);
        eye.identity();
        const Matrix<DenseMatrixBase, T> r1 = a * eye;
        const Matrix<DenseMatrixBase, T> r2 = eye * a;
        require(max_abs_diff(r1, a) <= tol, label + " A * I != A");
        require(max_abs_diff(r2, a) <= tol, label + " I * A != A");
    }

    // Aliasing: A = A * B, B = A * B, A = A * A, A *= A
    {
        const unsigned int n = 15;
        const auto a0 = make_dense<T>(n, n, rng);
        const auto b0 = make_dense<T>(n, n, rng);
        const auto ab = ref_matmul(a0, b0);
        const auto aa = ref_matmul(a0, a0);

        Matrix<DenseMatrixBase, T> a1 = a0;
        a1 = a1 * b0;
        require(max_abs_diff(a1, ab) <= tol, label + " A = A * B alias mismatch");

        Matrix<DenseMatrixBase, T> b1 = b0;
        b1 = a0 * b1;
        require(max_abs_diff(b1, ab) <= tol, label + " B = A * B alias mismatch");

        Matrix<DenseMatrixBase, T> a2 = a0;
        a2 = a2 * a2;
        require(max_abs_diff(a2, aa) <= tol, label + " A = A * A alias mismatch");

        Matrix<DenseMatrixBase, T> a3 = a0;
        a3 *= a3;
        require(max_abs_diff(a3, aa) <= tol, label + " A *= A alias mismatch");
    }

    // Zero-dimension edge cases
    {
        Matrix<DenseMatrixBase, T> z1(3, 0);
        Matrix<DenseMatrixBase, T> z2(0, 4);
        Matrix<DenseMatrixBase, T> res = z1 * z2;
        require(res.rows() == 3 && res.columns() == 4, label + " 3x0 * 0x4 shape");
        for (unsigned int r = 0; r < 3; ++r)
            for (unsigned int c = 0; c < 4; ++c)
                require(res(r, c) == static_cast<T>(0.0), label + " 3x0 * 0x4 zero");

        Matrix<DenseMatrixBase, T> z3(0, 5);
        Matrix<DenseMatrixBase, T> z4(5, 0);
        Matrix<DenseMatrixBase, T> res2 = z3 * z4;
        require(res2.rows() == 0 && res2.columns() == 0, label + " 0x5 * 5x0 shape");
    }
}

void test_matmul_int_and_complex() {
    Rng rng(2025);

    // int matrices (exact equality)
    {
        const unsigned int m = 67, k = 65, n = 63;
        Matrix<DenseMatrixBase, int> a(m, k), b(k, n);
        for (unsigned int c = 0; c < k; ++c)
            for (unsigned int r = 0; r < m; ++r)
                a(r, c) = rng.next_int();
        for (unsigned int c = 0; c < n; ++c)
            for (unsigned int r = 0; r < k; ++r)
                b(r, c) = rng.next_int();

        const auto expected = ref_matmul(a, b);
        const Matrix<DenseMatrixBase, int> got = a * b;
        require(got == expected, "int matmul exact mismatch");

        Matrix<DenseMatrixBase, int> got_ip = a;
        got_ip *= b;
        require(got_ip == expected, "int matmul*= exact mismatch");
    }

    // Complex<double> matrices
    {
        const unsigned int shapes[][3] = {
            {5, 7, 6},
            {67, 65, 63}
        };
        for (const auto &sh : shapes) {
            const unsigned int m = sh[0], k = sh[1], n = sh[2];
            Matrix<DenseMatrixBase, Complex<double>> a(m, k), b(k, n);
            for (unsigned int c = 0; c < k; ++c)
                for (unsigned int r = 0; r < m; ++r)
                    a(r, c) = Complex<double>(rng.next_double(), rng.next_double());
            for (unsigned int c = 0; c < n; ++c)
                for (unsigned int r = 0; r < k; ++r)
                    b(r, c) = Complex<double>(rng.next_double(), rng.next_double());

            const auto expected = ref_matmul(a, b);
            const Matrix<DenseMatrixBase, Complex<double>> got = a * b;
            Matrix<DenseMatrixBase, Complex<double>> got_ip = a;
            got_ip *= b;

            for (unsigned int c = 0; c < n; ++c) {
                for (unsigned int r = 0; r < m; ++r) {
                    const double dr1 = std::fabs(got(r, c).real() - expected(r, c).real());
                    const double di1 = std::fabs(got(r, c).imaginary() - expected(r, c).imaginary());
                    const double dr2 = std::fabs(got_ip(r, c).real() - expected(r, c).real());
                    const double di2 = std::fabs(got_ip(r, c).imaginary() - expected(r, c).imaginary());
                    require(dr1 <= 1e-10 && di1 <= 1e-10, "Complex matmul mismatch");
                    require(dr2 <= 1e-10 && di2 <= 1e-10, "Complex matmul*= mismatch");
                }
            }
        }
    }

    // SymmMatrixBase fallback
    {
        SDMatrix s1(6, 6), s2(6, 6);
        DDMatrix d1(6, 6), d2(6, 6);
        for (unsigned int r = 0; r < 6; ++r) {
            for (unsigned int c = r; c < 6; ++c) {
                const double v1 = rng.next_double();
                const double v2 = rng.next_double();
                s1(r, c) = v1;
                d1(r, c) = d1(c, r) = v1;
                s2(r, c) = v2;
                d2(r, c) = d2(c, r) = v2;
            }
        }
        const DDMatrix expected = ref_matmul(d1, d2);
        const SDMatrix s_res = s1 * s2;
        for (unsigned int r = 0; r < 6; ++r)
            for (unsigned int c = r; c < 6; ++c)
                require(std::fabs(s_res(r, c) - expected(r, c)) <= 1e-11,
                        "SymmMatrixBase matmul mismatch");
    }
}

template <class T>
void test_lud_type(const std::string &label, double tol) {
    Rng rng(3003);
    const unsigned int sizes[] = {1, 2, 3, 4, 5, 7, 16, 64, 67};

    for (unsigned int n : sizes) {
        // General non-diagonally-dominant matrix (triggers heavy pivoting)
        const auto a = make_dense<T>(n, n, rng, false);
        Matrix<DenseMatrixBase, T> L, U, refL, refU;
        std::vector<unsigned int> perm;
        a.lud(L, U);
        ref_lud(a, refL, refU, perm);

        require(max_abs_diff(L, refL) <= tol, label + " lud L mismatch n=" + std::to_string(n));
        require(max_abs_diff(U, refU) <= tol, label + " lud U mismatch n=" + std::to_string(n));

        // Verify structural triangularity and L * U == P * A
        for (unsigned int c = 0; c < n; ++c) {
            require(std::fabs(static_cast<double>(L(c, c)) - 1.0) <= tol,
                    label + " L diagonal != 1");
            for (unsigned int r = 0; r < c; ++r)
                require(L(r, c) == static_cast<T>(0.0), label + " L not lower triangular");
            for (unsigned int r = c + 1; r < n; ++r)
                require(U(r, c) == static_cast<T>(0.0), label + " U not upper triangular");
        }

        const Matrix<DenseMatrixBase, T> lu = L * U;
        Matrix<DenseMatrixBase, T> pa(n, n);
        for (unsigned int r = 0; r < n; ++r)
            for (unsigned int c = 0; c < n; ++c)
                pa(r, c) = a(perm[r], c);
        require(max_abs_diff(lu, pa) <= tol * static_cast<double>(n),
                label + " L*U != P*A n=" + std::to_string(n));
    }

    // Identity matrix
    {
        Matrix<DenseMatrixBase, T> eye(9, 9);
        eye.identity();
        Matrix<DenseMatrixBase, T> L, U;
        eye.lud(L, U);
        require(max_abs_diff(L, eye) <= tol && max_abs_diff(U, eye) <= tol,
                label + " lud(I) != (I, I)");
    }

    // Zero-diagonal matrix forcing immediate row swaps
    {
        const unsigned int n = 7;
        Matrix<DenseMatrixBase, T> anti(n, n);
        for (unsigned int i = 0; i < n; ++i)
            anti(i, n - 1 - i) = static_cast<T>(i + 1);
        Matrix<DenseMatrixBase, T> L, U, refL, refU;
        std::vector<unsigned int> perm;
        anti.lud(L, U);
        ref_lud(anti, refL, refU, perm);
        require(max_abs_diff(L, refL) <= tol && max_abs_diff(U, refU) <= tol,
                label + " lud anti-diagonal pivoting mismatch");
    }

    // Singular matrix (duplicate rows and zero columns)
    {
        Matrix<DenseMatrixBase, T> sing(8, 8);
        for (unsigned int r = 0; r < 8; ++r)
            for (unsigned int c = 0; c < 4; ++c)
                sing(r, c) = static_cast<T>((r % 3) * 4 + c + 1);
        Matrix<DenseMatrixBase, T> L, U, refL, refU;
        std::vector<unsigned int> perm;
        sing.lud(L, U);
        ref_lud(sing, refL, refU, perm);
        require(max_abs_diff(L, refL) <= tol && max_abs_diff(U, refU) <= tol,
                label + " lud singular mismatch");
    }

    // Non-square throws NotSquare
    {
        Matrix<DenseMatrixBase, T> rect(3, 5);
        Matrix<DenseMatrixBase, T> L, U;
        bool threw = false;
        try {
            rect.lud(L, U);
        } catch (const NotSquare &) {
            threw = true;
        }
        require(threw, label + " lud non-square did not throw NotSquare");
    }
}

template <class T>
void test_invert_det_rref_type(const std::string &label, double tol) {
    Rng rng(4004);
    const unsigned int sizes[] = {1, 2, 3, 4, 5, 17, 64, 67};

    for (unsigned int n : sizes) {
        // Diagonally dominant (well conditioned)
        const auto a = make_dense<T>(n, n, rng, true);
        Matrix<DenseMatrixBase, T> eye(n, n);
        eye.identity();

        // invert / inverse
        Matrix<DenseMatrixBase, T> inv;
        a.inverse(inv);
        const auto ref_inv = ref_invert(a);
        require(max_abs_diff(inv, ref_inv) <= tol,
                label + " inverse vs ref mismatch n=" + std::to_string(n));

        const Matrix<DenseMatrixBase, T> prod_r = a * inv;
        const Matrix<DenseMatrixBase, T> prod_l = inv * a;
        require(max_abs_diff(prod_r, eye) <= tol * static_cast<double>(n),
                label + " A * A^-1 != I n=" + std::to_string(n));
        require(max_abs_diff(prod_l, eye) <= tol * static_cast<double>(n),
                label + " A^-1 * A != I n=" + std::to_string(n));

        // determinant (smaller sizes avoid overflow)
        if (n <= 17) {
            const T d_got = a.determinant();
            const T d_ref = ref_determinant(a);
            const double scale = std::max(1.0, std::fabs(static_cast<double>(d_ref)));
            require(std::fabs(static_cast<double>(d_got) -
                              static_cast<double>(d_ref)) / scale <= tol,
                    label + " determinant mismatch n=" + std::to_string(n));
        }

        // solve_se (exercises rref)
        const auto rhs = make_dense<T>(n, 3, rng, false);
        const auto x = a.solve_se(rhs);
        const Matrix<DenseMatrixBase, T> ax = a * x;
        require(max_abs_diff(ax, rhs) <= tol * static_cast<double>(n),
                label + " A * solve_se(rhs) != rhs n=" + std::to_string(n));
    }

    // Zero-diagonal pivoting-heavy matrix (anti-diagonal + off-diagonal perturbation)
    {
        const unsigned int n = 9;
        Matrix<DenseMatrixBase, T> pmat(n, n);
        for (unsigned int i = 0; i < n; ++i) {
            pmat(i, n - 1 - i) = static_cast<T>(3.0 + static_cast<double>(i));
            pmat(i, (i + 2) % n) += static_cast<T>(0.25);
        }
        Matrix<DenseMatrixBase, T> eye(n, n);
        eye.identity();

        const Matrix<DenseMatrixBase, T> inv = !pmat;
        const auto ref_inv = ref_invert(pmat);
        require(max_abs_diff(inv, ref_inv) <= tol, label + " pivoting invert vs ref");
        const Matrix<DenseMatrixBase, T> prod = pmat * inv;
        require(max_abs_diff(prod, eye) <= tol * 10.0, label + " pivoting A * A^-1 != I");

        const T d_got = pmat.determinant();
        const T d_ref = ref_determinant(pmat);
        const double scale = std::max(1.0, std::fabs(static_cast<double>(d_ref)));
        require(std::fabs(static_cast<double>(d_got) -
                          static_cast<double>(d_ref)) / scale <= tol,
                label + " pivoting determinant mismatch");
    }

    // Identity invert & det
    {
        Matrix<DenseMatrixBase, T> eye(11, 11);
        eye.identity();
        Matrix<DenseMatrixBase, T> inv;
        eye.inverse(inv);
        require(max_abs_diff(inv, eye) <= tol, label + " I^-1 != I");
        require(std::fabs(static_cast<double>(eye.determinant()) - 1.0) <= tol,
                label + " det(I) != 1");
    }

    // Singular matrix: det == 0 and invert throws Singular
    {
        Matrix<DenseMatrixBase, T> sing(6, 6);
        for (unsigned int r = 0; r < 6; ++r)
            for (unsigned int c = 0; c < 6; ++c)
                sing(r, c) = static_cast<T>((r % 2 + 1) * (c + 1));
        require(sing.determinant() == static_cast<T>(0.0), label + " singular det != 0");
        require(sing.is_singular(), label + " singular is_singular() false");

        bool threw = false;
        try {
            Matrix<DenseMatrixBase, T> tmp = sing;
            tmp.invert();
        } catch (const Singular &) {
            threw = true;
        }
        require(threw, label + " singular invert did not throw Singular");
    }

    // Non-square throws NotSquare
    {
        Matrix<DenseMatrixBase, T> rect(4, 6);
        bool threw_inv = false, threw_det = false;
        try {
            Matrix<DenseMatrixBase, T> tmp = rect;
            tmp.invert();
        } catch (const NotSquare &) {
            threw_inv = true;
        }
        try {
            (void)rect.determinant();
        } catch (const NotSquare &) {
            threw_det = true;
        }
        require(threw_inv, label + " non-square invert did not throw NotSquare");
        require(threw_det, label + " non-square det did not throw NotSquare");
    }

    // Rectangular RREF and rank (exact powers-of-two pivots, plus general ref parity)
    {
        Matrix<DenseMatrixBase, T> rect(6, 9);
        for (unsigned int c = 0; c < 9; ++c) {
            rect(0, c) = static_cast<T>(c == 0 ? 1 : (c >= 3 ? static_cast<int>(c - 2) : 0));
            rect(1, c) = static_cast<T>(c == 1 ? 1 : (c >= 3 ? static_cast<int>(2 * (c - 2)) : 0));
            rect(2, c) = static_cast<T>(c == 2 ? 1 : (c >= 3 ? 1 : 0));
            rect(3, c) = static_cast<T>(2) * rect(0, c) + static_cast<T>(4) * rect(1, c);
            rect(4, c) = rect(0, c) - rect(2, c);
            rect(5, c) = static_cast<T>(0);
        }
        typename Matrix<DenseMatrixBase, T>::size_type rk = 0;
        Matrix<DenseMatrixBase, T> rref_m = rect;
        rref_m.rref(rk);
        require(rk == 3, label + " rectangular rref rank expected 3");

        // Compare rref on a general rectangular matrix against naive reference
        const auto gen = make_dense<T>(7, 11, rng, false);
        Matrix<DenseMatrixBase, T> got = gen;
        typename Matrix<DenseMatrixBase, T>::size_type got_rk = 0;
        got.rref(got_rk);

        Matrix<DenseMatrixBase, T> ref = gen;
        unsigned int ref_rk = 0;
        for (unsigned int r = 0; r < ref.rows(); ++r) {
            if (r >= ref.columns())
                break;
            unsigned int max_row = r;
            double max_val = -1.0;
            for (unsigned int rr = r; rr < ref.rows(); ++rr) {
                const double av = std::fabs(static_cast<double>(ref(rr, r)));
                if (av > max_val && av != 0.0) {
                    max_val = av;
                    max_row = rr;
                }
            }
            if (ref(max_row, r) == static_cast<T>(0.0))
                break;
            if (max_row != r)
                for (unsigned int c = 0; c < ref.columns(); ++c)
                    std::swap(ref(r, c), ref(max_row, c));
            const T diag = ref(r, r);
            for (unsigned int c = r; c < ref.columns(); ++c)
                ref(r, c) /= diag;
            for (unsigned int rr = r + 1; rr < ref.rows(); ++rr) {
                const T below = ref(rr, r);
                for (unsigned int c = r; c < ref.columns(); ++c)
                    ref(rr, c) -= below * ref(r, c);
            }
            ++ref_rk;
        }
        require(got_rk == ref_rk, label + " general rectangular rref rank mismatch");
        require(max_abs_diff(got, ref) <= tol, label + " general rectangular rref values mismatch");
    }
}

void test_resize_fill() {
    DDMatrix a;
    a.resize(2, 3, 4.0);
    const DDMatrix sum = a + a;
    for (unsigned int r = 0; r < 2; ++r)
        for (unsigned int c = 0; c < 3; ++c)
            require(sum(r, c) == 8.0, "fresh resize or sum mismatch");

    a(1, 1) = -2.0;
    a.resize(3, 2, a(1, 1));
    require(a.rows() == 3 && a.columns() == 2, "reshape dimensions");
    for (unsigned int r = 0; r < 3; ++r)
        for (unsigned int c = 0; c < 2; ++c)
            require(a(r, c) == -2.0, "reshape did not reset existing values");

    a.resize(3, 4, 5.0);
    require(a(0, 0) == 5.0 && a(2, 3) == 5.0, "resize growth mismatch");
    a.clear();
    a.resize(1, 2, 9.0);
    require(a(0, 0) == 9.0 && a(0, 1) == 9.0, "resize after clear mismatch");
}

void test_symm_determinant() {
    // Regression check for SymmMatrixBase where tmp(rr, r) aliases tmp(r, rr):
    // normalizing tmp(rr, r) in place would overwrite tmp(r, rr) and corrupt det.
    {
        SDMatrix s(2, 2);
        s(0, 0) = 4.0;
        s(0, 1) = 2.0;
        s(1, 1) = 3.0;
        require(std::fabs(s.determinant() - 8.0) <= 1e-12,
                "SymmMatrixBase 2x2 determinant expected 8");
    }
    {
        SDMatrix s(2, 2);
        s(0, 0) = 5.0;
        s(0, 1) = -3.0;
        s(1, 1) = 7.0;
        require(std::fabs(s.determinant() - 26.0) <= 1e-12,
                "SymmMatrixBase 2x2 determinant expected 26");
    }
}

} // namespace

int main() {
    test_matmul_float_type<double>("double", 1e-10);
    test_matmul_float_type<float>("float", 1e-3);
    test_matmul_float_type<long double>("long double", 1e-10);
    test_matmul_int_and_complex();

    test_lud_type<double>("double", 1e-10);
    test_lud_type<float>("float", 1e-3);

    test_invert_det_rref_type<double>("double", 1e-10);
    test_invert_det_rref_type<float>("float", 1e-3);
    test_resize_fill();
    test_symm_determinant();

    std::cout << "PASS: matrix_numeric_test (" << g_checks << " assertions)" << std::endl;
    return EXIT_SUCCESS;
}
