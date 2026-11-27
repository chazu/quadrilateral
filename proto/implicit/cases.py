"""The worst inputs of 2026-11-26 as lab models, and the properties that each must hold.

Run: python3 cases.py [name ...]
Each line: the case, the properties, the steps, and the steps of the rate kernel of
branch stock-limit (b61522d) for the same input where I measured it.
"""
import math
import sys
import time
from fractions import Fraction as F

from lab import Flow, Stock, World, cell


def rk4(f, v, t_end, h):
    """A reference in floats, with small fixed steps."""
    t = 0.0
    n = max(1, int(round(t_end / h)))
    h = t_end / n
    for _ in range(n):
        k1 = f(v)
        k2 = f([v[i] + h / 2 * k1[i] for i in range(len(v))])
        k3 = f([v[i] + h / 2 * k2[i] for i in range(len(v))])
        k4 = f([v[i] + h * k3[i] for i in range(len(v))])
        v = [v[i] + h / 6 * (k1[i] + 2 * k2[i] + 2 * k3[i] + k4[i]) for i in range(len(v))]
    return v


class Result:
    def __init__(self, name, kernel=""):
        self.name, self.kernel, self.notes, self.ok = name, kernel, [], True

    def check(self, what, good, detail=""):
        self.notes.append(("ok  " if good else "FAIL") + " " + what + (": " + detail if detail else ""))
        self.ok = self.ok and good

    def common(self, w):
        self.check("no stock below its floor", not w.below_floor(), ", ".join(w.below_floor()))
        self.check("nothing lost", w.check_books())
        self.w = w

    def show(self):
        w = self.w
        print(f"{'PASS' if self.ok else 'FAIL'}  {self.name:<22} steps {w.steps:>7}  law reads {w.reads:>8}  "
              f"limiter {w.clipped:>4}  kernel today: {self.kernel}")
        for n in self.notes:
            print("        " + n)


def close(x, ref, rel, absolute=0.0):
    return abs(x - ref) <= rel * abs(ref) + absolute


# --- the cases ---------------------------------------------------------------

def through(tol=F(1, 100)):
    """quad-kxg: a basin with a large base flow. The balance is 0.2 m^3."""
    r = Result("through (kxg)", "147 steps")
    w = World([Stock("volume", F(1, 10), floor=0)],
              [Flow("tap", None, 0, lambda v, p: F("10.002")),
               Flow("leak", 0, None, lambda v, p: 10 + v[0] / 100, lambda v, p: {0: F(1, 100)})], tol=tol)
    worst = 0.0
    for t in range(600, 6001, 600):
        w.run(t)
        ref = 0.2 - 0.1 * math.exp(-t / 100)
        worst = max(worst, abs(w.value(0) - ref))
    r.common(w)
    r.check("holds the balance of 0.2", close(w.value(0), 0.2, 0, 1e-8), f"{w.value(0):.9f}")
    r.check("within 0.001 m^3 of the exact curve at each stop", worst <= 1e-3, f"worst {worst:.2e}")
    return r


def multi():
    """quad-c7d: five drains on one tank. The balance is 0.2 m^3."""
    r = Result("five drains (c7d)", "636 steps")
    leak = [Flow(f"leak{i}", 0, None, lambda v, p: 10 + v[0] / 100, lambda v, p: {0: F(1, 100)}) for i in range(5)]
    w = World([Stock("volume", F(1, 10), floor=0)], [Flow("tap", None, 0, lambda v, p: F("50.01"))] + leak)
    worst = 0.0
    for t in range(600, 6001, 600):
        w.run(t)
        worst = max(worst, abs(w.value(0) - (0.2 - 0.1 * math.exp(-t / 20))))
    r.common(w)
    r.check("holds the balance of 0.2", close(w.value(0), 0.2, 0, 1e-8), f"{w.value(0):.9f}")
    r.check("within 0.001 m^3 of the exact curve at each stop", worst <= 1e-3, f"worst {worst:.2e}")
    return r


def mm_exact(t, v0=1.0, m=0.01, h=0.001):
    """V + h ln V = v0 + h ln v0 - m t, by bisection."""
    rhs = v0 + h * math.log(v0) - m * t
    lo, hi = -700.0, math.log(v0)       # u = ln V
    for _ in range(200):
        mid = (lo + hi) / 2
        if math.exp(mid) + h * mid > rhs:
            hi = mid
        else:
            lo = mid
    return math.exp(hi)


