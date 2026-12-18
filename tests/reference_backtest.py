"""Independent single-quote market maker. Input is a customer and stock tape only."""
import csv
from dataclasses import dataclass
from math import ceil, exp, floor, log, pi, sqrt
from statistics import NormalDist

TICKS = 10_000
YEAR = 365 * 86400 * 10**9
normal = NormalDist()


@dataclass(frozen=True)
class Config:
    right: str = "call"
    strike: float = 100
    days: float = 30
    rate: float = .04
    dividend: float = 0
    volatility: float = .2
    multiplier: int = 100
    half_spread: int = 500
    quote_size: int = 1
    band: int = 0
    enabled: bool = True
    adaptive: bool = False
    cost_aware: bool = False
    interval: int = 0
    latency: int = 0
    share_fee: int = 0
    max_stress: float = 2500
    max_drawdown: float = 1000
    # tick, order size, position, notional in ticks
    options: tuple = (100, 5, 3, 10000 * TICKS)
    stock: tuple = (100, 500, 500, 50000 * TICKS)


def valuation(c, spot, t, sigma):
    if t <= 0 or sigma <= 0:
        raise ValueError("expired contract or invalid volatility")
    direction = 1 if c.right == "call" else -1
    prepaid = spot * exp(-c.dividend*t)
    discounted = c.strike * exp(-c.rate*t)
    width = sigma * sqrt(t)
    d = (log(prepaid / discounted) + .5 * width**2) / width
    exercise = normal.cdf(direction*(d-width))
    weight = normal.cdf(direction*d)
    premium = direction * (prepaid*weight - discounted*exercise)
    density = exp(-d*d/2) / sqrt(2*pi)
    return (premium, direction*exp(-c.dividend*t)*weight,
            prepaid*density/(spot**2*width), prepaid*density*sqrt(t)/100)


def tape(path):
    events = {}
    with open(path, newline="") as f:
        for i, row in enumerate(csv.reader(f)):
            if not row or row[0].startswith("#") or (i == 0 and row[0] == "time_ns"):
                continue
            key = tuple(map(int, row[:2]))
            if key in events or min(key) < 0:
                raise ValueError("invalid key")
            kind = row[2]
            numbers = list(map(int, row[3:]))
            if kind in ("buy", "sell") and len(numbers) == 4 and not numbers[3]:
                numbers.pop()
            if len(numbers) != (4 if kind in ("top", "unavailable") else 3):
                raise ValueError("invalid fields")
            events[key] = kind, numbers
    if not events:
        raise ValueError("empty input")
    for key in sorted(events):
        yield (*key, *events[key])


@dataclass
class Rates:
    volume: int = 0
    executed: int = 0
    count: int = 0
    complete: int = 0

    def order(self, requested, done):
        self.volume += requested
        self.executed += done
        self.count += 1
        self.complete += done == requested

    def rates(self):
        return (self.executed/self.volume, self.complete/self.count) if self.count else (-1., -1.)


class Market:
    def __init__(self):
        self.prices = {}
        self.raw = {}
        self.available = {}
        self.mid = None
        self.variance = .000001

    def observe(self, kind, values):
        if kind == "unavailable":
            if any(values):
                raise ValueError("invalid outage")
            self.prices.clear()
            self.raw.clear()
            self.available.clear()
            return
        bid, ask, *sizes = values
        if bid <= 0 or bid >= ask or min(sizes) <= 0:
            raise ValueError("invalid stock update")
        # Key by taker direction. A positive execution pays the ask.
        for direction, price, size in [(-1, bid, sizes[0]), (1, ask, sizes[-1])]:
            used = 0
            if kind == "top" and self.prices.get(direction) == price and self.raw:
                used = self.raw[direction] - self.available[direction]
            self.available[direction] = max(0, size-used)
        self.prices = {-1: bid, 1: ask}
        self.raw = {-1: sizes[0], 1: sizes[-1]} if kind == "top" else {}
        new_mid = bid+ask
        if self.mid:
            self.variance = .94*self.variance + .06*log(new_mid/self.mid)**2
        self.mid = new_mid  # integer half-ticks


