// Source order, never client tags or wall-clock ordering, resolves ties.
const Tape = (() => {
  function validate(e) {
    if (e.n === 0) {
      const { s, n, snap, t, itch } = e;
      for (const k of Object.keys(e)) delete e[k];
      Object.assign(e, { s, n, snap, t, itch: itch === true });
    }
    if (e.error) throw Error('Capture interrupted · load a new session');
    const int = Number.isSafeInteger,
      nat = (v) => int(v) && v >= 0;
    const id = (v) => typeof v === 'string' && /^\d{1,20}$/.test(v);
    const validLevels = (a) =>
      Array.isArray(a) && a.every(([side, p, q]) => (side === 1 || side === -1) && int(p) && nat(q));
    if (
      !nat(e.n) ||
      !nat(e.s) ||
      e.s > 63 ||
      (e.snap && !validLevels(e.snap)) ||
      (e.n % 64 === 0 && !validLevels(e.snap)) ||
      (e.n &&
        (!nat(e.t) ||
          !id(e.id) ||
          !nat(e.a) ||
          !nat(e.status) ||
          !nat(e.tag) ||
          ![-1, 0, 1].includes(e.side) ||
          !(e.p === null || int(e.p)) ||
          !nat(e.q) ||
          (e.replacement != null && !id(e.replacement)) ||
          !nat(e.left) ||
          !nat(e.expired) ||
          !validLevels(e.d) ||
          !Array.isArray(e.fills) ||
          !e.fills.every(([i, p, q]) => id(i) && int(p) && nat(q))))
    )
      throw Error('Unsupported record or unsafe tick value');
  }
  class History {
    constructor(live = false) {
      this.rows = [];
      this.live = live;
      this.first = 0;
      this.start = null;
    }
    push(e) {
      validate(e);
      if (e.n !== this.first + this.rows.length) throw Error('Gap in event sequence');
      if (e.n && !this.rows.length) throw Error('Missing initial depth');
      if (!e.n && e.t === 0) this.start = 0;
      if (e.n && this.start === null) this.start = e.t;
      e.us = Math.max(this.rows.at(-1)?.us || 0, e.n ? e.t - this.start : 0);
      this.rows.push(e);
      if (this.live && this.rows.length > 4096 + 64) {
        this.rows.splice(0, 64);
        this.first += 64;
      }
    }
    get end() {
      return this.first + this.rows.length - 1;
    }
    at(n) {
      return this.rows[n - this.first];
    }
    // One checkpoint and at most 63 deltas precede the requested window.
    window(start, end, stride = 1) {
      const depth = new Map(),
        frames = [];
      const base = start - (start % 64);
      for (let i = base; i <= end; ++i) {
        const e = this.at(i);
        if (i === base) {
          for (const level of e.snap) depth.set(level[0] + '_' + level[1], level);
        } else {
          // A price can switch side in a single crossing replacement.
          for (const [s, p, q] of e.d) if (!q) depth.delete(s + '_' + p);
          for (const level of e.d) if (level[2]) depth.set(level[0] + '_' + level[1], level);
        }
        if (i >= start && (end - i) % stride === 0) frames.push(frame([...depth.values()], e));
      }
      return frames;
    }
  }
  function frame(levels, event) {
    const bids = levels.filter((l) => l[0] === 1).sort((a, b) => b[1] - a[1]);
    const asks = levels.filter((l) => l[0] === -1).sort((a, b) => a[1] - b[1]);
    const total = (list) => list.reduce((q, l) => q + l[2], 0);
    const bid = bids[0]?.[1],
      ask = asks[0]?.[1],
      both = bid != null && ask != null && bid < ask;
    const b = total(bids),
      a = total(asks);
    return {
      bids,
      asks,
      bid,
      ask,
      b,
      a,
      event,
      mid: both ? bid + (ask - bid) / 2 : null,
      spread: both ? ask - bid : null,
      imbalance: b + a ? (b - a) / (b + a) : 0,
    };
  }
  function sweep(before, side, qty) {
    let left = qty,
      cash = 0;
    const levels = (side === 1 ? before.asks : before.bids)
      .map(([s, p, q]) => {
        const take = Math.min(left, q);
        cash += p * take;
        left -= take;
        return [s, p, q - take];
      })
      .filter((l) => l[2]);
    const after = frame(levels.concat(side === 1 ? before.bids : before.asks), before.event);
    return { after, left, avg: qty > left ? cash / (qty - left) : null };
  }
  return { History, frame, sweep };
})();
if (typeof module !== 'undefined') module.exports = Tape;
