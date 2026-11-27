"""A lab for an implicit step of a group of stocks, in whole numbers.

This is a throwaway prototype. It answers one question: does a step that
uses the flow at its end, with the gains of the compiler, hold the
properties that the explicit step needed five guards for?

The model of the runtime here:

- A stock is a whole number of quanta. A flow moves whole quanta, and a
  carry keeps the part below one quantum.
- A rate is a cell with a scale, so a law gives a range [lo, hi] of one
  quantum of the rate or more. The stepper moves the middle of the range.
- A gain is the change of a rate for one unit of a stock, with 9 digits.
  A gain can be missing: the stepper then counts it as zero.
- Time is a whole number of ticks.

The step (backward Euler with Newton, one group for all stocks):

    V1 = V0 + h f(V1)

1. A trial: solve (I - h J) d = -(V - V0 - h f(V)) from V = V0, with the
   gains J at V. Read the laws at the trial state V + d. Repeat, at most
   ROUNDS times.
2. The trial holds if the laws at the trial state agree with it (the
   residual is small), and if the change of the net flow inside the step
   is small (the accuracy rule). The laws say both. The gains only help
   the trial to find the state: a wrong gain costs steps and cannot make
   a result wrong.
3. If the trial does not hold, the stepper halves the step and tries
   again. Nothing is committed before a trial holds, so there is no
   rollback.
4. The stepper moves, for each flow, its rate at the trial state times the
   step. A stock with a floor never gives more than it has: the limiter
   makes its outflows smaller, each by the same part.
"""
from fractions import Fraction as F
from math import isqrt

SEC = 10**6          # ticks for each second
ROUNDS = 4           # Newton rounds for each trial
SLACK = 1            # quanta of a stock that each test always allows, and one more for each flow on the stock
GAIN_DIGITS = 9
SOLVE_BITS = 62      # the solve keeps this many bits, as a number with its own exponent in C would


def rnd_bits(x, bits=SOLVE_BITS):
    """x with `bits` significant bits, toward zero: a number with a mantissa and an exponent."""
    if x == 0:
        return x
    n, d = x.numerator, x.denominator
    e = abs(n).bit_length() - d.bit_length()
    s = bits - e
    m = (abs(n) << s) // d if s >= 0 else abs(n) // (d << -s)
    m = m if n > 0 else -m
    return F(m, 1 << s) if s >= 0 else F(m * (1 << -s))


def rnd_sig(x, digits=GAIN_DIGITS):
    """x with `digits` decimal digits, toward zero: a gain cell."""
    if x == 0:
        return F(0)
    n, d = abs(x.numerator), x.denominator
    e = len(str(n)) - len(str(d))
    s = digits - e
    m = (n * 10**s) // d if s >= 0 else n // (d * 10**-s)
    v = F(m, 10**s) if s >= 0 else F(m * 10**-s)
    return v if x > 0 else -v


def cell(x, scale):
    """The range of the exact value x in a cell with the quantum 10^scale."""
    q = F(10) ** scale
    lo = (x / q).__floor__()
    hi = lo if lo * q == x else lo + 1
    return (lo * q, hi * q)


def solve(a, b):
    """Gauss elimination with a pivot by size, each result with SOLVE_BITS bits."""
    n = len(b)
    a = [row[:] + [b[i]] for i, row in enumerate(a)]
    for c in range(n):
        p = max(range(c, n), key=lambda r: abs(a[r][c]))
        if a[p][c] == 0:
            return None
        a[c], a[p] = a[p], a[c]
        for r in range(c + 1, n):
            if a[r][c] == 0:
                continue
            m = rnd_bits(a[r][c] / a[c][c])
            for k in range(c, n + 1):
                a[r][k] = rnd_bits(a[r][k] - m * a[c][k])
    x = [F(0)] * n
    for r in range(n - 1, -1, -1):
        s = a[r][n] - sum(a[r][k] * x[k] for k in range(r + 1, n))
        x[r] = rnd_bits(s / a[r][r])
    return x


class Stock:
    def __init__(self, name, start, scale=-9, floor=None):
        self.name, self.scale, self.floor = name, scale, floor
        self.quantum = F(10) ** scale
        self.start = int(F(start) / self.quantum)


class Flow:
    """rate(V, p): the exact rate, or a range (lo, hi). gain(V, p): {stock index: gain}, or None."""
    def __init__(self, name, src, dst, rate, gain=None, scale=-9):
        self.name, self.src, self.dst, self.rate, self.gain, self.scale = name, src, dst, rate, gain, scale