def mm(every=50, limiter=True, name="saturating leak (lp5)"):
    """quad-lp5: a leak that saturates. The volume never passes zero."""
    r = Result(f"{name}, stops {every} s", "1189 steps")
    w = World([Stock("volume", 1, floor=0)],
              [Flow("leak", 0, None, lambda v, p: F(1, 100) * v[0] / (v[0] + F(1, 1000)),
                    lambda v, p: {0: F(1, 100) * F(1, 1000) / (v[0] + F(1, 1000)) ** 2})], limiter=limiter)
    worst = 0.0
    for t in range(every, 301, every):
        w.run(t)
        worst = max(worst, abs(w.value(0) - mm_exact(t)))
    r.common(w)
    r.check("within 0.002 m^3 of the exact curve at each stop", worst <= 2e-3, f"worst {worst:.2e}, end {w.value(0):.3e}")
    return r


def mm_no_floor():
    """The same leak with no floor and one stop of 300 s. This run shows a hole of the lab method."""
    r = Result("saturating leak, no floor, one stop", "-2.0 m^3 also")
    w = World([Stock("volume", 1)],
              [Flow("leak", 0, None, lambda v, p: F(1, 100) * v[0] / (v[0] + F(1, 1000)),
                    lambda v, p: {0: F(1, 100) * F(1, 1000) / (v[0] + F(1, 1000)) ** 2})])
    w.run(300)
    r.w = w
    # The step equation has a second solution on the other side of V = -half, where the law has no value.
    # The laws agree there, and the net flow is the same as before, so each test of the lab passes.
    r.check("with no floor the lab takes the second solution of the step, below zero", w.value(0) < -1, f"{w.value(0):.3f} m^3")
    return r


def quadleak():
    """quad-ysx and quad-lp5: a leak of V^2 / k from an empty tank, and a tap that starts after a long rest."""
    r = Result("V^2 leak after a rest", "2710 steps")
    w = World([Stock("volume", 0, floor=0)],
              [Flow("tap", None, 0, lambda v, p: p["inflow"]),
               Flow("leak", 0, None, lambda v, p: v[0] * v[0] / 100, lambda v, p: {0: v[0] / 50})], {"inflow": F(0)})

    def start(w):
        w.p["inflow"] = F(1)
    ev = [(100000, start)]
    worst = 0.0
    for dt in (2, 10, 50, 500):
        w.run(100000 + dt, ev)
        worst = max(worst, abs(w.value(0) - 10 * math.tanh(dt / 10)) / 10)
    r.common(w)
    r.check("10 m^3 after 500 s", close(w.value(0), 10, 1e-4), f"{w.value(0):.6f}")
    r.check("within 1 % of the exact curve at 2, 10, 50, 500 s", worst <= 0.01, f"worst {worst:.2e}")
    return r


def tank_jump():
    """quad-ysx: a linear tank at rest, and a tap that starts after a long rest."""
    r = Result("tank after a rest (ysx)", "not measured")
    w = World([Stock("volume", 0, floor=0)],
              [Flow("tap", None, 0, lambda v, p: p["inflow"]),
               Flow("leak", 0, None, lambda v, p: v[0] / 100, lambda v, p: {0: F(1, 100)})], {"inflow": F(0)})

    def start(w):
        w.p["inflow"] = F(2, 1000)
    ev = [(100000, start)]
    worst = 0.0
    for dt in (10, 100, 500):
        w.run(100000 + dt, ev)
        worst = max(worst, abs(w.value(0) - 0.2 * (1 - math.exp(-dt / 100))) / 0.2)
    r.common(w)
    r.check("within 1 % of the exact curve at 10, 100, 500 s", worst <= 0.01, f"worst {worst:.2e}")
    return r