class Scheduler:
    def __init__(self):
        self.arrival = None
        self.next_window = 0

    def request(self, c, now, market, gap):
        if not c.enabled or not market.prices:
            self.arrival = None
            return None
        if self.arrival:
            due, order, ref = self.arrival
            if due > now:
                return None
            self.arrival = None
            if gap*order > 0:
                return min((gap, order), key=abs), ref
            return None
        if now < self.next_window:
            return None
        if c.interval:
            self.next_window = (now//c.interval+1)*c.interval
        width = c.band
        if c.adaptive:
            width = max(1, min(30, .01/sqrt(market.variance + 1e-12)))
        if c.cost_aware:
            width = ((market.prices[1]-market.prices[-1])/2 + c.share_fee)/10
        if abs(gap) > width:
            if not c.latency:
                return gap, market.mid
            self.arrival = now+c.latency, gap, market.mid
        return None


def backtest(path, c=Config()):
    market, scheduler = Market(), Scheduler()
    options, stock = Rates(), Rates()
    contracts = shares = cash = shortfall = notional = 0
    option_cost = peak = 0.
    halted = False
    quotes = {}
    for time, seq, kind, args in tape(path):
        dq = dp = expired = ds = sp = 0
        reasons = []
        if kind in ("buy", "sell"):
            limit, unused, qty = args
            if unused or qty <= 0 or limit < 0 or limit % c.options[0]:
                raise ValueError("invalid customer order")
            maker = -1 if kind == "buy" else 1
            if maker in quotes and (not limit or maker*(quotes[maker]-limit) >= 0):
                dq = maker*min(c.quote_size, qty)
                dp = quotes[maker]
                contracts += dq
                cash -= dp*dq*c.multiplier
            expired = qty-abs(dq)
            options.order(qty, abs(dq))
        elif kind in ("stock", "top", "unavailable"):
            if any(x % c.stock[0] for x in args[:2]):
                raise ValueError("off grid")
            market.observe(kind, args)
        else:
            raise ValueError(kind)
        if not market.mid:
            raise ValueError("missing initial quote")
        spot = market.mid/(2*TICKS)
        years = c.days/365 - time/YEAR
        fair, delta, gamma, vega = valuation(c, spot, years, c.volatility)
        option_cost += dq*c.multiplier*(dp/TICKS-fair)
        scenarios = [(s-spot, valuation(c, s, years, max(.000001, c.volatility+v))[0]-fair)
                     for s in (spot*.95, spot, spot*1.05) for v in (-.05, .05)]

        def loss(n, h):
            return max([0.] + [-h*x - n*c.multiplier*y for x, y in scenarios])

        def permitted(leg, signed, price):
            hedge = leg == "hedge"
            step, cap, position, amount = c.stock if hedge else c.options
            after = (contracts, shares+signed) if hedge else (contracts+signed, shares)
            if price <= 0 or price % step:
                reason = "grid"
            elif not signed or abs(signed) > cap:
                reason = "size"
            elif abs(after[int(hedge)]) > position:
                reason = "position"
            elif price*abs(signed)*(1 if hedge else c.multiplier) > amount:
                reason = "notional"
            elif loss(*after) > c.max_stress and loss(*after) >= loss(contracts, shares):
                reason = "stress"
            else:
                return True
            reasons.append(leg+"-"+reason)
            return False

        units = contracts*c.multiplier
        exposure = units*delta
        target = (-1 if exposure > 0 else 1)*floor(abs(exposure)+.5)
        order = scheduler.request(c, time, market, target-shares)
        if order:
            amount, reference = order
            side = 1 if amount > 0 else -1
            price = market.prices[side]
            if market.available[side] and permitted("hedge", amount, price):
                size = min(market.available[side], abs(amount))
                stock.order(abs(amount), size)
                market.available[side] -= size
                ds, sp = side*size, price
                shares += ds
                cash -= ds*sp + size*c.share_fee
                shortfall += ds*(2*sp-reference)
                notional += size*reference
        pnl = cash/TICKS + spot*shares + units*fair
        peak = max(peak, pnl)
        halted |= peak-pnl >= c.max_drawdown
        quotes = {}
        if not market.prices or halted:
            reasons.append("quotes-drawdown" if market.prices else "quotes-unavailable")
        else:
            step = c.options[0]
            for sign, label in ((1, "bid"), (-1, "ask")):
                ticks = sign*floor((sign*fair*TICKS-c.half_spread)/step)*step
                if permitted(label, sign*c.quote_size, ticks):
                    quotes[sign] = ticks
        hv, ho = stock.rates()
        ov, oo = options.rates()
        cost = shortfall/(2*TICKS)
        yield dict(time_ns=time, seq=seq, event="stock" if kind == "top" else kind, spot=spot, fair=fair, option_qty=dq,
                   option_ticks=dp, expired=expired, hedge_qty=ds, hedge_ticks=sp,
                   unhedged_qty=target-shares, bid_ticks=quotes.get(1, 0), ask_ticks=quotes.get(-1, 0),
                   contracts=contracts, shares=shares, cash_ticks=cash, delta=exposure+shares,
                   pnl=pnl, gamma=units*gamma, vega=units*vega, stress=loss(contracts, shares),
                   drawdown=peak-pnl, rejections="|".join(reasons), hedge_fill_rate=hv,
                   option_fill_rate=ov, hedge_full_rate=ho, option_full_rate=oo, hedge_slippage=cost,
                   slippage_per_share=cost/stock.executed if stock.executed else 0.,
                   slippage_bps=shortfall*10000/notional if notional else 0., option_slippage=option_cost)


if __name__ == "__main__":
    import sys
    rows = list(backtest(sys.argv[1]))
    writer = csv.DictWriter(sys.stdout, rows[0].keys(), lineterminator="\n")
    writer.writeheader()
    for row in rows:
        writer.writerow({k: f"{v:.6f}" if isinstance(v, float) else v for k, v in row.items()})