class World:
    def __init__(self, stocks, flows, params=None, tol=F(1, 100), limiter=True, gains=True):
        self.stocks, self.flows, self.p = stocks, flows, dict(params or {})
        self.tol, self.limiter, self.gains = tol, limiter, gains
        self.q = [s.start for s in stocks]
        self.carry = [F(0)] * len(flows)
        self.moved = [0] * len(flows)
        self.t = 0
        self.h = 1
        self.steps = self.reads = self.trials = self.clipped = 0
        self.low = list(self.q)
        self.cache = None
        self.before = None       # the net flow of each stock in the step before, and the length of that step
        self.on = [sum(1 for f in flows if i in (f.src, f.dst)) for i in range(len(stocks))]

    # --- the laws -----------------------------------------------------
    def units(self, q):
        return [F(q[i]) * s.quantum for i, s in enumerate(self.stocks)]

    def read(self, q):
        """The laws at the stock values q: the middle of each rate, the gains, and for each stock the
        sum of half a quantum of each of its rate cells (what a rate cell cannot say).

        The width of the range of a rate is not in it. A range can be the rounding of an inner value, or
        a band that the content states, and the stepper cannot tell the two apart. With the width as an
        allowance, a band of +-0.02 m^3/s let a step of any length pass, and a balance was wrong by 35 %.
        Without it a range that is only rounding costs steps, and no result."""
        self.reads += 1
        v = self.units(q)
        rates, gains, width = [], [], [F(0)] * len(self.stocks)
        for f in self.flows:
            x = f.rate(v, self.p)
            lo, hi = x if isinstance(x, tuple) else cell(F(x), f.scale)
            rates.append((lo + hi) / 2)
            for i in (f.src, f.dst):
                if i is not None:
                    width[i] += F(10) ** f.scale / 2
            g = f.gain(v, self.p) if (f.gain and self.gains) else None
            gains.append({j: rnd_sig(F(x)) for j, x in (g or {}).items()})
        return rates, gains, width

    def net(self, rates):
        f = [F(0)] * len(self.stocks)
        for k, fl in enumerate(self.flows):
            if fl.src is not None:
                f[fl.src] -= rates[k]
            if fl.dst is not None:
                f[fl.dst] += rates[k]
        return f

    def jac(self, gains):
        n = len(self.stocks)
        j = [[F(0)] * n for _ in range(n)]
        for k, fl in enumerate(self.flows):
            for c, g in gains[k].items():
                if fl.src is not None:
                    j[fl.src][c] -= g
                if fl.dst is not None:
                    j[fl.dst][c] += g
        return j

    def quanta(self, v):
        out = []
        for i, s in enumerate(self.stocks):
            x = round(v[i] / s.quantum)
            if s.floor is not None and x < s.floor:
                x = s.floor
            out.append(x)
        return out

    def allowance(self, h, move, width):
        """What a test allows for each stock: a part of the move, some quanta, and what its rate cells
        cannot say. With tol / 2 the accuracy rule reads: the net flow of a stock changes by at most the
        tolerance from one step to the next. Each flow moves whole quanta and keeps a carry of up to half
        a quantum, so a stock with k flows can be k / 2 quanta from the state of the trial."""
        return [self.tol / 2 * abs(move[i]) + (SLACK + self.on[i]) * s.quantum + h * width[i] for i, s in enumerate(self.stocks)]

    # --- one trial ----------------------------------------------------
    def trial(self, ticks, plain=False):
        """Finds the state at the end of a step of `ticks`. Returns (rates to move, state at the end,
        half widths), or None if no state holds.

        The laws can be read only at whole quanta. The state at the end is a point q of whole quanta
        and, for some stocks, a part e below one quantum. The stepper takes the rates at q + e as the
        rates at q and the gains times e.

        The gains of a stock are used in that way only if the laws confirmed them in this trial: the
        stock moved by whole quanta, or a probe read the laws one quantum next to q, and the gains
        predicted what the laws said. A stock with gains that are not confirmed has no part e. Then
        the laws at q must agree with the state within the allowance. So a wrong gain makes a trial
        fail, and the step shorter. It does not make a flow that the laws do not show.

        A fast stock at its balance needs the part e: one quantum of it changes its flows by more
        than a long step allows.

        plain: a trial with no gains at all. step() tries it after a trial with the gains failed. A
        gain that is too large by a factor K made each step K times shorter than no gain does. With
        this second trial, wrong gains cost at most what no gains cost."""
        self.trials += 1
        n = len(self.stocks)
        h = F(ticks, SEC)
        v0 = self.units(self.q)
        if self.cache is None:
            self.cache = self.read(self.q)
        r, g, wd = self.cache
        if plain:
            g = [{} for _ in g]
        q, vq = list(self.q), v0
        e = [F(0)] * n
        sure = set()
        for _ in range(ROUNDS + n):
            f = self.net(r)
            j = self.jac(g)
            a = [[(1 if i == c else 0) - h * j[i][c] for c in range(n)] for i in range(n)]
            res = [vq[i] + e[i] - v0[i] - h * (f[i] + sum(j[i][c] * e[c] for c in range(n) if e[c])) for i in range(n)]
            live = list(range(n))
            while True:
                d = [F(0)] * n
                if live:
                    part = solve([[a[i][c] for c in live] for i in live], [-res[i] for i in live])
                    if part is None:
                        return None
                    for k, i in enumerate(live):
                        d[i] = part[k]
                x = [vq[i] + e[i] + d[i] for i in range(n)]
                qn = self.quanta(x)
                # a stock that stays at its quantum, with gains that are not confirmed, has no part e
                drop = [i for i in live if qn[i] == q[i] and i not in sure]
                if not drop:
                    break
                live = [i for i in live if i not in drop]
            allow = self.allowance(h, [x[i] - v0[i] for i in range(n)], wd)
            if qn == q:
                en = [x[i] - vq[i] for i in range(n)]
                bad = [i for i in range(n) if i not in live and
                       abs(vq[i] - v0[i] - h * (f[i] + sum(j[i][c] * en[c] for c in range(n) if en[c]))) * 4 > allow[i]]
                if not bad:
                    rates = [r[k] + sum(gx * en[c] for c, gx in g[k].items()) for k in range(len(self.flows))]
                    # the limiter belongs to the trial: what a stock at its floor cannot give does not move,
                    # and the state at the end is the state after the limiter
                    if self.limiter and self.shrink(h, v0, rates):
                        net = self.net(rates)
                        x = [v0[i] + h * net[i] for i in range(n)]
                    return (rates, x, wd)
                # a probe: the laws one quantum next to q, in the direction that the stock wants to go
                i = bad[0]
                way = -1 if res[i] > 0 else 1
                s = self.stocks[i]
                if s.floor is not None and q[i] + way < s.floor:
                    way = 1
                qp = list(q)
                qp[i] += way
                rp, _, wp = self.read(qp)
                fp = self.net(rp)
                if any(abs(h * (fp[k] - f[k] - j[k][i] * way * s.quantum)) > allow[k] for k in range(n)):
                    return None
                sure.add(i)
                continue
            vn = self.units(qn)
            rn, gn, wn = self.read(qn)
            if plain:
                gn = [{} for _ in gn]
            fn = self.net(rn)
            act = [vn[i] - vq[i] for i in range(n)]
            wide = [max(wd[i], wn[i]) for i in range(n)]
            allow = self.allowance(h, [vn[i] - v0[i] for i in range(n)], wide)
            if all(abs(h * (fn[i] - f[i] - sum(j[i][c] * act[c] for c in range(n) if act[c]))) <= allow[i] for i in range(n)):
                sure |= {i for i in range(n) if act[i] != 0}
            else:
                sure = set()
            e = [(x[i] - vn[i]) if i in sure else F(0) for i in range(n)]
            q, vq, r, g, wd = qn, vn, rn, gn, wide
        return None

    def error(self, ticks, got):
        """The worst ratio of the error of a step to its allowance.

        The error of a step is about half of the change of the net flow inside it, times the step. The
        net flow of a stock is what the stock moved for each second: in this step, and in the step
        before. After a change from outside there is no step before, and the laws give the net flow at
        the start."""
        n = len(self.stocks)
        h = F(ticks, SEC)
        v0 = self.units(self.q)
        move = [got[1][i] - v0[i] for i in range(n)]
        if self.before is None:
            was, hb = self.net(self.cache[0]), h
        else:
            was, hb = self.before
        allow = self.allowance(h, move, got[2])
        return max(h * h * abs(move[i] / h - was[i]) / (h + hb) / allow[i] for i in range(n))

    # --- one step -----------------------------------------------------
    def step(self, limit):
        """One committed step of at most `limit` ticks."""
        ticks = first = max(1, min(self.h, limit))
        while True:
            got = self.trial(ticks)
            if got is None and self.gains:
                got = self.trial(ticks, plain=True)
            worst = self.error(ticks, got) if got is not None else None
            if (got is not None and worst <= 1) or ticks == 1:
                break
            if got is None:
                ticks = max(1, ticks // 2)
            else:       # the error grows with the square of the step
                ticks = max(1, min(ticks // 2, ticks * 9 * isqrt(int(10000 / worst)) // 1000))
        h = F(ticks, SEC)
        if got is None:
            rates, worst = self.cache[0], F(1)      # one tick with the rates now: nothing shorter exists
        else:
            rates = got[0]
        amounts, before = [], list(self.q)
        for k, fl in enumerate(self.flows):
            s = self.stocks[fl.src if fl.src is not None else fl.dst]
            x = rates[k] * h / s.quantum + self.carry[k]
            m = round(x)                # to the nearest quantum: the carry is at most half a quantum
            amounts.append(m)
            self.carry[k] = x - m
        if self.limiter:
            self.limit(amounts)
        for k, fl in enumerate(self.flows):
            if fl.src is not None:
                self.q[fl.src] -= amounts[k]
            if fl.dst is not None:
                self.q[fl.dst] += amounts[k]
            self.moved[k] += amounts[k]
        self.t += ticks
        self.before = ([(self.q[i] - before[i]) * s.quantum / h for i, s in enumerate(self.stocks)], h)
        if not (ticks == first and first == limit and limit < self.h):
            # the next trial: longer by the root of the room that the error left, at most 4 times.
            # A step that only a stop made short does not change it.
            grow = 4000 if worst == 0 else min(4000, 900 * isqrt(int(10000 / worst)) // 100)
            self.h = max(1, ticks * max(grow, 500) // 1000)
        self.steps += 1
        self.cache = None
        for i in range(len(self.q)):
            if self.q[i] < self.low[i]:
                self.low[i] = self.q[i]
        return ticks

    def shrink(self, h, v0, rates):
        """The limiter on rates: a stock with a floor gives at most what it has in the step. Each outflow
        of such a stock gets smaller by the same part. True if a rate changed."""
        changed = False
        for _ in range(len(self.stocks) + 1):
            again = False
            for i, s in enumerate(self.stocks):
                if s.floor is None:
                    continue
                gain = sum(rates[k] for k, f in enumerate(self.flows) if f.dst == i and rates[k] > 0)
                gain += sum(-rates[k] for k, f in enumerate(self.flows) if f.src == i and rates[k] < 0)
                outs = [k for k, f in enumerate(self.flows) if (f.src == i and rates[k] > 0) or (f.dst == i and rates[k] < 0)]
                out = sum(abs(rates[k]) for k in outs)
                have = v0[i] - s.floor * s.quantum + h * gain
                if h * out <= have:
                    continue
                again = changed = True
                self.clipped += 1
                for k in outs:
                    rates[k] = rates[k] * have / (h * out)
            if not again:
                break
        return changed

    def limit(self, amounts):
        """A stock with a floor gives at most what it has. Each outflow gets smaller by the same part."""
        for _ in range(len(self.stocks) + 1):
            again = False
            for i, s in enumerate(self.stocks):
                if s.floor is None:
                    continue
                gain = sum(a for k, a in enumerate(amounts) if self.flows[k].dst == i and a > 0)
                gain += sum(-a for k, a in enumerate(amounts) if self.flows[k].src == i and a < 0)
                outs = [k for k, a in enumerate(amounts) if (self.flows[k].src == i and a > 0) or (self.flows[k].dst == i and a < 0)]
                out = sum(abs(amounts[k]) for k in outs)
                have = self.q[i] - s.floor + gain
                if out <= have:
                    continue
                again = True
                self.clipped += 1
                for k in outs:
                    part = abs(amounts[k]) * have // out
                    amounts[k] = part if amounts[k] > 0 else -part
                    self.carry[k] = F(0)
            if not again:
                return

    def run(self, until_s, events=()):
        """Runs to until_s seconds. events: (seconds, function of the world), in order."""
        end = int(F(until_s) * SEC)
        events = sorted(events, key=lambda e: e[0])
        while self.t < end:
            nxt = end
            for at, fn in events:
                a = int(F(at) * SEC)
                if a == self.t and not getattr(fn, "done", False):
                    fn(self)
                    fn.done = True
                    self.cache = None
                    self.before = None      # a change from outside: the step before says nothing now
                elif a > self.t:
                    nxt = min(nxt, a)
                    break
            self.step(nxt - self.t)

    def value(self, i):
        return float(self.q[i] * self.stocks[i].quantum)

    def check_books(self):
        """Nothing is lost: each stock is its start and the sum of what the flows moved."""
        for i, s in enumerate(self.stocks):
            x = s.start
            for k, fl in enumerate(self.flows):
                if fl.src == i:
                    x -= self.moved[k]
                if fl.dst == i:
                    x += self.moved[k]
            if x != self.q[i]:
                return False
        return True

    def below_floor(self):
        return [s.name for i, s in enumerate(self.stocks) if s.floor is not None and self.low[i] < s.floor]
