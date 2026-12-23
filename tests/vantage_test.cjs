const assert = require('node:assert/strict');
const { History, sweep, frame } = require('../vantage/web/tape.js');
const data = require('node:fs')
  .readFileSync(__dirname + '/../vantage/assets/sample.ndjson', 'utf8')
  .trim()
  .split('\n')
  .map(JSON.parse);
for (let s = 0; s < 3; s++) {
  const h = new History(),
    expected = new Map();
  for (const e of data.filter((e) => e.s === s)) {
    h.push(e);
    for (const [side, p, q] of e.d || []) {
      if (q) expected.set(p, side * q);
      else expected.delete(p);
    }
    const f = h.window(e.n, e.n)[0];
    assert.deepEqual(new Map([...f.bids, ...f.asks].map(([a, p, q]) => [p, q * a])), expected);
  }
  const all = h.window(0, h.end);
  for (const end of [640, 63, 124, 0, 340, 128, 64])
    assert.deepEqual(
      h.window(Math.max(0, end - 120), end, 4),
      all.filter((_, i) => i >= end - 120 && i <= end && (end - i) % 4 === 0),
    );
  assert.throws(() => h.push(data[3]), /Gap/);
}
const before = frame([
  [1, 99, 4],
  [-1, 101, 3],
  [-1, 102, 6],
]);
assert.deepEqual(sweep(before, 1, 5).after.asks, [[-1, 102, 4]]);
assert.equal(sweep(before, 1, 5).avg, 101.4);
assert.equal(sweep(before, -1, 7).left, 3);
assert.equal(before.a, 9);
const live = new History(true);
for (let n = 0; n <= 5500; n++) {
  const e = { ...data[3], n, t: n, d: [[1, 5, n]] };
  if (n % 64 === 0) e.snap = n ? e.d : [];
  live.push(e);
}
assert.equal(live.first % 64, 0);
assert(live.rows.length <= 4160);
assert.equal(live.window(live.first, 5500).at(-1).b, 5500);
assert.throws(() => new History().push({ s: 0, n: 0, snap: [[1, 2 ** 60, 1]] }));