def osc_damped():
    """quad-jy0: x' = -5x - 30y, y' = 30x - 5y, with a base flow of 100 in and out of each stock."""
    r = Result("damped swing (jy0)", "9359 steps")
    w = World([Stock("x", 1), Stock("y", 0)],
              [Flow("gx", 0, None, lambda v, p: F(100)),
               Flow("fx", None, 0, lambda v, p: 100 - 5 * v[0] - 30 * v[1], lambda v, p: {0: F(-5), 1: F(-30)}),
               Flow("gy", 1, None, lambda v, p: F(100)),
               Flow("fy", None, 1, lambda v, p: 100 + 30 * v[0] - 5 * v[1], lambda v, p: {0: F(30), 1: F(-5)})])
    worst = 0.0
    for i in range(1, 11):
        t = i / 10
        w.run(F(i, 10))
        ex, ey = math.exp(-5 * t) * math.cos(30 * t), math.exp(-5 * t) * math.sin(30 * t)
        worst = max(worst, math.hypot(w.value(0) - ex, w.value(1) - ey))
    w.run(50)
    r.common(w)
    r.check("within 0.02 of the exact curve to 1 s", worst <= 0.02, f"worst {worst:.2e}")
    r.check("at rest after 50 s", abs(w.value(0)) < 1e-6 and abs(w.value(1)) < 1e-6, f"{w.value(0):.2e}, {w.value(1):.2e}")
    return r


def osc_free():
    """A mass on a spring with no damping: x' = v, v' = -w2 x. The size must not grow."""
    r = Result("free swing (tkx)", "19125 steps, the size grows")
    w2 = F(1, 10000)
    w = World([Stock("x", 3), Stock("v", 0)],
              [Flow("move", None, 0, lambda v, p: v[1], lambda v, p: {1: F(1)}),
               Flow("pull", 1, None, lambda v, p: w2 * v[0], lambda v, p: {0: w2}, scale=-12)])
    size = 0.0
    for t in range(100, 2001, 100):
        w.run(t)
        size = max(size, math.hypot(w.value(0), w.value(1) * 100))
    r.common(w)
    end = math.hypot(w.value(0), w.value(1) * 100)
    r.check("the size never grows above its start of 3", size <= 3.0001, f"largest {size:.4f}")
    r.check("the size after 3.2 turns is within 10 % of 3", end >= 2.7, f"{end:.4f}")
    return r


def chain12():
    """quad-14k: 12 stocks in a chain, with gains of 10^9 and 10^-9 per second between each pair."""
    r = Result("chain of 12 (14k)", "1484 steps")
    n = 12
    stocks = [Stock(f"x{i}", 0, floor=0) for i in range(n)]
    flows = [Flow("tap", None, 0, lambda v, p: F(1, 1000), scale=-12)]
    for i in range(n):
        flows.append(Flow(f"leak{i}", i, None, lambda v, p, i=i: 2 * v[i], lambda v, p, i=i: {i: F(2)}, scale=-18))
        if i + 1 < n:
            flows.append(Flow(f"up{i}", None, i, lambda v, p, i=i: 10**9 * v[i + 1], lambda v, p, i=i: {i + 1: F(10**9)}, scale=-12))
        if i > 0:
            flows.append(Flow(f"dn{i}", None, i, lambda v, p, i=i: F(1, 10**9) * v[i - 1], lambda v, p, i=i: {i - 1: F(1, 10**9)}, scale=-24))
    w = World(stocks, flows)
    w.run(5)
    # the reference in balanced units: y_i = x_i * 10^(9 i), y' = b + T y with T = tridiag(1, -2, 1)
    def f(y):
        return [(1e-3 if i == 0 else 0.0) - 2 * y[i] + (y[i + 1] if i + 1 < n else 0.0) + (y[i - 1] if i > 0 else 0.0) for i in range(n)]
    ref = rk4(f, [0.0] * n, 5.0, 1e-3)
    r.common(w)
    # x1 stays below one quantum (2.5e-13 m^3 against 1e-9), so the laws see 0 there, and x0 goes to
    # feed / 2. The rate kernel of today gives the same 4.99979e-4. The curve of real numbers is at ref[0].
    want = 5e-4 * (1 - math.exp(-10))
    r.check("x0 within 1 % of the value for whole quanta at 5 s", close(w.value(0), want, 0.01),
            f"{w.value(0):.6e} against {want:.6e} (real numbers: {ref[0]:.6e})")
    return r


