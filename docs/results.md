# Fulcrum engineering report

## What the experiments show

A wider hedge band cut the number of stock executions far more than it cut the number of shares traded. In the 419-event demonstration, the 10-share policy made **139 fewer trades** than immediate hedging but traded only **116 fewer shares**. It also carried more unhedged exposure. A cost model that charges per share will value these changes differently from one that charges per order.

| Band | Hedge fills | Shares traded | Event RMS delta, shares | Max drawdown | End marked P&L |
|---|---:|---:|---:|---:|---:|
| Immediate | 189 | 2,959 | 0.30 | $1.80 | $230.90 |
| 10 shares | 50 | 2,843 | 2.19 | $4.55 | $234.71 |
| 30 shares | 48 | 2,843 | 3.91 | $3.58 | $240.76 |
| Unhedged | 0 | 0 | 111.68 | $139.40 | $157.97 |

All four paths filled 48 option contracts. Random customer directions, no queue competition and a fixed half-spread make this an execution exercise. The demonstration includes stock spreads and leaves inventory marked. It excludes fees and financing. Its results cannot establish profitability. The separate 24-session table shows why a single path is a poor guide to the spread of outcomes.

## Module-by-module implementation

| Module | Implementation and verification |
|---|---|
| 1. Limit order book | A bounded price trie, index-linked FIFO queues and a fixed ID table in book.cpp. A separate reference matcher checks randomized operations. |
| 2. Matching | Resting-price executions, partial fills, cancellation, replacement, IOC, FOK, post-only and trade-triggered stops. Venue reports preserve the order of events. |
| 3. Market data | itch.cpp normalizes seven message types and reconstructs displayed depth in preallocated storage. feed.py reads paired LOBSTER files. The simulator can distinguish unavailable quotes and unequal depth. |
| 4. Replay | tape.cpp and replay.cpp order events by timestamp and sequence, reject duplicate keys and measure volume and order fill rates, stock slippage and option slippage against fair value. |
| 5. Pricing | Analytical European options, implied volatility and European and American trees in C++. QuantLib provides an independent European reference. |
| 6. Greeks and volatility | Five analytical sensitivities, numerical checks and a synthetic surface built by interpolating total variance inside a grid. |
| 7. Monte Carlo | Seeded European and arithmetic Asian simulations with configurable workers and antithetic pairs. Repeated runs compare errors at equal payoff counts. |
| 8. Portfolio state | Multi-instrument positions, cash, fees, realized and unrealized marks, open orders and per-trade records. See examples/portfolio.txt. |
| 9. Portfolio risk | Factor exposures and sensitivities in C++. The Python study compares empirical, Gaussian and simulated loss distributions. |
| 10. Incremental valuation | Factor-dependent repricing checked against full recomputation. The comparison has 80 rows over portfolio sizes, factor counts and repeats. |
| 11. Stress | Repriced single-stock scenarios in the replay plus joint market shocks and correlation sensitivity in the portfolio study. |
| 12. Hedging | Fixed, volatility-sensitive, cost-sensitive and scheduled hedges plus unhedged controls. A separate two-leg example hedges gamma and delta through simulated fills. |
| 13. Learned pricing | C++ ridge regression for European prices and deltas. A PyTorch experiment compares Asian price estimates to polynomial and linear baselines. |
| 14. Backtesting | Paired synthetic tapes, finite liquidity, delay and fee experiments. An independent Python strategy, valuation and ledger predict every column from the tape. |
| 15. Pre-trade controls | Quantity, price, position and exposure checks, order-rate controls, rejection reasons, risk stops and a manual stop in the portfolio simulator. |
| 16. Performance | Google Benchmark workloads, wall-clock percentiles, data structure and concurrency experiments, and full versus cached repricing. |
| 17. Interface | C++ command line plus a local HTML dashboard with playback, chart inspection, policy selection, filtered ledgers and CSV exports. |

The simple single-option replay and the multi-asset portfolio runner are separate programs within the same CLI. The research driver joins their results for inspection. Changing a dashboard selection displays an already calculated result. To run new inputs use the driver described in README.md.

## Independent checks

- **Pricing.** Across 144 European cases, the maximum absolute difference from QuantLib was about $3.20 × 10⁻¹⁴ per share. The grid varies spot, term, rate, yield, volatility and option right. The analytical check does not validate every American exercise decision.
- **Monte Carlo.** Across 30 seeds with 65,536 payoff evaluations per seed, plain sampling had RMSE 0.0446 and paired sampling 0.0371. The respective nominal 95% intervals covered the reference on 29 and 28 runs. Those counts are too small to establish general coverage.
- **Pricing approximations.** The European regression had price RMSE 0.00000230 on 4,096 held-out inputs. On 192 Asian tests the neural model had RMSE 0.1500 versus 0.1374 for the polynomial fit and violated three bounds. Its unguarded RMSE rose to 6.01 on 32 challenge inputs. Keep learned predictions out of quoting and risk decisions.
- **Hedge policies.** Seven policies × six regimes × 12 seeds produced 504 runs. This study includes a $0.005 fee per traded share and uses elapsed-time weights. In the normal regime, the volatility band increased RMS delta versus immediate hedging by 1.64 shares, with a paired 95% interval of approximately 1.40 to 1.88. Within a seed the tape is shared, though risk controls can change which orders fill.

## Historical risk inputs

The experiment uses [LOBSTER sample data](https://php.lobsterdata.com/info/DataSamples.php) for AAPL and MSFT on June 21, 2012. The driver samples both midpoints on the same minute grid and applies 389 paired returns to a hypothetical six-instrument portfolio. Only the shocks come from these stocks. The traded positions and option prices are simulated. The study package contains derived estimates and archive hashes. Original archives are excluded.

| One-minute loss model | 95% VaR | Expected shortfall |
|---|---:|---:|
| Historical full repricing | $21.35 | $32.73 |
| Historical linear | $21.35 | $32.74 |
| Gaussian linear | $23.23 | $28.85 |
| Monte Carlo full repricing | $23.08 | $28.83 |

The historical tail contains about 19.45 observations of probability mass. One day of shocks provides limited evidence about future extremes. A separate hypothetical divergence shock produced a $3,936.08 repriced loss. The approximation gave $3,931.85. That scenario has no assigned probability.

## Verification and boundaries

Release passed 66 tests. ASan/UBSan and TSan each passed 65. The process-wide allocation counter runs only without sanitizers. [Measurements and commands](measurements.md) include the two matching oracles, ITCH goldens, independent replay and latency distributions. The extended dashboard also passed its JavaScript tests with embedded research data. The manifest records dependency versions, seeds, input digests, compiler and source hashes. Rebuild instructions are in README.md.

The local benchmark process could not establish CPU affinity or reliably read clock frequency. Treat raw timings as diagnostics. Repricing a factor in a balanced 1,000-instrument portfolio with ten independent groups touches 100 dependent instruments. With one shared factor, all 1,000 need updating. This explains why the benefit depends on the portfolio, regardless of wall-clock measurements.

The delivered scope is a local research implementation of all 17 module areas. The broader roadmap includes extensions outside this build, such as production feed recovery, calibrated stochastic volatility, GPU kernels and live infrastructure. No market orders leave the machine. No production latency, regulatory compliance or investment performance is claimed.
