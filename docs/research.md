# Reproducing a study

## Input and ordering

The compact format uses six comma-separated fields. Use the exact header below or
omit it. Integers contain no thousands separators. Blank lines and lines
starting with # are ignored.

```csv
time_ns,seq,event,price_ticks,ask_ticks,qty
0,0,stock,999900,1000100,80
1000000000,1,buy,0,0,2
2000000000,2,sell,24000,0,1
```

- A tick is $0.0001. Both instruments default to a 100-tick price increment.
  A stock update replaces the external bid, ask and available size on each side.
- Buy and sell describe the customer's option order. A zero price is a market
  order. A positive price is an immediate-or-cancel limit. Ask must be zero.
- Sort order is nanoseconds then sequence. Duplicate keys fail before dispatch.
  The first event must supply the underlying. Time to expiry is measured from
  timestamp zero on a 365-day clock. End the tape before expiry.
- Each input sees only existing quotes. After processing it, the maker cancels
  the previous pair, marks inventory, attempts a stock hedge and posts quotes.
  The strategy cannot refill a single customer order by repeatedly requoting.
  An incomplete hedge can retry on the next event. A new stock update refreshes
  liquidity. Unchanged prices between stock updates do not replenish depth.

## Exchange data

The decoder follows the [Nasdaq TotalView-ITCH 5.0 specification](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHspecification.pdf).
Supply an uncompressed, single-session stream with a two-byte big-endian
length before each message, starting before the target symbol's first add.
The reader filters on stock locate after seeing the symbol. It consumes A/F
adds, E/C executions, X cancels, D deletes and U replacements. Other messages
are skipped. An execution with a separate print price reduces the original
displayed order. Historical adds never trigger simulated matches.

The default `itch` command emits a seven-column tape with separate depth on
each side. A `top` row holds the bid and ask prices followed by their respective
sizes. A transition to an unusable book emits `unavailable` with four zeros.
For customer orders in this format set the seventh column to zero.

```csv
time_ns,seq,event,price_ticks,ask_ticks,qty,ask_qty
0,2,top,999900,1000100,54,65
100,3,buy,0,0,1,0
200,4,unavailable,0,0,0,0
300,5,top,999800,1000100,42,17
```

The older `itch-legacy` output uses the smaller displayed size for both sides
and omits liquidity gaps. Avoid inserting orders into those gaps.
The sequence is the original frame number and time is nanoseconds since
midnight. Preserve the origin or explicitly rebase all events together.
Check the decoder exit status before using its streaming output.
The CSV adapter assumes a cent grid by default. Adjust Strategy.stock.tick
for instruments that trade on another grid.

The generated binary is a **synthetic** fixture. The reader has been tested
with constructed frames, without a licensed production session. It handles
displayed orders only. It has no network transport, packet recovery, auctions,
hidden orders or trade corrections. ITCH stock quotes alone supply no option
customer orders. Merge separately sourced option flow on the same clock to
study trading. The CLI buffers a tape and its replay report in memory, so
use bounded sessions for interactive work.

## Accounting and risk

Cash is in integer ticks. Positive filled quantities mean the maker bought.
A zero quote or fill price means none. Expired is the unfilled customer
quantity. Unhedged quantity is the signed remaining whole-share target.
Net delta includes stock. Portfolio gamma is per dollar and portfolio vega
is per volatility point. P&L in dollars equals cash plus stock at the midpoint
plus contracts times 100 times the model premium. Initial cash and inventory
are zero. Session-end inventory stays marked. Spreads are included, while
fees, borrow, financing, latency and competing option quotes are omitted.

The default 30-day $100 European call has a 4% continuously compounded rate,
zero dividend yield and 20% volatility. The maker quotes one contract per side
around fair value with a $0.05 half-spread rounded outward. It hedges whenever
the absolute whole-share target change exceeds the selected band. The stock
hedge is a marketable limit at the best displayed price.

