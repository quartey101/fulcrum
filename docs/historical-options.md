# Historical option prints

**Research question.** On a single observed contract, how does a hedge
policy selected from earlier trades compare with a fixed ten-share band?
The trades and quoted markets are historical. Trade direction, hedge
liquidity, dealer executions and P&L are simulated.

## Reproduce the sample

Use the public [Cboe DataShop Option Trades sample](https://datashop.cboe.com/option-trades).
This run used the January 7, 2026 AAPL file. The sample link may rotate.
Check the archive digest in [options.json](measurements/final-build/options.json)
before comparing results. Keep source data under the ignored data directory.

```sh
mkdir -p data
curl -fL https://datashop.cboe.com/download/sample/216 -o data/cboe.zip
python3 -B tools/options_history.py data/cboe.zip \
  --symbol AAPL --date 2026-01-07 --expiry 2026-01-09 \
  --strike 262.50 --right C --depth 100 --block-size 300
build/release/fulcrum study out/options/session.csv 10 2 0 call 262.50 2 0.04 0 0.20 \
  > out/options/continuous-ledger.csv
```

The last command is a continuous fixed-policy inspection run. The
walk-forward study resets inventory at every block boundary. It will not
reconcile to the continuous ledger. Use the unmodified trades CSV or the
sample ZIP with a single non-calculations trades file. The study writes
normalized tapes, selected policies and summary statistics to out/options.

## From prints to orders

1. Select the underlying, standard root, date, expiration, right and strike.
   Of 74,999 nonempty rows, 6,758 matched the contract.
2. Keep uncancelled auto-executions (condition 18 in the
   [Cboe trade condition table](https://datashop.cboe.com/documents/livevol_trade_condition_ids.xlsx)).
   This excluded 2,643 records. Another 66 lacked usable penny-grid,
   positive, two-sided markets or valid sizes.
3. Infer a buyer at the displayed offer and a seller at the bid. Exclude
   the 443 remaining ambiguous prints. This yielded 1,656 inferred buys
   and 1,950 inferred sells. Even an exact quote touch can misclassify a trade.
4. Sort the retained prints by exchange sequence and reject duplicate keys.
   For sequence n, first supply the underlying quote at key 2n, then an IOC
   customer order at 2n+1 with the observed trade size and price as its limit.
   The dealer can fill at a better price or decline the order. Displayed
   option quotes classify direction, and the model supplies dealer quotes.
5. The sample contains minutes and seconds without an hour. Freeze elapsed
   time at zero, disable delay and omit the interval policy. The contract
   uses two calendar days, a 4% annual rate, zero yield and 20% volatility.
   These are fixed assumptions. The European model approximates a listed
   equity option. Hedge depth is assumed to be 100 shares per side with
   a two-tick fee per share. Same-price depth updates retain simulated usage.

## Evaluation

The [shared walk-forward selector](../tools/walk_forward.py) ranks six
policies on four completed blocks by mean marked P&L less half each
block's maximum drawdown. It freezes the winner for the next two blocks
before sliding forward by two. At 300 prints per block, 12 complete blocks
give four folds and eight held-out blocks. Six trailing prints remain in
the continuous tape only.

| Held-out metric | Selected policy | Fixed band of 10 |
|---|---:|---:|
| Sum of marked block P&L | $58.87 | $48.05 |
| Worst drawdown within a block | $95.75 | $16.82 |

The [first two held-out blocks](measurements/final-build/options-heldout.csv)
used no hedge. The second of those blocks had the largest drawdown.
The extra $10.81 in aggregate marked P&L came with $78.93 more worst-block
drawdown. Differences use unrounded figures. One day, one contract,
quote-based inference, inventory resets and no queue model limit the result.
This experiment cannot establish a trading edge.