def sat18(floor=0, name="18 decimals (nlg)"):
    """quad-nlg: a stock with 18 decimals. The quotient V / (V + half) is a cell with 9 decimals."""
    r = Result(name, "5374 steps, ends at 5e-12")

    def rate(v, p):
        lo, hi = cell(v[0] / (v[0] + F(1, 1000)), -9)
        a, b = F(1, 100) * lo, F(1, 100) * hi
        return (min(a, b), max(a, b))
    w = World([Stock("volume", 1, scale=-18, floor=floor)],
              [Flow("leak", 0, None, rate, lambda v, p: {0: F(1, 100) * F(1, 1000) / (v[0] + F(1, 1000)) ** 2}, scale=-18)])
    worst = 0.0
    for t in range(50, 301, 50):
        w.run(t)
        worst = max(worst, abs(w.value(0) - mm_exact(t)))
    r.common(w)
    r.check("within 0.002 m^3 of the exact curve at each stop", worst <= 2e-3, f"worst {worst:.2e}")
    r.check("ends within 1e-11 m^3 of zero", abs(w.value(0)) <= 1e-11, f"{w.value(0):.3e}")
    r.check("at most 20000 steps", w.steps <= 20000, str(w.steps))
    return r


def q2bal(gains=True):
    """quad-xn6: a rate between two inequalities. The stepper moves the middle. The balance is 1.0 m^3."""
    r = Result("rate in a band (xn6)" + ("" if gains else ", no gain"), "1582 steps")
    w = World([Stock("volume", 0, floor=0)],
              [Flow("tap", None, 0, lambda v, p: F(1, 100)),
               Flow("leak", 0, None, lambda v, p: (v[0] / 100 - F(2, 100), v[0] / 100 + F(2, 100)),
                    lambda v, p: {0: F(1, 100)})], gains=gains)
    worst = 0.0
    for t in range(100, 2001, 100):
        w.run(t)
        worst = max(worst, abs(w.value(0) - (1 - math.exp(-t / 100))))
    r.common(w)
    r.check("holds the balance of 1.0", close(w.value(0), 1.0, 0, 1e-6), f"{w.value(0):.9f}")
    r.check("within 0.005 m^3 of the exact curve at each stop", worst <= 5e-3, f"worst {worst:.2e}")
    return r


def charge():
    """quad-dhd: two charges of -5 C and 5 C with a wire. A stock crosses no floor and has a sign."""
    r = Result("two charges (dhd)", "297 steps")
    w = World([Stock("a", -5), Stock("b", 5)],
              [Flow("wire", 1, 0, lambda v, p: (v[1] - v[0]) / 10000, lambda v, p: {0: F(-1, 10000), 1: F(1, 10000)})])
    worst = 0.0
    for t in range(1000, 10001, 1000):
        w.run(t)
        worst = max(worst, abs(w.value(0) + 5 * math.exp(-2 * t / 10000)))
    r.common(w)
    r.check("within 0.01 C of the exact curve at each stop", worst <= 0.01, f"worst {worst:.2e}, end {w.value(0):.4f}")
    r.check("the sum of the charges is zero", w.q[0] + w.q[1] == 0)
    return r


def pipe():
    """quad-a43: a boiler, a condenser and the air, with a pipe and a wall, for 12 h."""
    r = Result("pipe and wall, 12 h (a43)", "2061362 steps")
    cap = [F(60 * 10**6), F(20 * 10**6), F(10 * 10**12)]
    w = World([Stock("boiler", 300 * cap[0], scale=-3), Stock("condenser", 290 * cap[1], scale=-3), Stock("air", 290 * cap[2], scale=-3)],
              [Flow("pipe", 0, 1, lambda v, p: 22500 * (v[0] / cap[0] - v[1] / cap[1]),
                    lambda v, p: {0: 22500 / cap[0], 1: -22500 / cap[1]}, scale=-3),
               Flow("wall", 1, 2, lambda v, p: 230000 * (v[1] / cap[1] - v[2] / cap[2]),
                    lambda v, p: {1: 230000 / cap[1], 2: -230000 / cap[2]}, scale=-3)])
    c = [float(x) for x in cap]

    def f(e):
        a = 22500 * (e[0] / c[0] - e[1] / c[1])
        b = 230000 * (e[1] / c[1] - e[2] / c[2])
        return [-a, a - b, b]
    ref = [300 * c[0], 290 * c[1], 290 * c[2]]
    worst = 0.0
    for t in range(10800, 43201, 10800):
        w.run(t)
        ref = rk4(f, ref, 10800.0, 1.0)
        got, want = w.value(1) / c[1] - 290, ref[1] / c[1] - 290
        worst = max(worst, abs(got - want) / max(abs(want), 1e-9))
    r.common(w)
    r.check("the rise of the condenser above 290 K is within 3 % at each stop", worst <= 0.03, f"worst {worst:.2e}")
    r.check("the heat is conserved", sum(w.q) == sum(s.start for s in w.stocks))
    return r


