# Vantage · market microstructure in Fulcrum

The desk visualizes three distinct inputs. The embedded sample is a deterministic
simulation through the C++ exchange. Connect live follows a local exchange process.
Imported ITCH events describe observed displayed orders. None of these routes orders
to a broker. The options strategy report and this order stream have independent clocks.

## Open the workspace

With the [standard build](../README.md#run-the-experiment) complete, generate the report.

```sh
python3 tools/research.py --evidence examples/evidence
```

Open `out/research/Fulcrum.html` and choose **Vantage** in the left rail. The Fulcrum
wordmark takes you back. A direct entry is `out/research/Vantage.html`. Both files
include the font, Three.js, geometry and sample. A WebGL 2 browser with hardware
acceleration is recommended. Generating or reading the report requires no Blender
installation, npm or internet access.

For a live simulation, double-click [live.command](../vantage/live.command) on a Mac
with CMake, development tools and Python installed. Alternatively, from the
repository root after building the exchange, run the following.

```sh
python3 -B vantage/serve.py --open
```

Click **Connect live**. The loopback server starts a local exchange and a simulated
client quoting three independent symbols. After an initial burst, the generator submits
one batch of three orders approximately every 45 ms. The terminal shows the recording
path under `out/vantage`. End the simulation with Control-C. Recordings grow on disk
until stopped. Each launch creates a new session. Use **Open recording** to replay it.

### First experiment

1. The sample opens on simulated AAPL at event 340. A market buy takes 1,081 shares
   across four maker fills. Open **Inspect event** to see the individual executions.
2. Step back to 339. Compare the best ask and depth with event 340. Select a price
   in the depth list to inspect its displayed quantity before and after the event.
3. Choose **Market impact**. A hypothetical 100,000-share buy at 340 can take only
   2,191 shares. The post-trade ask and midpoint disappear. Your recorded book is
   unchanged. Try a smaller buy or a sell.
4. Use **Heatmap** for a price-by-time view. Drag to orbit in 3D, use the right
   button to pan, pinch or scroll to zoom, and select **Top** for an orthographic
   camera. Hover for details or click a column to pause and inspect. The fullscreen
   button fills the browser window if native fullscreen is denied.
5. Change the number of samples, event spacing, displayed levels, labels, trace and
   light strength in the settings dialog. Scrub or step through individual events
   even when the chart samples a wider interval. Live users can pause, step through
   buffered history and click the last-event control to catch up.

## What the marks mean

On the deck, time runs from left to right, price runs from front to back in the home
view, and height measures shares. The sample uses 100 ms per instrument event.
Irregular recordings use evenly spaced sequence numbers to retain simultaneous events.
The tooltip, timeline and playback use observed elapsed time. Height normalizes to
the current window. Check the labelled scale when comparing two windows.

| Mode | Encoding |
|---|---|
| Landscape | One teal bid or coral ask per sampled price and event, sized by displayed shares after the event. Gold markers show actual fills and the raised cream line tracks the quote midpoint. Marker elevation is independent of size. |
| Heatmap | Same sampled depth with flat cells. Brighter cells have more displayed volume relative to the window maximum. |
| Executions | Trades at their execution prices, grouped by event and price. Height is executed quantity, colour is aggressor side. Select a trade for the maker records and depth changes. |
| Market impact | Walk all displayed levels on the opposite side in price order for an immediate market order. Before and after use the same scale. VWAP is the quantity-weighted execution price rounded to a tick. Unfilled shares expire. No hidden supply, queue replenishment, fees, latency or subsequent price response is assumed. |
| Order flow | Aggressive buying and selling volume per event interval. The raised line maps signed book imbalance from −100% to +100% across the deck. |

The header uses all available displayed levels, independent of the visual level limit.
Depth imbalance is (bid shares − ask shares) / (bid shares + ask shares), with zero
for an empty book. A locked, crossed or incomplete quote has no midpoint or spread.
The rate counts instrument requests in the trailing second including rejected requests.
The timeline histogram aggregates executed shares. The depth sidebar lists four prices
per side. Very large trade windows cap visual instances and report the cap in the chart.
The underlying records and the per-event inspector retain all maker fills.

## Capture an existing exchange session

Use the usual TCP arguments and supply a new output path. Capture is opt-in.
The commands below run in separate terminals. Supply your own TCP client with the
[existing wire protocol](scale.md#3-loopback-exchange).

```sh
mkdir -p out/vantage
FULCRUM_VANTAGE=out/vantage/orders.ndjson build/release/fulcrum_exchange 9001 4 1 2 1
python3 -B vantage/serve.py --follow out/vantage/orders.ndjson --open
```

The observer starts after any journal recovery. Its initial state uses ordered
snapshots of the exchange books. Live orders are copied from the dispatcher after
each completed batch into a preallocated 65,536-entry single-producer, single-consumer
ring. Release/acquire indices publish data and return ownership. Worker threads
do no visualization I/O. The dispatcher adds a timestamp and copies spans. The
existing TCP server still performs its normal request and response I/O.

A separate thread applies each request to a private Book through the shared matching
implementation. It compares the entire reply with the actual exchange reply, records
individual maker fills, and recomputes only the affected price levels. Invalid symbol
requests have no instrument stream. Other rejects appear with status codes.
Only the observer writes NDJSON. The Python bridge tails complete lines in batches
and serves a read-only event stream on loopback. The browser coalesces updates
to animation frames, pools instanced geometries and skips idle renders.

**Backpressure.** A full ring terminates the capture at a verified prefix and emits an
overflow record. A failing writer or reply mismatch stops capture and logs an error to
stderr. Check stderr if a live feed stops advancing. The exchange keeps matching.
Graceful shutdown drains queued events. This optional observer is independent of the
[durable journal](recovery.md). It does not provide crash durability or lossless capture
at an unbounded input rate.

## Recording and historical replay

Each instrument starts at sequence 0 with a depth snapshot. Subsequent events have
locally consecutive sequence numbers and periodic full displayed-depth snapshots
every 64 events. A seek starts at the last checkpoint at or before the requested
window, then applies absolute depth changes. A quantity of zero removes that side and
price. Sequence order breaks time ties. Backward clock jumps are clamped during
playback. Initial prices use Fulcrum's 10,000 integer ticks per dollar. IDs are
decimal strings. The viewer rejects tick values outside JavaScript's safe integer
range. Keep actual financial values within normal currency ranges.

| Field | Meaning |
|---|---|
| s, n, t, tag | Instrument number, local event ordinal, microseconds, and original request tag or ITCH sequence |
| a, side | Buy 1, sell 2, cancel 3, modify 4, observed execution 5. Buy side +1, sell −1, unresolved 0 |
| id, p, q | Request ID, ticks or null for a market request, quantity |
| status, left, expired | Exchange result, quantity left on that ID, unexecuted quantity expired |
| fills | Lists of maker ID, execution ticks and quantity |
| d, snap | Lists of side, tick price and absolute displayed shares. A snapshot covers the whole instrument after that event. |

These snapshots reconstruct displayed liquidity. Exact FIFO recovery belongs to the
exchange journal. The browser retains roughly 4,096 recent events per instrument
during live use. When paused history falls out of that window, it reports the
eviction. Importing a completed file keeps its history in browser memory. For long
ITCH files select a manageable number of events. Connecting to a running bridge
reads the existing log before following fresh entries.

```sh
build/release/fulcrum_vantage_itch tests/golden/demo.bin DEMO > out/demo.ndjson
build/release/fulcrum_vantage_itch data/day.itch AAPL 50000 > out/aapl.ndjson
```

Open a resulting NDJSON file using **Open recording**. The first command uses the
repository's small synthetic binary fixture. The second expects your length-prefixed,
uncompressed Nasdaq ITCH input from the beginning of a session. No licensed trading
feed is bundled. The converter uses ItchDecoder and Depth to apply adds, cancels,
deletes, replacements and executions. ITCH trade direction is inferred from the
resting order. Non-displayed trades outside the decoder's order messages are excluded.
The importer preserves the original feed ordinal, with time truncated to microseconds.

## Blender and browser assets

Open [vantage.blend](../vantage.blend) at frame 120, or play from frame 1. Its
702 columns use the same sample at events 224–340, every fourth event. The 27 fill
markers follow the intervening trades. The timeline reveals successive historical
slices over five seconds. The elevation of the mid-price curve is for legibility.
Perspective and orthographic cameras share a graphite deck. Linked meshes and
keyframes are generated procedurally with Blender Python.

[Perspective render](../vantage/renders/perspective.png) · [Orthographic render](../vantage/renders/orthographic.png)

Regenerate the checked-in sample and assets from the repository root with Blender
5.3.1 or a compatible Python API. These commands overwrite generated assets.

```sh
python3 -B vantage/feed.py
blender --background --factory-startup --python-exit-code 1 --python vantage/blender/build.py
npm --prefix vantage/web ci
npm --prefix vantage/web run bundle
python3 tools/research.py --evidence examples/evidence
```

On macOS the Blender executable is usually
`/Applications/Blender.app/Contents/MacOS/Blender`. The [GLB](../vantage/assets/desk.glb)
contains the reusable deck, edge and beveled unit mesh. It contains no market animation.
Three.js builds the changing bars, colour, grid, text projection, fills, lighting and
trajectory from the recording. The environment uses a WebGL 2 raster renderer and
the offline previews use Cycles. See the [Three.js license](../vantage/assets/THREE-LICENSE.txt)
and [font license](../tools/assets/OFL.txt).

## Measurements

Apple M1, macOS, Apple Clang 21, Release build with native tuning. These are local
measurements with normal OS scheduling. No isolated processor or fixed clock was used.

| Workload | Result |
|---|---|
| 12 paired runs of the sharded workload, capture disabled, one worker | Original 36.57 M requests/s, Vantage build 36.45 M |
| Same runs, two and four workers | 54.65 → 53.98 M and 58.65 → 64.47 M requests/s. Scheduler variability makes the apparent gains uncertain. |
| 49,152-request burst, one dispatcher, capture off / on | 31.74 / 29.60 M requests/s. Median cost 31.50 / 33.78 ns per request. About 7.2% more dispatcher time. |
| Burst including observer drain and shutdown | 64.23 ms median with capture. Roughly 765,000 recorded events/s over this burst. Sustained capture at the dispatcher rate would overflow the ring. |
| Peak resident memory of the C++ burst benchmark | 22,233,088 bytes, including books, observer, thread and buffers |
| Headless Chrome 159, Apple M1 Metal, 1440 × 945 | 60.0 FPS at both 30 and 72 time samples, 16.8 ms p95 frame interval, six draw calls. Browser-reported JS heap about 19.3 MB, excluding GPU and other browser memory. |
| Local live feed, 100 rendered updates | 14.56 ms median and 21.88 ms p95 from the dispatcher timestamp to a browser animation callback after WebGL submission. No measurement of physical display scanout. |

The [baseline comparison](measurements/vantage/baseline.csv) recompiles the original
exchange source at d788c0b and the current source with the same Book, dispatcher,
compiler flags and sharded workload. Each version runs 12 times in alternating order.
Each run reports the median of 35 timed 8,192-request batches for each worker count.
The [burst test](measurements/vantage/matching.csv) separately alternates nine pairs
after warmup with four symbols, 48 batches of 1,024 requests and mixed inserts,
amendments, market sells and cancellations. Each recorded run checks the output count.
These are in-process costs, excluding the TCP client. [Process memory](measurements/vantage/memory.txt)
is measured using macOS time.

The [browser benchmark](measurements/vantage/browser.json) forces a new recorded event
each frame. It measures 121 intervals after 30 warm-up frames in each configuration.
Live latency uses the same machine clock for a separate local simulated session
at roughly 22 batches/s. Frames can combine many events at higher rates. The result
does not estimate worst-case latency under overload.

## Verification

```sh
ctest --test-dir build/release --output-on-failure
node tests/report_test.cjs out/research/Fulcrum.html
npm --prefix vantage/web ci
node vantage/web/verify.cjs --bench
build/release/bench/fulcrum_vantage_bench
python3 bench/vantage_baseline.py
```

The browser test needs Chrome, Python and the built exchange and ITCH converter.
It launches a private, temporary local simulation, tests the five views, picking,
controls, impact, replay, file import, live synchronization and small-screen layout.
It saves screenshots and browser measurements under `out/vantage`. The baseline
script requires git history containing d788c0b. CTest additionally covers the replay
checkpoints, signed price changes, partial fills, rejects, 64-bit identifiers,
ring wraparound and reproduction of the sample.
