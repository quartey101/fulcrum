const $ = (id) => document.getElementById(id);
const fmt = (n) => n.toLocaleString('en-US');
const price = (t) => (t == null ? '—' : '$' + (t / 10000).toFixed(t % 1 ? 5 : t % 100 ? 4 : 2));
const amount = (n) => fmt(n) + ' sh';
const themes = [
  'Book landscape',
  'Liquidity heatmap',
  'Trade executions',
  'Market impact',
  'Order flow',
];
const symbols = ['AAPL', 'MSFT', 'NVDA'];
let histories,
  historyView,
  index = 0,
  mode = 0,
  plot,
  dirty = true,
  stream,
  following = false,
  playing = false,
  wall = 0,
  startUs = 0,
  source = 'sample',
  framesPainted = 0;
const sideClass = (s) => (s > 0 ? 'buy' : s < 0 ? 'sell' : '');
const describe = (e) =>
  !e.n
    ? 'Snapshot'
    : e.status
      ? 'Rejected'
      : e.a === 5
        ? 'Execution'
        : e.a === 3
          ? 'Cancel'
          : e.a === 4
            ? 'Modify'
            : (e.p == null ? 'Market ' : 'Limit ') + (e.side === 1 ? 'buy' : 'sell');
const elapsed = (us) => (us / 1e6).toFixed(3) + ' s';
const eventTime = (n) => elapsed(historyView.at(n)?.us || 0);
function fail(e) {
  $('error').hidden = false;
  $('error').textContent = e.message || String(e);
}
function resetFeed() {
  stream?.close();
  stream = null;
  following = false;
  pause();
  $('error').hidden = true;
}
function parse(lines, live = false) {
  const table = new Map();
  for (const l of lines) {
    const e = JSON.parse(l);
    if (!table.has(e.s)) table.set(e.s, new Tape.History(live));
    table.get(e.s).push(e);
  }
  if (!table.size) throw Error('Empty recording');
  return table;
}
function load(table, kind) {
  histories = table;
  source = kind;
  $('symbol').innerHTML = [...table.keys()]
    .map(
      (s) =>
        '<option value="' + s + '">' + (kind === 'sample' ? symbols[s] : 'Symbol ' + s) + '</option>',
    )
    .join('');
  $('status').textContent =
    kind === 'sample'
      ? 'Simulated replay'
      : kind === 'live'
        ? 'Live exchange'
        : table.values().next().value.at(0)?.itch
          ? 'ITCH replay'
          : 'Recorded exchange';
  $('status').classList.toggle('streaming', kind === 'live');
  selectSymbol();
}
function selectSymbol() {
  pause();
  historyView = histories.get(+$('symbol').value);
  seek(source === 'sample' ? 340 : historyView.end);
  if (source === 'live' && stream) play();
}
function sample() {
  resetFeed();
  load(parse($('seed').textContent.trim().split('\n')), 'sample');
}
function seek(n) {
  index = Math.max(historyView.first, Math.min(historyView.end, n));
  dirty = true;
}
function pause() {
  following = false;
  playing = false;
  $('play').textContent = '▶';
  $('play').ariaLabel = 'Play';
}
function play() {
  if (playing || following) {
    pause();
    return;
  }
  if (index === historyView.end && stream) following = true;
  else {
    if (index === historyView.end) seek(historyView.first);
    playing = true;
    wall = performance.now();
    startUs = historyView.at(index).us;
  }
  $('play').textContent = 'Ⅱ';
  $('play').ariaLabel = 'Pause';
}
function clickEvent(n) {
  pause();
  seek(n);
}
function setMode(i) {
  mode = i;
  $('title').textContent = themes[i];
  [...$('modes').children].forEach((btn, j) => btn.classList.toggle('active', i === j));
  $('impact').hidden = i !== 3;
  plot?.view(i === 1);
  dirty = true;
}
function inspect(n, info) {
  clickEvent(n);
  const e = historyView.at(index);
  const before = historyView.window(Math.max(historyView.first, index - 1), index);
  const row = before.at(-1);
  const show = info?.p != null ? info.p : e.a === 3 ? e.d[0]?.[1] : e.p;
  const depthAt = (f) => [...f.bids, ...f.asks].find((l) => l[1] === show)?.[2] || 0;
  const level =
    show != null
      ? '<p>Displayed at ' +
        price(show) +
        '<br>' +
        (before.length === 2 ? fmt(depthAt(before[0])) + ' → ' : '') +
        amount(depthAt(row)) +
        '</p>'
      : '';
  const changed = (e.d || [])
    .filter(([, p]) => p !== show)
    .map(([s, p, q]) => {
      const old =
        before.length === 2
          ? (s === 1 ? before[0].bids : before[0].asks).find((l) => l[1] === p)?.[2] || 0
          : null;
      return (
        (s > 0 ? 'Bid ' : 'Ask ') + price(p) + ' · ' + (old == null ? '' : fmt(old) + ' → ') + amount(q)
      );
    })
    .join('<br>');
  const event = !e.n
    ? 'Initial book'
    : 'Order #' +
      e.id +
      (e.replacement ? ' → #' + e.replacement : '') +
      ' · Tag ' +
      e.tag +
      '<br>' +
      (e.a === 3 ? 'Cancellation' : amount(e.q) + ' · ' + (e.p == null ? 'Market' : price(e.p))) +
      '<br>' +
      ['Accepted', 'Invalid', 'Missing order', 'Capacity', 'Unknown symbol'][e.status] +
      ' · ' +
      fmt(e.left) +
      ' open · ' +
      fmt(e.expired) +
      ' expired';
  $('report').innerHTML =
    '<b>#' +
    index +
    ' · ' +
    describe(e) +
    ' · ' +
    eventTime(index) +
    '</b><br>' +
    event +
    (info ? '<p>' + info.kind + ' · ' + amount(info.q) + '</p>' : '') +
    level +
    (changed ? '<p>' + changed + '</p>' : '') +
    (e.fills?.length
      ? '<b>Maker fills</b><br>' +
        e.fills.map(([i, p, q]) => '#' + i + ' · ' + amount(q) + ' at ' + price(p)).join('<br>')
      : '') +
    '<p>Best bid ' +
    price(row.bid) +
    ' · Best ask ' +
    price(row.ask) +
    '</p>';
  (document.fullscreenElement || document.body).append($('info'));
  $('info').showModal();
}
function ladder(f) {
  const max = Math.max(
    1,
    ...f.asks
      .slice(0, 4)
      .concat(f.bids.slice(0, 4))
      .map((l) => l[2]),
  );
  function side(entries) {
    return entries
      .map((l) => {
        if (!l) return '<div></div>';
        const [s, p, q] = l,
          fill = (s === 1 ? '#27d9bb' : '#ff766a') + '25 ' + (100 * q) / max + '%, transparent 0';
        return (
          '<button data-price="' +
          p +
          '" class="' +
          sideClass(s) +
          '" style="background-image:linear-gradient(90deg,' +
          fill +
          ')">' +
          price(p) +
          '<span>' +
          fmt(q) +
          '</span></button>'
        );
      })
      .join('');
  }
  const take = (a) => Array.from({ length: 4 }, (_, i) => a[i]);
  $('ladder').innerHTML =
    side(take(f.asks).reverse()) +
    '<div id="gap">Spread &nbsp; ' +
    price(f.spread) +
    '</div>' +
    side(take(f.bids));
}
function streamList(e) {
  const items = [];
  for (let i = index; i >= Math.max(index - 11, historyView.first); i--) {
    const r = historyView.at(i);
    const what = r.fills?.length
      ? fmt(r.fills.reduce((q, l) => q + l[2], 0)) + ' filled'
      : !i
        ? ''
        : r.a === 3
          ? '#' + r.id
          : fmt(r.q) + ' sh';
    items.push(
      '<button data-n="' +
        i +
        '" class="' +
        (i === index ? 'selected' : '') +
        '"><span>#' +
        i +
        '</span><b class="' +
        sideClass(r.side) +
        '">' +
        describe(r) +
        '</b>' +
        what +
        '</button>',
    );
  }
  $('list').innerHTML = items.join('');
  $('seq').textContent = '#' + index;
  $('detail').textContent = !e.n
    ? 'Initial state'
    : describe(e) +
      ' #' +
      e.id +
      ' · ' +
      (e.a === 3 || e.p == null ? '' : price(e.p) + ' · ') +
      fmt(e.left) +
      ' open · ' +
      (e.fills.length + ' fills');
}
let bins = [],
  lastHistory,
  lastEnd;
