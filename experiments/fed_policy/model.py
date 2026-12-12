# Long-run model of PrimeChain monetary policy (exploratory, 2026-12-12).
#
# A toy economy in monthly steps over 200 years. Not engine code; every number below is an assumption,
# chosen to show how the Fed's levers behave, not to forecast.
#
# Chain side (our rules):
#   - main chain: alpha P per prime (parameter 1; 1 P = 1,000,000 micro-units), at the chain's pace;
#   - rings (rule A4): each open ring pays v per ring prime (parameter 17, 0.1 P), about one ring prime per
#     main prime per ring, so ring issuance follows the main chain's pace; v is fixed per ring when it opens.
#     A new ring also pays the backlog share (parameter 19, 10%) on all older main primes, recorded over a
#     year. 35% of ring issuance goes to holders of the main primes (R11). kappa rings open per year (25);
#   - the Fed tax (parameter 92, 5%) of each main reward goes to the Fed fund, which pays validators a fixed
#     real salary; above its target (2% of the money supply here) the tax pauses.
# Economy side (assumptions):
#   - quantity equation M * V = P * Y. P is the price level of goods in P units; the unit's value in outside
#     money is 1/P; inflation is the yearly growth of P. Real output Y grows with adoption (x50 over about
#     30 years), then 2% a year;
#   - the Fed cannot see Y. It sees P only through the banks' FX prices, with noise;
#   - main-chain miners: real income per prime (1 - tax) * alpha / P against a real cost per prime that
#     falls 3% a year. Below cost, miners leave and the chain slows; ring mining is not modelled.
# Fed votes (our rules): every quarter, on the last 12 months of FX prices; a change takes effect a quarter
# later (notice); one vote moves alpha by at most 25% (parameter 82); hard bounds on alpha and kappa.
import math, random, sys

def scenario(name):
    def Y(m):                                                   # real output paid in units
        y = m / 12
        b = 1 + 49 / (1 + math.exp(-(y - 15) / 3))
        b *= 1.02 ** max(0, y - 30)
        if name in ('recession', 'combined'):
            if 60 <= y < 62: b *= 1 - 0.15 * (y - 60) / 2       # output falls 15% over two years,
            elif y >= 62: b *= 0.85 + 0.15 * min(1, (y - 62) / 5)  # recovers over five
        return b
    def V(m):                                                   # velocity
        y = m / 12
        if name in ('velocity', 'combined') and y >= 100:
            return 5 * (1 - 0.3 * min(1, (y - 100) / 5))        # people hold money longer: -30% over 5 years
        return 5.0
    def cap(m):                                                 # protocol pace, primes per month
        y = m / 12
        c = 28000 * 30                                          # about today's testnet pace
        if name in ('speed', 'combined') and y >= 20: c *= 10   # a protocol upgrade: 10x faster at once
        if name == 'speed-steps' and y >= 20: c *= 10 ** min(1, (int(y) - 20) / 5 + 0.2)  # same, in 5 yearly steps
        return c
    return Y, V, cap

POLICIES = {
    'fixed':  'no votes: alpha 1 P, 10 rings a year',
    'alpha':  'alpha steers inflation; 10 rings a year',
    'split':  'alpha keeps main mining paid; kappa steers inflation',
    'split+': 'as split, and the Fed tax on ring issuance too',
}