def nogleak():
    """quad-b26: a pond next to an ocean, 10^12 times larger, and a fast drain on the pond."""
    r = Result("pond and ocean (b26)", "not measured")
    w = World([Stock("ocean", 10**12, floor=0), Stock("pond", 1, floor=0)],
              [Flow("pipe", 0, 1, lambda v, p: (v[0] - v[1]) / 10000, lambda v, p: {0: F(1, 10000), 1: F(-1, 10000)}),
               Flow("drain", 1, None, lambda v, p: 100 * v[1], lambda v, p: {1: F(100)})])

    def f(v):
        a = (v[0] - v[1]) / 10000
        return [-a, a - 100 * v[1]]
    ref = [1e12, 1.0]
    worst = 0.0
    for t in (0.01, 0.1, 1, 10, 100):
        w.run(F(str(t)))
    ref = rk4(f, ref, 100.0, 1e-4)
    r.common(w)
    r.check("the pond is within 0.1 % of the reference at 100 s", close(w.value(1), ref[1], 1e-3), f"{w.value(1):.6e} against {ref[1]:.6e}")
    r.check("the ocean is within 0.1 % of the reference at 100 s", close(w.value(0), ref[0], 1e-3), f"{w.value(0):.6e}")
    return r


def pumps(limiter=True):
    """A floor with no law: two pumps with constant rates empty a tank. Only the limiter can hold the floor."""
    r = Result("two pumps, constant rates" + ("" if limiter else ", no limiter"), "not measured")
    w = World([Stock("tank", 1, floor=0), Stock("a", 0, floor=0), Stock("b", 0, floor=0)],
              [Flow("pump1", 0, 1, lambda v, p: F(1, 100)), Flow("pump2", 0, 2, lambda v, p: F(3, 100))], limiter=limiter)
    for t in (10, 20, 30, 100):
        w.run(t)
    if not limiter:
        # this run shows what the limiter does: without it the laws take the tank to -3 m^3
        r.w = w
        r.check("with no limiter the tank goes below its floor", bool(w.below_floor()), f"{w.value(0):.1f} m^3")
        return r
    r.common(w)
    r.check("the tank is empty", w.q[0] == 0, f"{w.value(0):.3e}")
    r.check("the pumps share the last water by their rates: 0.25 and 0.75", close(w.value(1), 0.25, 1e-6) and close(w.value(2), 0.75, 1e-6),
            f"{w.value(1):.6f}, {w.value(2):.6f}")
    return r


CASES = {
    "through": through, "multi": multi, "mm50": lambda: mm(50), "mm300": lambda: mm(300), "mm7": lambda: mm(7),
    "mm-nolimiter": lambda: mm(300, limiter=False, name="the same with no limiter"),
    "mm-nofloor": mm_no_floor,
    "quadleak": quadleak, "tankjump": tank_jump, "osc": osc_damped, "free": osc_free, "chain12": chain12,
    "sat18": sat18, "sat18-signed": lambda: sat18(None, "18 decimals, no floor"),
    "pumps": pumps, "pumps-nolimiter": lambda: pumps(False),
    "q2bal": q2bal, "q2bal-nogain": lambda: q2bal(False), "charge": charge, "pipe": pipe, "nogleak": nogleak,
}

if __name__ == "__main__":
    names = sys.argv[1:] or list(CASES)
    bad = 0
    for n in names:
        t0 = time.time()
        try:
            res = CASES[n]()
        except Exception as e:      # a case that cannot run is a failure of the prototype
            print(f"FAIL  {n}: {type(e).__name__}: {e}")
            bad += 1
            continue
        res.show()
        print(f"        ({time.time() - t0:.1f} s)")
        bad += 0 if res.ok else 1
    print(f"{len(names) - bad} of {len(names)} cases pass")