| Limit | Stock | Option |
|---|---:|---:|
| Units per order | 500 | 5 |
| Absolute position | 500 | 3 |
| Order notional | $50,000 | $10,000 |

Both quotes and hedges pass the same pre-trade checks. Full revaluation crosses
stock moves of −5%, 0% and +5% with volatility bumps of ±5 percentage points
(floored at 0.000001). Stress is the largest loss versus the current mark across
these six scenarios, floored at zero. A proposed fill above $2,500 of stress
is rejected unless it strictly reduces existing stress. This is a scenario
limit and market moves can take an existing position through it. A $1,000
marked drawdown from the running peak including initial cash stops new quotes
for the session. Hedges remain subject to risk checks. Rejection labels
identify the leg and reason.

## Replay ledger extensions

Eight cumulative fields follow `rejections`. Every event carries the run
statistics through that event. The last row supplies the policy comparison.

| Column | Definition |
|---|---|
| hedge_fill_rate | Executed shares divided by shares submitted, summing absolute quantities |
| option_fill_rate | Customer contracts filled divided by filled plus expired contracts |
| hedge_full_rate | Fully filled hedge orders divided by submitted hedge orders |
| option_full_rate | Fully filled customer orders divided by customer orders |
| hedge_slippage | Signed dollars against the original stock decision midpoint |
| slippage_per_share | Hedge slippage divided by absolute executed shares, in dollars |
| slippage_bps | 10,000 times hedge slippage divided by gross executed quantity valued at decision midpoints |
| option_slippage | Signed maker dollars against the execution event's model fair value, including the contract multiplier |

A fill rate of −1 means zero attempts. The UI shows a dash. Every customer
order counts. Stock attempts count approved IOC orders reaching the book,
after any latency and revalidation. Pending, risk-blocked and canceled
intentions and empty contra sides create no submission. Partial executions
contribute volume but never full orders. For slippage, multiply the maker's
signed quantity by execution price minus reference. Positive means worse.
Stock totals accumulate twice the tick difference in signed 128-bit integers
to preserve half-ticks. Fees affect cash separately. Option fair value remains
unrounded. Per-share and basis-point costs are zero when no stock traded.
See [the Python specification](reference-backtest.md) for timing and edge cases.

## Hedge experiments

The default generator uses seed 165, 180 minute-by-minute stock updates and
60 customer orders. Each stock side moves in its own ITCH frame. A fixed
random walk and randomly directed customer orders make this a controlled
execution experiment. The customer model has no adverse selection. It may
systematically favor the market maker. Replications use seeds 166 through 189
by default. Use `--replications 0` to skip or an integer of at least two.
A custom tape runs only the four paired policies on the supplied session.

For each event the Python driver independently reconciles shares, contracts
and cash from fills. The band files contain full ledgers. `comparison.csv`
summarizes the main run and `replications.csv` records each additional run.
Turnover sums absolute traded shares. RMS delta equally weights each event
including intermediate quote changes. Standard deviation uses the sample
denominator. Policies may have different fills if a risk gate binds.

## Model validation

