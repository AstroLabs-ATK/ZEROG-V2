// Linear passive circuit solver for ZERO-G SUMMER (approach B): an R/L/C netlist driven by one ideal voltage source, with one probe node.
//   analytic(): exact complex response at s = j*2*pi*f from modified nodal analysis (full system, no approximation).
//   System:     the same circuit as a discrete-time state-space filter, trapezoidal rule (= bilinear transform, so the digital response
//               at f equals the analytic response at the warped frequency (sr/pi) * tan(pi f / sr)). Built once, offline of the audio path.
// Resistive-only nodes are eliminated exactly (Schur complement) so the trapezoidal rule never sees an algebraic constraint.
// Rules (build() refuses, with an error string, instead of solving a bad circuit): values positive and finite; a capacitor may not touch the
// source node (put a resistor in series); every non-ground node must be connected to the source network; two inductors may not meet at a
// node with nothing else (merge them); at most kMaxStates dynamic states. Double precision; process() allocates nothing and flushes
// denormals. Platform-free; tests: tests/test_summer_circuit.cpp.
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace zerog {
namespace circ {

constexpr int kMaxStates = 24;
enum class Kind : uint8_t { R, C, L };
struct Elem { Kind kind; int a, b; double value; };

struct Netlist {
  explicit Netlist(int nodeCount = 2) : nodes(nodeCount) {}
  int nodes;            // node 0 is ground; nodes 1..nodes-1 are free
  int in = 1;           // the node driven by the ideal source (relative to ground)
  int out = 1;          // the probe node (may equal `in`)
  std::vector<Elem> e;
  void addR(int a, int b, double ohm) { e.push_back({Kind::R, a, b, ohm}); }
  void addC(int a, int b, double farad) { e.push_back({Kind::C, a, b, farad}); }
  void addL(int a, int b, double henry) { e.push_back({Kind::L, a, b, henry}); }
};

// Renumbers the nodes that are actually used (ground stays 0, the source node becomes 1) so a builder may skip node numbers.
inline Netlist compact(const Netlist& n) {
  std::vector<int> map(size_t(std::max(n.nodes, 2)), -1); map[0] = 0; int next = 1;
  auto id = [&](int node) { if (node < 0 || node >= int(map.size())) return -1; if (map[size_t(node)] < 0) map[size_t(node)] = next++; return map[size_t(node)]; };
  Netlist o(2); o.in = id(n.in); o.out = id(n.out); o.e = n.e;
  for (Elem& e : o.e) { e.a = id(e.a); e.b = id(e.b); }
  o.nodes = next; return o;
}

namespace detail {
template <class T> inline double mag(const T& v) { return std::abs(v); }
// Solves A X = B in place (A is n x n, B is n x m, row-major). Returns false if singular.
template <class T>
inline bool luSolve(std::vector<T>& A, int n, std::vector<T>& B, int m) {
  for (int c = 0; c < n; ++c) {
    int p = c; double best = mag(A[size_t(c) * n + c]);
    for (int r = c + 1; r < n; ++r) { const double v = mag(A[size_t(r) * n + c]); if (v > best) { best = v; p = r; } }
    if (!(best > 1e-300)) return false;
    if (p != c) { for (int k = 0; k < n; ++k) std::swap(A[size_t(c) * n + k], A[size_t(p) * n + k]); for (int k = 0; k < m; ++k) std::swap(B[size_t(c) * m + k], B[size_t(p) * m + k]); }
    const T piv = A[size_t(c) * n + c];
    for (int r = c + 1; r < n; ++r) {
      const T f = A[size_t(r) * n + c] / piv; if (mag(f) == 0.0) continue;
      for (int k = c; k < n; ++k) A[size_t(r) * n + k] -= f * A[size_t(c) * n + k];
      for (int k = 0; k < m; ++k) B[size_t(r) * m + k] -= f * B[size_t(c) * m + k];
    }
  }
  for (int c = n - 1; c >= 0; --c) {
    for (int k = 0; k < m; ++k) { T s = B[size_t(c) * m + k]; for (int j = c + 1; j < n; ++j) s -= A[size_t(c) * n + j] * B[size_t(j) * m + k]; B[size_t(c) * m + k] = s / A[size_t(c) * n + c]; }
  }
  return true;
}

// Symmetric eigen-decomposition by cyclic Jacobi (A is n x n row-major, destroyed). V columns are eigenvectors, lam the eigenvalues.
inline void jacobiEigen(std::vector<double>& A, int n, std::vector<double>& V, std::vector<double>& lam) {
  V.assign(size_t(n) * n, 0.0); for (int i = 0; i < n; ++i) V[size_t(i) * n + i] = 1.0;
  for (int sweep = 0; sweep < 60; ++sweep) {
    double off = 0.0, diag = 0.0; for (int i = 0; i < n; ++i) for (int j = 0; j < n; ++j) { if (i != j) off += A[size_t(i) * n + j] * A[size_t(i) * n + j]; else diag += A[size_t(i) * n + j] * A[size_t(i) * n + j]; }
    if (off <= 1e-30 * (diag + 1e-300)) break;
    for (int p = 0; p < n - 1; ++p) for (int q = p + 1; q < n; ++q) {
      const double apq = A[size_t(p) * n + q]; if (std::fabs(apq) < 1e-300) continue;
      const double theta = (A[size_t(q) * n + q] - A[size_t(p) * n + p]) / (2.0 * apq);
      const double t = (theta >= 0 ? 1.0 : -1.0) / (std::fabs(theta) + std::sqrt(theta * theta + 1.0)), c = 1.0 / std::sqrt(t * t + 1.0), sn = t * c;
      for (int k = 0; k < n; ++k) { const double akp = A[size_t(k) * n + p], akq = A[size_t(k) * n + q]; A[size_t(k) * n + p] = c * akp - sn * akq; A[size_t(k) * n + q] = sn * akp + c * akq; }
      for (int k = 0; k < n; ++k) { const double apk = A[size_t(p) * n + k], aqk = A[size_t(q) * n + k]; A[size_t(p) * n + k] = c * apk - sn * aqk; A[size_t(q) * n + k] = sn * apk + c * aqk; }
      for (int k = 0; k < n; ++k) { const double vkp = V[size_t(k) * n + p], vkq = V[size_t(k) * n + q]; V[size_t(k) * n + p] = c * vkp - sn * vkq; V[size_t(k) * n + q] = sn * vkp + c * vkq; }
    }
  }
  lam.assign(size_t(n), 0.0); for (int i = 0; i < n; ++i) lam[size_t(i)] = A[size_t(i) * n + i];
}

struct Mna {                 // E x' + G x = B u, x = [free node voltages ..., inductor currents ...]
  bool ok = false; std::string error;
  int nv = 0, nl = 0, N = 0, outIdx = -2;      // outIdx: index into x, -1 = ground, -2 = the source node itself
  std::vector<double> E, G, B;
};
inline int nodeIndex(const Netlist& n, int node, std::vector<int>& map) { (void)n; return map[size_t(node)]; }

inline Mna assemble(const Netlist& n) {
  Mna m;
  if (n.nodes < 2 || n.in < 1 || n.in >= n.nodes || n.out < 0 || n.out >= n.nodes) { m.error = "bad node numbers"; return m; }
  std::vector<int> map(size_t(n.nodes), -1); int nv = 0;
  for (int k = 1; k < n.nodes; ++k) if (k != n.in) map[size_t(k)] = nv++;
  int nl = 0; for (const Elem& el : n.e) if (el.kind == Kind::L) ++nl;
  for (const Elem& el : n.e) {
    if (el.a < 0 || el.b < 0 || el.a >= n.nodes || el.b >= n.nodes || el.a == el.b) { m.error = "element on bad or identical nodes"; return m; }
    if (!(el.value > 0.0) || !std::isfinite(el.value)) { m.error = "element value must be positive and finite"; return m; }
    if (el.kind == Kind::C && (el.a == n.in || el.b == n.in)) { m.error = "capacitor on the source node: add a series resistor"; return m; }
  }
  // every non-ground node must be connected to the source network without passing through ground
  { std::vector<char> seen(size_t(n.nodes), 0); std::vector<int> stack{n.in}; seen[size_t(n.in)] = 1;
    while (!stack.empty()) { const int u = stack.back(); stack.pop_back();
      for (const Elem& el : n.e) { int v = -1; if (el.a == u) v = el.b; else if (el.b == u) v = el.a; if (v > 0 && !seen[size_t(v)]) { seen[size_t(v)] = 1; stack.push_back(v); } } }
    for (int k = 1; k < n.nodes; ++k) if (!seen[size_t(k)]) { m.error = (k == n.out) ? "probe node has no path from the source" : "floating node: not connected to the source network"; return m; } }
  const int N = nv + nl; m.nv = nv; m.nl = nl; m.N = N;
  m.E.assign(size_t(N) * N, 0.0); m.G.assign(size_t(N) * N, 0.0); m.B.assign(size_t(N), 0.0);
  auto idx = [&](int node) { return node == 0 ? -1 : (node == n.in ? -2 : map[size_t(node)]); };
  int li = 0;
  for (const Elem& el : n.e) {
    const int a = idx(el.a), b = idx(el.b);
    if (el.kind == Kind::R || el.kind == Kind::C) {
      std::vector<double>& M = el.kind == Kind::R ? m.G : m.E; const double g = el.kind == Kind::R ? 1.0 / el.value : el.value;
      if (a >= 0) { M[size_t(a) * N + a] += g; }
      if (b >= 0) { M[size_t(b) * N + b] += g; }
      if (a >= 0 && b >= 0) { M[size_t(a) * N + b] -= g; M[size_t(b) * N + a] -= g; }
      if (el.kind == Kind::R) {
        if (a >= 0 && b == -2) { m.B[size_t(a)] += g; }
        if (b >= 0 && a == -2) { m.B[size_t(b)] += g; }
      }
    } else {
      const int r = nv + li++; m.E[size_t(r) * N + r] = el.value;
      if (a >= 0) { m.G[size_t(a) * N + r] += 1.0; m.G[size_t(r) * N + a] -= 1.0; }
      if (b >= 0) { m.G[size_t(b) * N + r] -= 1.0; m.G[size_t(r) * N + b] += 1.0; }
      if (a == -2) { m.B[size_t(r)] += 1.0; }
      if (b == -2) { m.B[size_t(r)] -= 1.0; }
    }
  }
  m.outIdx = idx(n.out); m.ok = true; return m;
}
}  // namespace detail

// Exact response at frequency f (Hz): probe voltage for a 1 V source. Returns 0 for a netlist assemble() refuses.
inline std::complex<double> analytic(const Netlist& n, double f) {
  using C = std::complex<double>;
  detail::Mna m = detail::assemble(n); if (!m.ok) return C(0, 0);
  if (m.outIdx == -2) return C(1, 0);
  if (m.outIdx == -1) return C(0, 0);
  const int N = m.N; const C s(0.0, 2.0 * 3.14159265358979323846 * f);
  std::vector<C> A(size_t(N) * size_t(N));
  std::vector<C> B(static_cast<size_t>(N), C(0.0, 0.0));
  for (size_t i = 0; i < A.size(); ++i) A[i] = m.G[i] + s * m.E[i];
  for (int i = 0; i < N; ++i) B[size_t(i)] = m.B[size_t(i)];
  if (!detail::luSolve(A, N, B, 1)) return C(0, 0);
  return B[size_t(m.outIdx)];
}

class System {
 public:
  bool ok() const { return ok_; }
  const std::string& error() const { return err_; }
  int order() const { return n_; }
  double dampedBy() const { return damp_; }   // ln-per-sample of uniform damping added by build() to cancel rounding (0 = none)
  static System build(const Netlist& nl, double sr) {
    System s; detail::Mna m = detail::assemble(nl);
    if (!m.ok) { s.err_ = m.error; return s; }
    if (!(sr > 1000.0)) { s.err_ = "bad sample rate"; return s; }
    const int N = m.N, nv = m.nv;
    // Rotate the node-capacitance block onto its eigenvectors so capacitor cut-sets (zero eigenvalues) become plain algebraic variables.
    std::vector<double> T(size_t(N) * N, 0.0), lamAll(size_t(N), 0.0);
    if (nv > 0) {
      std::vector<double> Ec(size_t(nv) * nv), V, lam; for (int i = 0; i < nv; ++i) for (int j = 0; j < nv; ++j) Ec[size_t(i) * nv + j] = m.E[size_t(i) * N + j];
      detail::jacobiEigen(Ec, nv, V, lam);
      for (int i = 0; i < nv; ++i) { for (int j = 0; j < nv; ++j) T[size_t(i) * N + j] = V[size_t(i) * nv + j]; lamAll[size_t(i)] = lam[size_t(i)]; }
    }
    for (int i = nv; i < N; ++i) { T[size_t(i) * N + i] = 1.0; lamAll[size_t(i)] = m.E[size_t(i) * N + i]; }
    double lamMax = 0.0; for (int i = 0; i < nv; ++i) lamMax = std::max(lamMax, lamAll[size_t(i)]);
    std::vector<double> Gt(size_t(N) * N, 0.0), Bt(size_t(N), 0.0), tmp(size_t(N) * N, 0.0);
    for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) { double acc = 0; for (int k = 0; k < N; ++k) acc += m.G[size_t(i) * N + k] * T[size_t(k) * N + j]; tmp[size_t(i) * N + j] = acc; }     // G T
    for (int i = 0; i < N; ++i) for (int j = 0; j < N; ++j) { double acc = 0; for (int k = 0; k < N; ++k) acc += T[size_t(k) * N + i] * tmp[size_t(k) * N + j]; Gt[size_t(i) * N + j] = acc; }   // T^T G T
    for (int i = 0; i < N; ++i) { double acc = 0; for (int k = 0; k < N; ++k) acc += T[size_t(k) * N + i] * m.B[size_t(k)]; Bt[size_t(i)] = acc; }
    std::vector<int> D, A;
    for (int i = 0; i < N; ++i) { const bool dyn = i < nv ? lamAll[size_t(i)] > 1e-9 * lamMax : lamAll[size_t(i)] > 0.0; (dyn ? D : A).push_back(i); }
    const int nD = int(D.size()), nA = int(A.size());
    if (nD > kMaxStates) { s.err_ = "too many dynamic states"; return s; }
    if (nD == 0) { s.err_ = "no energy-storing element"; return s; }
    auto G = [&](int i, int j) { return Gt[size_t(i) * N + j]; };
    // eliminate algebraic variables: G_AA [X_G | X_B] = [G_AD | B_A]
    std::vector<double> Xg(size_t(nA) * (nD + 1), 0.0);
    if (nA > 0) {
      std::vector<double> GAA(size_t(nA) * nA);
      for (int i = 0; i < nA; ++i) { for (int j = 0; j < nA; ++j) GAA[size_t(i) * nA + j] = G(A[size_t(i)], A[size_t(j)]); for (int j = 0; j < nD; ++j) Xg[size_t(i) * (nD + 1) + j] = G(A[size_t(i)], D[size_t(j)]); Xg[size_t(i) * (nD + 1) + nD] = Bt[size_t(A[size_t(i)])]; }
      if (!detail::luSolve(GAA, nA, Xg, nD + 1)) { s.err_ = "singular resistive part: floating node or inductor-only junction"; return s; }
    }
    // reduced system  diag(lambda) y' = -Ghat y + Bhat u
    std::vector<double> Rhs(size_t(nD) * (nD + 1));
    for (int i = 0; i < nD; ++i) {
      for (int j = 0; j < nD; ++j) { double gh = G(D[size_t(i)], D[size_t(j)]); for (int k = 0; k < nA; ++k) gh -= G(D[size_t(i)], A[size_t(k)]) * Xg[size_t(k) * (nD + 1) + j]; Rhs[size_t(i) * (nD + 1) + j] = -gh / lamAll[size_t(D[size_t(i)])]; }
      double bh = Bt[size_t(D[size_t(i)])]; for (int k = 0; k < nA; ++k) bh -= G(D[size_t(i)], A[size_t(k)]) * Xg[size_t(k) * (nD + 1) + nD]; Rhs[size_t(i) * (nD + 1) + nD] = bh / lamAll[size_t(D[size_t(i)])];
    }
    // y' = Ac y + bc u  (Rhs = [Ac | bc]); trapezoid: (I - h/2 Ac) y+ = (I + h/2 Ac) y + h/2 bc (u + u+)
    const double h = 1.0 / sr; std::vector<double> P(size_t(nD) * nD), Q(size_t(nD) * nD), AdG(size_t(nD) * (nD + 1));
    for (int i = 0; i < nD; ++i) { for (int j = 0; j < nD; ++j) { const double a = Rhs[size_t(i) * (nD + 1) + j]; P[size_t(i) * nD + j] = (i == j ? 1.0 : 0.0) - 0.5 * h * a; Q[size_t(i) * nD + j] = (i == j ? 1.0 : 0.0) + 0.5 * h * a; } }
    for (int i = 0; i < nD; ++i) { for (int j = 0; j < nD; ++j) AdG[size_t(i) * (nD + 1) + j] = Q[size_t(i) * nD + j]; AdG[size_t(i) * (nD + 1) + nD] = 0.5 * h * Rhs[size_t(i) * (nD + 1) + nD]; }
    if (!detail::luSolve(P, nD, AdG, nD + 1)) { s.err_ = "discretisation failed"; return s; }
    s.n_ = nD; s.Ad_.assign(size_t(nD) * nD, 0.0); s.g_.assign(size_t(nD), 0.0); s.c_.assign(size_t(nD), 0.0);
    for (int i = 0; i < nD; ++i) { for (int j = 0; j < nD; ++j) s.Ad_[size_t(i) * nD + j] = AdG[size_t(i) * (nD + 1) + j]; s.g_[size_t(i)] = AdG[size_t(i) * (nD + 1) + nD]; }
    // output: v_out = sum_j T[out][j] y_j, with y_A = X_B u - X_G y_D
    if (m.outIdx == -2) s.d_ = 1.0;
    else if (m.outIdx >= 0) {
      for (int j = 0; j < nD; ++j) s.c_[size_t(j)] = T[size_t(m.outIdx) * N + D[size_t(j)]];
      for (int k = 0; k < nA; ++k) { const double ck = T[size_t(m.outIdx) * N + A[size_t(k)]]; if (ck == 0.0) continue; for (int j = 0; j < nD; ++j) s.c_[size_t(j)] -= ck * Xg[size_t(k) * (nD + 1) + j]; s.d_ += ck * Xg[size_t(k) * (nD + 1) + nD]; }
    }
    s.x_.assign(size_t(nD), 0.0); s.xn_.assign(size_t(nD), 0.0); s.sr_ = sr; s.ok_ = true; s.err_.clear();
    // Rounding in a stiff, nearly lossless circuit can leave a pole a hair outside the circle. Pull all poles in by the smallest uniform amount
    // (at most 1e-6 per sample, about 0.004 dB per second); anything worse is refused.
    const double lr = s.logRadius();
    if (!(lr < -1e-9)) {
      if (!(lr < 1e-6)) { s.ok_ = false; s.err_ = "numerically unstable after discretisation"; return s; }
      const double k = std::exp(-(lr + 1e-8)); for (double& v : s.Ad_) v *= k; s.damp_ = lr + 1e-8;
    }
    return s;
  }
  // Builds a system straight from discrete state-space matrices (row-major Ad, input vector g, output vector c, feedthrough d).
  // Used by tests and tools; x[n+1] = Ad x[n] + g (u[n] + u[n+1]), y = c x + d u.
  static System fromState(int n, const double* Ad, const double* g, const double* c, double d, double sr) {
    System s; if (n < 1 || n > kMaxStates || !Ad || !g || !c) { s.err_ = "bad state-space"; return s; }
    s.n_ = n; s.Ad_.assign(Ad, Ad + size_t(n) * size_t(n)); s.g_.assign(g, g + n); s.c_.assign(c, c + n); s.d_ = d;
    s.x_.assign(size_t(n), 0.0); s.xn_.assign(size_t(n), 0.0); s.sr_ = sr; s.ok_ = true; return s;
  }
  void reset() { std::fill(x_.begin(), x_.end(), 0.0); up_ = 0.0; }
  double process(double u) {
    if (!(u == u) || std::fabs(u) > 1e9) u = 0.0;
    for (int i = 0; i < n_; ++i) { double a = g_[size_t(i)] * (up_ + u); const double* row = &Ad_[size_t(i) * n_]; for (int j = 0; j < n_; ++j) a += row[j] * x_[size_t(j)]; xn_[size_t(i)] = a; }
    double y = d_ * u;
    for (int i = 0; i < n_; ++i) { double v = xn_[size_t(i)]; if (std::fabs(v) < 1e-30) v = 0.0; x_[size_t(i)] = v; y += c_[size_t(i)] * v; }
    up_ = u; return y;
  }
  // Digital response at frequency f (Hz) from the discrete matrices.
  std::complex<double> response(double f) const {
    using C = std::complex<double>; if (!ok_) return C(0, 0);
    const C z = std::polar(1.0, 2.0 * 3.14159265358979323846 * f / sr_);
    std::vector<C> A(size_t(n_) * size_t(n_));
    std::vector<C> B(static_cast<size_t>(n_), C(0.0, 0.0));
    for (int i = 0; i < n_; ++i) { for (int j = 0; j < n_; ++j) A[size_t(i) * n_ + j] = (i == j ? z : C(0)) - Ad_[size_t(i) * n_ + j]; B[size_t(i)] = g_[size_t(i)] * (1.0 + z); }
    if (!detail::luSolve(A, n_, B, 1)) return C(0, 0);
    C y = d_; for (int i = 0; i < n_; ++i) y += c_[size_t(i)] * B[size_t(i)]; return y;
  }
  // Estimate of ln(spectral radius of Ad) from the growth of Ad^(2^k) (k up to 26): negative = decaying, 0 = marginal, positive = growing.
  // Returns +infinity if the matrix holds NaN or Inf. Resolution is about 1e-8 per sample for slow decays.
  double logRadius() const {
    if (!ok_) return INFINITY;
    for (double v : Ad_) if (!std::isfinite(v)) return INFINITY;
    std::vector<double> M = Ad_, T(size_t(n_) * size_t(n_)); double logScale = 0.0; int k = 0;
    for (; k < 26; ++k) {
      for (int i = 0; i < n_; ++i) for (int j = 0; j < n_; ++j) { double sum = 0; for (int l = 0; l < n_; ++l) sum += M[size_t(i) * n_ + l] * M[size_t(l) * n_ + j]; T[size_t(i) * n_ + j] = sum; }
      M = T; logScale *= 2.0;
      double nrm = 0; for (double v : M) { if (!std::isfinite(v)) return INFINITY; nrm = std::max(nrm, std::fabs(v)); }
      if (nrm <= 0.0) return -INFINITY;
      const double sc = 1.0 / nrm; for (double& v : M) v *= sc;
      logScale += std::log(nrm);
      if (logScale < -50.0) { ++k; break; }
    }
    return logScale / std::ldexp(1.0, k);
  }
  // True when no pole is outside the unit circle by more than about 1e-9 per sample. Passive circuits with positive resistors are stable by
  // construction, so this is a safety net, not a design tool.
  bool stable() const { return logRadius() < 1e-9; }
  bool stateClean() const { for (double v : x_) if (v != 0.0 && std::fabs(v) < 1e-30) return false; return true; }
 private:
  bool ok_ = false; std::string err_; int n_ = 0; double sr_ = 48000.0, d_ = 0.0, up_ = 0.0, damp_ = 0.0;
  std::vector<double> Ad_, g_, c_, x_, xn_;
};

}  // namespace circ
}  // namespace zerog
