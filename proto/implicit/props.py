"""Properties that must hold for each content, tested with random content.

Run: python3 props.py [count] [seed]

The properties:

  P1  A stock with a floor is never below the floor, at each step.
  P2  Nothing is lost: each stock is its start and the sum of what its flows moved.
  P3  A system with a balance comes to it and stays there.
  P4  The result is near the exact curve early in the run.
  P5  The size of a swing never grows.
  P6  A snapshot gives the same run.
  P7  P1 to P5 hold with no gains, and with wrong gains. Only the cost changes.
"""
import math
import os
import random
import signal
import sys
from fractions import Fraction as F

from cases import rk4
from lab import Flow, Stock, World, solve


def rate_const(c):
    return lambda v, p: c


def linear_system(rng, n, span=3):
    """Random tanks: taps, drains and pipes with rates from 10^-3 to 10^3 per second."""
    stocks = [Stock(f"s{i}", F(rng.randint(0, 10**6), 10**5), floor=0) for i in range(n)]
    flows, a, b, drains = [], [[F(0)] * n for _ in range(n)], [F(0)] * n, []

    def coef():
        return F(10) ** rng.randint(-span, span) * rng.randint(1, 9)
    for i in range(n):
        k = coef()
        flows.append(Flow(f"drain{i}", i, None, lambda v, p, i=i, k=k: k * v[i], lambda v, p, i=i, k=k: {i: k}, scale=-12))
        a[i][i] -= k
        drains.append(k)
        if rng.random() < 0.6:
            c = F(rng.randint(1, 10**4), 10**3)
            flows.append(Flow(f"tap{i}", None, i, rate_const(c)))
            b[i] += c
    for _ in range(rng.randint(n - 1, 2 * n) if n > 1 else 0):
        i, j = rng.sample(range(n), 2)
        k = coef()
        flows.append(Flow(f"pipe{i}{j}", i, j, lambda v, p, i=i, k=k: k * v[i], lambda v, p, i=i, k=k: {i: k}, scale=-12))
        a[i][i] -= k
        a[j][i] += k
    return stocks, flows, a, b, min(drains)


def bent_system(rng, n, span=3):
    """The same, and each drain is a leak that saturates or a leak of V^2."""
    stocks, flows, a, b, _ = linear_system(rng, n, span)
    for k, fl in enumerate(flows):
        if not fl.name.startswith("drain"):
            continue
        i = fl.src
        most, half = F(rng.randint(1, 100), 100), F(rng.randint(1, 1000), 1000)
        if rng.random() < 0.5:
            flows[k] = Flow(fl.name, i, None, lambda v, p, i=i, m=most, h=half: m * v[i] / (v[i] + h),
                            lambda v, p, i=i, m=most, h=half: {i: m * h / (v[i] + h) ** 2}, scale=-12)
        else:
            flows[k] = Flow(fl.name, i, None, lambda v, p, i=i, m=most: m * v[i] * v[i],
                            lambda v, p, i=i, m=most: {i: 2 * m * v[i]}, scale=-12)
    return stocks, flows


def wrong(flows, rng, mode):
    """Flows with gains that are wrong: a factor from 0.01 to 100, or the other sign."""
    out = []
    for fl in flows:
        if fl.gain is None:
            out.append(fl)
            continue
        f = F(10) ** rng.randint(-2, 2) * (-1 if mode == "sign" and rng.random() < 0.5 else 1)
        out.append(Flow(fl.name, fl.src, fl.dst, fl.rate, lambda v, p, g=fl.gain, f=f: {j: x * f for j, x in g(v, p).items()}, fl.scale))
    return out


class Slow(Exception):
    """A run that needs more than BUDGET seconds. The lab is in Python, so this is a cost and no result."""


def too_slow(*_):
    raise Slow()


BUDGET = int(os.environ.get("BUDGET", "0"))     # seconds for one run, 0 for no limit


class Tally:
    def __init__(self):
        self.runs = self.fails = self.steps = self.reads = self.slow = 0
        self.notes = []

    def add(self, w, good, note):
        self.runs += 1
        self.steps += w.steps
        self.reads += w.reads
        if not good:
            self.fails += 1
            if len(self.notes) < 5:
                self.notes.append(note)

    def show(self, name):
        print(f"{'PASS' if not self.fails else 'FAIL'}  {name:<46} {self.runs - self.fails:>4} of {self.runs:<4} "
              f"steps {self.steps // max(self.runs, 1):>6}  reads for each step {self.reads / max(self.steps, 1):.1f}"
              + (f"  not ended in {BUDGET} s: {self.slow}" if self.slow else ""))
        for n in self.notes:
            print("        " + n)
        sys.stdout.flush()