function timeline() {
  const h = historyView,
    c = $('hist'),
    ctx = c.getContext('2d');
  const w = c.clientWidth;
  if (!w) return;
  const count = Math.max(2, Math.floor(w / 5));
  if (lastHistory !== h || lastEnd !== h.end || count !== bins.length) {
    bins = Array(count).fill(0);
    for (let i = 0; i < h.rows.length; i++) {
      const e = h.rows[i];
      for (const f of e.fills || []) bins[Math.floor((i * count) / h.rows.length)] += f[2];
    }
    lastHistory = h;
    lastEnd = h.end;
  }
  c.width = w * 2;
  c.height = 72;
  const progress = (index - h.first) / Math.max(1, h.end - h.first),
    max = Math.max(1, ...bins);
  bins.forEach((b, i) => {
    ctx.fillStyle = i / count <= progress ? '#dd9c47' : '#485561';
    ctx.fillRect((i * c.width) / count, 70, 6, -4 - (62 * b) / max);
  });
  Object.assign($('scrub'), { min: h.first, max: h.end, value: index });
  $('elapsed').textContent = eventTime(index);
  $('cursor').textContent = 'Event ' + fmt(index) + ' / ' + fmt(h.end);
}
function refresh() {
  const h = historyView,
    e = h.at(index);
  const stride = +$('stride').value,
    limit = +$('levels').value;
  let frames = h.window(Math.max(h.first, index - (+$('samples').value - 1) * stride), index, stride);
  const f = frames.at(-1);
  $('mid').textContent = price(f.mid);
  $('spread').textContent = price(f.spread);
  $('bid').textContent = fmt(f.b);
  $('ask').textContent = fmt(f.a);
  $('imb').textContent = (f.imbalance > 0 ? '+' : '') + (f.imbalance * 100).toFixed(1) + '%';
  let i = index;
  while (i >= h.first && i > 0 && h.at(i).us > e.us - 1e6) i--;
  $('rate').textContent = (i < h.first && h.first ? '≥' : '') + fmt(index - Math.max(0, i)) + '/s';
  const keys =
    mode === 4
      ? ['Buy fills', 'Sell fills', 'Imbalance']
      : mode === 2
        ? ['Buy fills', 'Sell fills', 'Mid-price']
        : ['Bids', 'Asks', 'Mid-price', 'Fills'];
  $('key').innerHTML = keys
    .map((k, j) =>
      (j === 2 && mode !== 4 && !$('trail').checked) || (j === 3 && mode === 3)
        ? ''
        : '<span><i style="background:' +
          ['var(--bid)', 'var(--ask)', '#fff3b8', '#ffad43'][j] +
          '"></i>' +
          k +
          '</span>',
    )
    .join('');
  if (mode === 3) {
    const qty = Math.min(1e8, Math.max(1, Math.round(+$('size').value || 1)));
    const { after, avg, left } = Tape.sweep(f, +$('side').value, qty);
    $('cost').textContent =
      fmt(qty - left) +
      ' filled · VWAP ' +
      (avg == null ? '—' : price(Math.round(avg))) +
      ' · Mid ' +
      price(f.mid) +
      ' → ' +
      price(after.mid);
    frames = [f, after];
  }
  $('footer').textContent =
    (source === 'sample'
      ? 'Simulated orders · Fulcrum C++ exchange'
      : h.at(0)?.itch
        ? 'Observed ITCH depth · Trade side inferred from resting order'
        : source === 'live'
          ? 'Local C++ exchange · ' + (following ? 'Following' : 'Paused history')
          : 'Captured C++ order stream') +
    '  /  ' +
    (mode === 3
      ? 'Hypothetical sweep of displayed depth only'
      : mode === 4
        ? 'Aggressor fills per ' + stride + ' events · Imbalance from −100% to +100%'
        : 'Every ' +
          stride +
          ' event' +
          (stride === 1 ? '' : 's') +
          ' · Up to ' +
          limit +
          ' levels per side') +
    '  /  Timeline bars show traded shares';
  ladder(f);
  streamList(e);
  timeline();
  plot?.update({ frames, mode, history: h, stride, limit });
  dirty = false;
}
function connect() {
  resetFeed();
  const channel = new EventSource('/events');
  stream = channel;
  let waiting = true;
  channel.onmessage = (msg) => {
    if (stream !== channel) return;
    try {
      const data = msg.data.trim().split('\n');
      if (waiting) {
        const table = parse(data, true);
        load(table, 'live');
        waiting = false;
        $('play').textContent = 'Ⅱ';
        $('play').ariaLabel = 'Pause';
      } else {
        for (const l of data) {
          const e = JSON.parse(l);
          if (e.error) throw Error(e.error);
          const h = histories.get(e.s);
          if (!h) {
            if (e.n !== 0) throw Error('Instrument appeared without initial depth');
            const fresh = new Tape.History(true);
            fresh.push(e);
            histories.set(e.s, fresh);
            $('symbol').add(new Option('Symbol ' + e.s, String(e.s)));
            continue;
          }
          h.push(e);
        }
        if (following) seek(historyView.end);
        else if (index < historyView.first) {
          pause();
          seek(historyView.first);
          fail(Error('Paused event left the live buffer. Open the saved log for full replay.'));
        } else if (!playing) timeline();
      }
    } catch (err) {
      disconnect();
      fail(err);
    }
  };
  function disconnect() {
    channel.close();
    stream = null;
    pause();
    $('status').textContent = 'Feed stopped';
    $('status').classList.remove('streaming');
  }
  channel.onerror = () => {
    disconnect();
    fail(Error('Live stream closed. Reconnect or open the recorded session.'));
  };
}
$('symbol').onchange = selectSymbol;
[...$('modes').children].forEach((b, i) => (b.onclick = () => setMode(i)));
$('angle').onclick = () => plot?.view(false);
$('top').onclick = () => plot?.view(true);
$('reset').onclick = () => plot?.view(mode === 1);
$('settings').onclick = () => $('options').showModal();
$('full').onclick = async () => {
  try {
    if (document.fullscreenElement) await document.exitFullscreen();
    else if ($('stage').classList.contains('max')) $('stage').classList.remove('max');
    else await $('stage').requestFullscreen();
  } catch (e) {
    $('stage').classList.add('max');
  }
};
document.addEventListener('keydown', (e) => {
  if (e.key === 'Escape' && !$('info').open) $('stage').classList.remove('max');
});
$('options').oninput = () => (dirty = true);
$('impact').oninput = () => (dirty = true);
$('first').onclick = () => clickEvent(historyView.first);
$('last').onclick = () => {
  clickEvent(historyView.end);
  if (stream) play();
};
$('prev').onclick = () => clickEvent(index - 1);
$('next').onclick = () => clickEvent(index + 1);
$('play').onclick = play;
$('scrub').oninput = (e) => clickEvent(+e.target.value);
$('speed').onchange = () => {
  if (playing) {
    pause();
    play();
  }
};
$('inspect').onclick = () => inspect(index);
$('list').onclick = (e) => {
  const b = e.target.closest('button');
  if (b) inspect(+b.dataset.n);
};
$('ladder').onclick = (e) => {
  const b = e.target.closest('button');
  if (b)
    inspect(index, {
      p: +b.dataset.price,
      kind: 'Displayed',
      q: Number(b.lastElementChild.textContent.replace(/\D/g, '')),
    });
};
$('back').onclick = () => {
  pause();
  if (parent !== window) parent.postMessage('vantage-close', '*');
  else location.href = 'Fulcrum.html';
};
$('sample').onclick = () => {
  sample();
  $('options').close();
};
$('load').onclick = () => $('file').click();
$('file').onchange = async (e) => {
  try {
    const file = e.target.files[0];
    if (!file) return;
    const table = parse((await file.text()).trim().split(/\r?\n/));
    resetFeed();
    load(table, 'recorded');
  } catch (err) {
    fail(err);
  } finally {
    e.target.value = '';
  }
};
$('live').hidden = !location.search.includes('stream') && !document.querySelector('meta[name=live]');
$('live').onclick = connect;
window.addEventListener('resize', () => (dirty = true));
function tick(now) {
  if (playing) {
    const target = startUs + Math.max(0, now - wall) * 1000 * parseFloat($('speed').value);
    let i = index;
    while (i < historyView.end && historyView.at(i + 1).us <= target) i++;
    if (index !== i) seek(i);
    if (i === historyView.end) {
      pause();
      if (stream) play();
    }
  }
  if (dirty) refresh();
  if (plot?.paint()) framesPainted++;
  requestAnimationFrame(tick);
}
sample();
setMode(0);
refresh();
createPlot($('plot'), (info) => inspect(info.n, info))
  .then((p) => {
    plot = p;
    dirty = true;
  })
  .catch((e) => fail(Error('3D unavailable · ' + e.message + ' · Enable WebGL 2 to view geometry.')));
requestAnimationFrame(tick);