The analytical implementation uses [Black–Scholes–Merton Greeks](https://quantpie.co.uk/bsm_formula/bs_summary.php)
with continuous dividends. CLI theta is per year, vega and rho are per unit
change. IV uses bracket expansion and bisection inside discounted bounds.
Omitting the premium performs an analytical round trip. The
[binomial tree](https://lib.tsinghua.edu.cn/PDF/OptionMetricsshiyongzhinan.pdf#page=37)
uses reciprocal up and down factors and early exercise when enabled in C++.
Monte Carlo reports a sample standard error. The seed reproduces draws with
the same standard library. Floating-point results may differ across platforms.

The independent research model fits two ridge regressions to analytical
call values and deltas on a 32 by 16 Chebyshev grid. Its features are the
105 products of polynomial orders 0–14 and 0–6 in scaled log forward moneyness
and total volatility. The training grid makes the feature Gram matrix diagonal.
The penalty is 1e-9. Put predictions follow parity. The model rejects
absolute log forward moneyness divided by total volatility above 2.5 and
volatility times square root of time outside [0.04, 0.45].

`fulcrum_validate` refits locally and evaluates 4,096 separate seeded points
with a $100 strike. It fails above the configured error thresholds. The
holdout measures imitation of analytical values, with no claim of market
forecasting or speedup. The exchange always uses the analytical model.

## Performance protocol

Use a documented dedicated Linux host for published measurements. Record
CPU, kernel, compiler flags, governor and load. Pin to an available isolated
core, warm up, repeat runs, and compare equivalent workloads and builds.

```sh
taskset -c 2 ./build/release/bench/fulcrum_latency > build/latency.csv
taskset -c 2 ./build/release/bench/fulcrum_bench --benchmark_repetitions=5
perf stat -r 5 taskset -c 2 ./build/release/bench/fulcrum_latency
```

The latency tool warms up 10,000 iterations and times 100,000 individual operations or pairs
on a 4,096-level book. It reports p50, p95, p99, p99.9 and maximum wall-clock times
alongside an empty clock pair. Timer overhead remains in the samples.
The microbenchmarks use a separate queue-depth sweep, analytical pricing and
surrogate prediction. Keep training outside measurement. The [local macOS results](measurements.md) are unpinned diagnostics. They provide no production latency guarantee.


## Portfolio and external data

Use `examples/portfolio.txt` as a template. Declare market factors, instruments
and a risk policy before the opening cash balance in ticks. Factor and instrument
indices start at zero. Commands have a nanosecond timestamp and run in file order.
An order rests in the simulator until executed or canceled. An opposing flow
can trade with it. A market update changes the factor marks. A stop cancels open
orders and prevents fresh orders. The separate `examples/hedge.txt` uses
a second option and shares for a two-leg hedge. Each leg needs liquidity.

The LOBSTER adapter reads a paired message and book ZIP. It rebases timestamps
to the first observation and can pace delivery. Use a bounded sample for the
browser. Stock data alone produces no customer option fills. The default $100 strike and option notional gate can also reject quotes for stocks far above the strike.

```sh
python3 tools/feed.py /path/to/AAPL.zip --limit 10000 > build/sample.csv
./build/release/fulcrum replay build/sample.csv > build/historical-ledger.csv
```

The historical risk study independently samples midpoints on a shared minute
grid. Its output is separate from the stock tape and the synthetic hedge study.

## Using the dashboard

The play button restarts at event one after the last event. Scrub or click
the chart to inspect an event. The orange KPI, fill bars and stress statistics
summarize the entire path. Each orange bar covers one fifth of the elapsed session. Selecting a bar
moves the clock to the last event in that interval. The orange tick below
the stock price locates the current price between the session low and high.
The skyline is an illustration. No location is implied by it. Use the ledger to locate risk decisions and jump back to a chart point.

The portfolio event picker updates the position chart, equity, cash and holdings.
Loss estimates and joint shocks always refer to the end of that separate portfolio
session. Green bars indicate positive exposure and rose bars indicate negative
exposure. On the other pages, green identifies a selection, including the active
hedge policy, the selected strike and the current ledger interval.

Select a maturity and use the strike slider or the volatility plot to inspect a
premium per share. Select a market regime, measure and policy bar to compare
hedges. The ledger filter and hedge band control both the timeline and its table.
A timeline interval opens the page containing its first event and highlights
that row. The hedge band is shared between the dashboard and ledger. Reset
restores defaults on the current page. The play button opens the dashboard
replay from any view.

Export CSV saves the selected policy's full event history on the dashboard,
the chosen event's holdings on Portfolio risk, the current maturity's smile on
Pricing models, the chosen regime on Hedge studies, all filtered rows across
ledger pages on Event ledger, and validation statistics on Methodology.