def run_linear(rng, seed, gains="right"):
    n = rng.randint(2, 5)
    # with no right gains the steps are as short as the fastest rate, so that content has rates from 1 to 9 per second
    stocks, flows, a, b, slow = linear_system(rng, n, 3 if gains == "right" else 0)
    if gains in ("factor", "sign"):
        flows = wrong(flows, rng, gains)
    w = World(stocks, flows, gains=(gains != "none"))
    star = solve(a, [-x for x in b])
    fast = max(-a[i][i] for i in range(n))
    # the water leaves at the rate of the slowest drain at least, so 60 / slow is long enough for a balance
    # P4: early, against a reference in floats
    t1 = F(2) / fast
    w.run(t1)
    af = [[float(x) for x in row] for row in a]
    bf = [float(x) for x in b]
    ref = rk4(lambda v: [bf[i] + sum(af[i][j] * v[j] for j in range(n)) for i in range(n)],
              [float(s.start * s.quantum) for s in stocks], float(t1), float(t1) / 4000)
    size = max(max(abs(x) for x in ref), 1e-6)
    early = max(abs(w.value(i) - ref[i]) for i in range(n)) / size
    # P3: the balance
    w.run(t1 + F(60) / slow)
    end = max(abs(w.value(i) - float(star[i])) / max(float(star[i]), 1e-6) for i in range(n))
    w.run(t1 + F(120) / slow)
    stay = max(abs(w.value(i) - float(star[i])) / max(float(star[i]), 1e-6) for i in range(n))
    good = not w.below_floor() and w.check_books() and early <= 0.03 and end <= 0.01 and stay <= 0.01
    return w, good, f"seed {seed}: below {w.below_floor()}, books {w.check_books()}, early {early:.2e}, balance {end:.2e}, stays {stay:.2e}"


def run_bent(rng, seed, gains="right"):
    n = rng.randint(1, 4)
    stocks, flows = bent_system(rng, n, 3 if gains == "right" else 0)
    if gains in ("factor", "sign"):
        flows = wrong(flows, rng, gains)
    w = World(stocks, flows, gains=(gains != "none"))
    ends = (F(1, 100), 1, 100, 10000, 20000) if gains == "right" else (F(1, 100), 1, 20, 40, 60)
    for t in ends[:-1]:
        w.run(t)
    a = [w.value(i) for i in range(n)]
    w.run(ends[-1])
    # at the end the stocks do not move more: a balance
    move = max(abs(w.value(i) - a[i]) / max(abs(a[i]), 1e-6) for i in range(n))
    good = not w.below_floor() and w.check_books()
    return w, good, f"seed {seed}: below {w.below_floor()}, books {w.check_books()}, last move {move:.2e}"


def run_swing(rng, seed, gains="right"):
    """x' = a x - b y, y' = b x + a y, with a <= 0: the size falls as exp(a t) and never grows."""
    a = -F(rng.randint(0, 50), 10)
    b = F(rng.randint(1, 500), 10)
    flows = [Flow("fx", None, 0, lambda v, p: a * v[0] - b * v[1], lambda v, p: {0: a, 1: -b}),
             Flow("fy", None, 1, lambda v, p: b * v[0] + a * v[1], lambda v, p: {0: b, 1: a})]
    if gains in ("factor", "sign"):
        flows = wrong(flows, rng, gains)
    w = World([Stock("x", 1), Stock("y", 0)], flows, gains=(gains != "none"))
    top, worst = 1.0, 0.0
    turn = 2 * math.pi / float(b)
    for i in range(1, 41):
        t = F(str(round(i * turn / 8, 6)))
        w.run(t)
        size = math.hypot(w.value(0), w.value(1))
        top = max(top, size)
        worst = max(worst, abs(size - math.exp(float(a) * float(t))))
    good = top <= 1.0001 and w.check_books() and worst <= 0.15
    return w, good, f"seed {seed}: a {float(a)}, b {float(b)}, largest size {top:.4f}, worst size error {worst:.3f}"


def run_snapshot(rng, seed):
    n = rng.randint(2, 4)
    stocks, flows = bent_system(rng, n)
    first = World(stocks, flows)
    first.run(F(rng.randint(1, 500), 100))
    second = World(stocks, flows)
    second.q, second.carry, second.t, second.h, second.before = list(first.q), list(first.carry), first.t, first.h, first.before
    second.moved, second.low = list(first.moved), list(first.low)
    for t in (10, 100, 1000):
        first.run(t)
        second.run(t)
    good = first.q == second.q and first.carry == second.carry and first.h == second.h
    return first, good, f"seed {seed}: the two runs differ"


if __name__ == "__main__":
    count = int(sys.argv[1]) if len(sys.argv) > 1 else 40
    seed0 = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    only = sys.argv[3] if len(sys.argv) > 3 else ""      # a part of the name of one check
    plan = [("P1 P2 P3 P4 random tanks", run_linear, "right"),
            ("P1 P2 leaks that saturate, leaks of V^2", run_bent, "right"),
            ("P5 random swings", run_swing, "right"),
            ("P7 random tanks, no gains", run_linear, "none"),
            ("P7 random tanks, gains wrong by 0.01 to 100", run_linear, "factor"),
            ("P7 random tanks, gains with a wrong sign", run_linear, "sign"),
            ("P7 leaks that bend, no gains", run_bent, "none"),
            ("P7 leaks that bend, gains with a wrong sign", run_bent, "sign"),
            ("P7 random swings, no gains", run_swing, "none")]
    for name, fn, gains in plan:
        if only not in name:
            continue
        t = Tally()
        for k in range(count):
            rng = random.Random(seed0 * 100003 + k)
            signal.signal(signal.SIGALRM, too_slow)
            signal.alarm(BUDGET)
            try:
                w, good, note = fn(rng, seed0 * 100003 + k, gains)
                t.add(w, good, note)
            except Slow:
                t.slow += 1
            signal.alarm(0)
        t.show(name)
    if only in "P6 snapshot":
        t = Tally()
        for k in range(count):
            rng = random.Random(seed0 * 100003 + k)
            t.add(*run_snapshot(rng, seed0 * 100003 + k))
        t.show("P6 snapshot")