def run(policy, scen, seed=1, years=200, pi_star=0.02, v=0.1, tax=0.05, step_max=0.25, noise=0.02,
        kappa_max=200, alpha_max=1000.0):
    tax_rings = policy == 'split+'
    rnd = random.Random(seed)
    Y, V, cap = scenario(scen)
    alpha, kappa, pending = 1.0, 10.0, None
    M = primes_total = backlog_left = fund = 0.0
    rings = 0
    pace = cap(0)
    hist, rows = [], []
    st = dict(pi=[], margin=[], slow=0, fund_short=0, holder_yield=[], ring_share=[])
    scale = cost0 = real_salary = None
    for m in range(years * 12):
        y = m / 12
        if m % 3 == 0 and pending is not None:                  # a vote takes effect after a quarter's notice
            alpha, kappa = pending; pending = None
        if m % 12 == 0 and m > 0:                               # the year's new rings
            new = int(round(kappa))
            backlog_left += new * 0.10 * v * primes_total
            rings += new
        primes = pace
        main = alpha * primes
        back = backlog_left / 12
        backlog_left -= back
        ring = rings * v * primes + back
        M += main + ring
        primes_total += primes
        P_raw = M * V(m) / Y(m)
        if m == 11: scale = 1 / P_raw
        P = P_raw * scale if m >= 11 else 1.0
        # the Fed fund
        if m == 11: real_salary = 0.01 * main * 12 / P          # validators: 1% of year-1 issuance, in real terms
        if m >= 11:
            if fund < 0.02 * M: fund += tax * (main + (ring if tax_rings else 0))
            pay = real_salary * P / 12
            if fund >= pay: fund -= pay
            else: st['fund_short'] += 1; fund = 0.0
        # main-chain miners
        income = (1 - tax) * alpha / P
        if m == 11: cost0 = income / 3                          # start: income three times cost
        cost = cost0 * 0.97 ** y if cost0 else None
        margin = income / cost if cost else 3.0
        pace += (cap(m) * min(1.0, margin) - pace) / 6           # miners leave below cost, come back above
        hist.append(P * math.exp(rnd.gauss(0, noise)))           # FX price seen by the Fed
        if m >= 12:
            st['margin'].append(margin)
            if margin < 1: st['slow'] += 1
        if m % 12 == 11:
            if rows:
                st['pi'].append(P / rows[-1]['P'] - 1)
                st['holder_yield'].append(0.35 * 12 * ring / max(M, 1e-9))
                st['ring_share'].append(ring / (main + ring))
            rows.append(dict(year=int(y) + 1, P=P, alpha=alpha, kappa=kappa, rings=rings, margin=margin,
                             pace=pace / cap(0), ring_share=ring / (main + ring), fund=fund / M))
        # votes, quarterly from year 3
        if m >= 24 and m % 3 == 2 and pending is None and policy != 'fixed':
            gap = hist[-1] / hist[-13] - 1 - pi_star             # measured inflation minus target
            a, k = alpha, kappa
            if policy == 'alpha':
                a = alpha * (1 + max(-step_max, min(step_max, -2.0 * gap)))
            if policy in ('split', 'split+'):
                # goal 1: alpha holds main mining at about 1.5x its cost, within the step limit
                want = 1.5 * cost * P / (1 - tax)
                a = alpha * max(1 - step_max, min(1 + step_max, want / alpha))
                # goal 3: kappa steers inflation. Ring money cannot be withdrawn, so new rings open in
                # proportion to those already open, and only while inflation is below target
                k = max(0.0, min(kappa_max, -2.0 * gap * max(rings, 10)))
            a = max(0.001, min(alpha_max, a))
            if abs(a / alpha - 1) > 0.005 or abs(k - kappa) >= 0.5:
                pending = (a, k)
    return rows, st

def summary(st):
    pi = st['pi'][4:]                                            # from year 6
    mean = sum(pi) / len(pi)
    sd = (sum((x - mean) ** 2 for x in pi) / len(pi)) ** 0.5
    off = sum(abs(x - 0.02) for x in pi) / len(pi)
    return dict(mean=mean, sd=sd, worst=max(pi, key=abs), off=off, min_margin=min(st['margin']),
                slow_years=st['slow'] / 12, fund_short=st['fund_short'] / 12,
                yield_=sum(st['holder_yield'][4:]) / len(st['holder_yield'][4:]),
                ring_share=sum(st['ring_share'][4:]) / len(st['ring_share'][4:]))

if __name__ == '__main__':
    scens = sys.argv[1:] or ['base', 'recession', 'velocity', 'speed', 'speed-steps', 'combined']
    print(f"{'scenario':<12}{'policy':<7}{'infl mean':>10}{'sd':>7}{'worst yr':>9}{'avg |gap|':>10}"
          f"{'min miner':>10}{'slow yrs':>9}{'no pay yrs':>11}{'holder yld':>11}{'ring share':>11}")
    for s in scens:
        for p in POLICIES:
            r = summary(run(p, s)[1])
            print(f"{s:<12}{p:<7}{100*r['mean']:>9.1f}%{100*r['sd']:>6.1f}%{100*r['worst']:>8.1f}%"
                  f"{100*r['off']:>9.1f}%{r['min_margin']:>9.2f}x{r['slow_years']:>9.1f}{r['fund_short']:>11.1f}"
                  f"{100*r['yield_']:>10.1f}%{100*r['ring_share']:>10.0f}%")
        print()
