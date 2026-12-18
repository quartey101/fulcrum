# Independent replay specification

Run `python3 -B tests/reference_check.py build/release/fulcrum`. The Python
model consumes only the input tape and configuration. It represents the two
stock queues as available quantities and the single standing option quote on
each side as a price. It values discounted spot and strike with the standard
library normal distribution. It never consumes C++ fills, Greeks or marks.
The check reads the engine output separately and compares every column in
order, reporting the first disagreement. For the default policy,
`python3 tests/reference_backtest.py examples/session.csv` prints the ledger.
Use the Config object for custom contracts, quote sizes, schedules and limits.

## Interpretations used in addition to the written study

- Use the maker's sign for all fills. A customer's nonmarketable limit expires.
  A hedge attempt means an approved IOC submitted against displayed depth.
  An absent contra side, stale intention or rejection creates no order.
  Delay starts at the decision. At the first due event clip to the lesser
  absolute size with the same sign or discard on reversal. Do not reschedule
  on that event. A liquidity gap cancels pending intent and retains the last mark.
- Full stock rows reset both quantities. Consecutive top updates with unchanged
  price on a side subtract already consumed volume, floored at zero.
  A full row or price move clears that side's consumption history.
- Round the delta target to nearest with ties away from zero. At most the
  first eligible input in each time bucket gets a scheduled decision. Initial
  variance is 0.000001. Each refreshed midpoint retains 94% and adds 6% of
  squared log return. Adaptive width is 0.01 divided by the square root of
  variance plus 1e-12, clipped to [1,30]. Cost width is half-spread plus
  share fee in ticks divided by ten. These conventions make the named CLI
  policies precise. A residual at the boundary is tolerated.
- Revalue the options at event time, including customer fills against prior
  quotes. Use the original stock decision midpoint for both hedge cost and
  reference notional. Fees change cash separately. Loss limits use strict
  improvement for above-limit orders. The drawdown halt is inclusive and sticky.
- Integers and text must match exactly. Floating fields compare the unrounded
  Python value to the six-place CSV with absolute tolerance 0.000000501
  (half a printed unit plus 1e-9 for different formula evaluation).
  This is a numerical check on valid tapes, not an independent test of
  the parser's complete invalid-input grammar.

The first check treated the undefined fill ratio as an integer and retained
the input label top. The ledger already reports ratios as floating values
and both kinds of stock input as stock. Python now serializes those fields
using the ledger conventions. No fill, cash or valuation rule changed.
