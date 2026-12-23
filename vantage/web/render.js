// Blender supplies the reusable deck and bevel mesh. Only the matrices, colours
// and current hit-test records change as the playback window advances.
async function createPlot(host, onPick) {
  const T = V3,
    scene = new T.Scene(),
    deck = new T.Group();
  scene.add(deck);
  const renderer = new T.WebGLRenderer({
    alpha: true,
    antialias: true,
    powerPreference: 'high-performance',
  });
  host.append(renderer.domElement);
  const glb = Uint8Array.from(atob(platform), (c) => c.charCodeAt(0));
  const asset = await new T.GLTFLoader().parseAsync(glb.buffer, '');
  const unit = asset.scene.getObjectByName('Liquidity_unit');
  const geometry = unit.geometry;
  unit.removeFromParent();
  deck.add(asset.scene);
  const light = new T.DirectionalLight(0xffffff, 2.2);
  light.position.set(-6, 12, 7);
  scene.add(light, new T.HemisphereLight(0xe0f2ff, 0x61778e, 1.6));
  const camera3 = new T.PerspectiveCamera(34, 1, 0.1, 250);
  const camera2 = new T.OrthographicCamera(-10, 10, 8, -8, 0.1, 250);
  let camera = camera3,
    controls,
    dirty = true,
    labels = [],
    top = false,
    width = 1,
    height = 1;
  const tmp = new T.Object3D(),
    color = new T.Color(),
    v = new T.Vector3();
  const ray = new T.Raycaster(),
    pointer = new T.Vector2();
  let hover = null,
    down = null;
  const liquid = new T.MeshStandardMaterial({
    roughness: 0.49,
    metalness: 0.08,
    transparent: true,
    opacity: 0.86,
  });
  const solid = new T.MeshBasicMaterial();
  function pool(geo, material, max) {
    const mesh = new T.InstancedMesh(geo, material, max);
    mesh.frustumCulled = false;
    mesh.count = 0;
    mesh.instanceMatrix.setUsage(T.DynamicDrawUsage);
    mesh.userData.items = [];
    deck.add(mesh);
    return mesh;
  }
  const bars = pool(geometry, liquid, 72 * 96);
  const dots = pool(new T.SphereGeometry(1, 12, 8), solid, 8192);
  const beams = pool(new T.CylinderGeometry(1, 1, 1, 8), solid, 300);
  const pools = [bars, dots, beams];
  const up = new T.Vector3(0, 1, 0);
  function place(mesh, x, y, z, w, h, d, tint, info, dir) {
    if (mesh.count === mesh.instanceMatrix.count) return;
    tmp.position.set(x, y, z);
    tmp.scale.set(w, h, d);
    if (dir) tmp.quaternion.setFromUnitVectors(up, dir);
    else tmp.quaternion.identity();
    tmp.updateMatrix();
    mesh.setMatrixAt(mesh.count, tmp.matrix);
    mesh.setColorAt(mesh.count, tint);
    mesh.userData.items[mesh.count++] = info;
  }
  const white = new T.Color(0xfff3b8),
    yellow = new T.Color(0xffad43),
    gray = new T.Color(0x89a5b9);
  function beam(a, b, r, tint) {
    const dir = new T.Vector3().subVectors(b, a);
    const len = dir.length();
    if (!len) return;
    place(
      beams,
      (a.x + b.x) / 2,
      (a.y + b.y) / 2,
      (a.z + b.z) / 2,
      r,
      len,
      r,
      tint,
      null,
      dir.normalize(),
    );
  }
  // One dynamic line buffer for all floor divisions.
  const gridGeo = new T.BufferGeometry();
  const coords = new T.Float32BufferAttribute(new Float32Array(6 * 180), 3);
  gridGeo.setAttribute('position', coords);
  const grid = new T.LineSegments(
    gridGeo,
    new T.LineBasicMaterial({ color: 0x6a8296, opacity: 0.38, transparent: true }),
  );
  grid.frustumCulled = false;
  deck.add(grid);
  const highlight = new T.LineSegments(
    new T.EdgesGeometry(new T.BoxGeometry()),
    new T.LineBasicMaterial({ color: 0xfff7d9 }),
  );
  highlight.matrixAutoUpdate = false;
  highlight.visible = false;
  deck.add(highlight);
  function resize() {
    width = host.clientWidth;
    height = host.clientHeight;
    if (!width || !height) return;
    const aspect = width / height;
    renderer.setPixelRatio(Math.min(devicePixelRatio, 1.6));
    renderer.setSize(width, height, false);
    deck.scale.x = Math.max(1, Math.min(2, aspect / (top ? 1.4 : 1.82)));
    camera3.aspect = aspect;
    camera3.fov = (2 * Math.atan(Math.max(5.74, (10.9 * deck.scale.x) / aspect) / 32) * 180) / Math.PI;
    camera3.setViewOffset(width, height, 0, height * 0.132, width, height);
    const h = Math.max(6.3, (9 * deck.scale.x) / aspect);
    Object.assign(camera2, { left: -h * aspect, right: h * aspect, top: h, bottom: -h });
    camera2.updateProjectionMatrix();
    dirty = true;
  }
  function view(overhead) {
    top = overhead;
    controls?.dispose();
    camera = top ? camera2 : camera3;
    camera.zoom = 1;
    camera.up.set(0, top ? 0 : 1, top ? -1 : 0);
    if (top) camera.position.set(0, 28, 0);
    else camera.position.set(6.1, 20, 24);
    controls = new T.OrbitControls(camera, renderer.domElement);
    controls.enableRotate = !top;
    controls.maxPolarAngle = Math.PI * 0.485;
    controls.minDistance = 6;
    controls.maxDistance = 65;
    controls.minZoom = 0.45;
    controls.maxZoom = 6;
    controls.target.set(0, top ? 0 : 0.88, 0);
    controls.addEventListener('change', () => {
      dirty = true;
    });
    controls.update();
    resize();
    $('angle').classList.toggle('active', !top);
    $('top').classList.toggle('active', top);
  }
  view(false);
  new ResizeObserver(resize).observe(host);
  function label(text, x, y, z) {
    if (!$('axes').checked) return;
    const i = labels.length,
      el = $('labels').children[i] || document.createElement('span');
    if (!el.parentNode) $('labels').append(el);
    el.textContent = text;
    el.hidden = false;
    labels.push({ el, point: new T.Vector3(x, y, z) });
  }
  function update({ frames, mode, history, impact, stride, limit }) {
    const heat = mode === 1,
      trades = mode === 2,
      compare = mode === 3,
      flow = mode === 4;
    const end = frames.at(-1).event.n;
    const step = compare ? 1 : stride;
    const xs = compare ? 2 : frames.length,
      dx = 14 / xs;
    const x = (i) => -7 + (i + 0.5) * dx;
    const first = frames[0].event.n;
    const xpos = (n) => x((n - first) / step);
    const rows = frames.map((f) => [...f.bids.slice(0, limit), ...f.asks.slice(0, limit)]);
    const prints = [],
      groups = [];
    if (!compare)
      for (let start = first; start <= end; start += step) {
        let buy = 0,
          sell = 0;
        for (let k = Math.max(history.first, start - step + 1); k <= start; k++) {
          const e = history.at(k);
          for (const [, p, q] of e.fills || []) {
            if (k >= first) {
              const last = prints.at(-1);
              if (last && last[0] === k && last[1] === p) last[2] += q;
              else prints.push([k, p, q, e.side]);
            }
            if (e.side === 1) buy += q;
            else sell += q;
          }
        }
        groups.push([buy, sell]);
      }
    let max = 1,
      lo = Infinity,
      hi = -Infinity;
    function range(p) {
      lo = Math.min(p, lo);
      hi = Math.max(p, hi);
    }
    for (const list of rows)
      for (const [, p, q] of list) {
        range(p);
        max = Math.max(max, q);
      }
    for (const [, p] of prints) range(p);
    if (!Number.isFinite(lo)) {
      lo = 0;
      hi = 100;
    }
    const ticks = [...new Set(rows.flat().map((v) => v[1]))].sort((a, b) => a - b);
    let spacing = Infinity;
    for (let i = 1; i < ticks.length; i++) spacing = Math.min(spacing, ticks[i] - ticks[i - 1]);
    if (!isFinite(spacing)) spacing = 100;
    const center = lo + (hi - lo) / 2;
    const span = Math.max(hi - lo + spacing, spacing * 4);
    const z = (p) => ((center - p) * 10) / span;
    const dz = (10 * spacing) / span;
    if (trades) max = prints.reduce((a, l) => Math.max(a, l[2]), 1);
    if (flow) max = Math.max(1, ...groups.flat());
    max = Math.ceil(max / 10 ** Math.floor(Math.log10(max))) * 10 ** Math.floor(Math.log10(max));
    for (const mesh of pools) {
      mesh.count = 0;
      mesh.userData.items.length = 0;
    }
    labels = [];
    let j = 0;
    function rule(x1, z1, x2, z2) {
      coords.setXYZ(j++, x1, 0, z1);
      coords.setXYZ(j++, x2, 0, z2);
    }
    const columns = compare ? 2 : Math.min(72, xs);
    for (let i = 0; i <= columns; i++) rule(-7 + (14 * i) / columns, -5, -7 + (14 * i) / columns, 5);
    const divisions = flow ? 2 : Math.min(96, Math.round(span / spacing));
    for (let i = 0; i <= divisions; i++)
      rule(-7, -5 + (10 * i) / divisions, 7, -5 + (10 * i) / divisions);
    gridGeo.setDrawRange(0, j);
    coords.needsUpdate = true;
    if (!flow) {
      const marks = width > 580 ? 5 : 3;
      for (let i = 0; i < marks; i++) {
        const p = lo + Math.round(((hi - lo) * i) / (marks - 1) / spacing) * spacing;
        if (p <= hi && (hi > lo || !i)) label(price(p), 8.1, 0.06, z(p));
      }
    } else {
      label('Buy', 7.7, 0, 2.4);
      label('Sell', 7.7, 0, -2.4);
    }
    if (!heat) {
      beam(new T.Vector3(-7, 0, 5), new T.Vector3(-7, 3, 5), 0.014, gray);
      label(fmt(max) + ' sh', -7, 3.35, 5);
    }
    let prev = null;
    const col = (s, q) =>
      color
        .set(s > 0 ? 0x16ddba : 0xff6059)
        .multiplyScalar(heat ? 0.055 + (0.92 * q) / max : 0.52 + (0.38 * q) / max);
    function column(xx, zz, s, q, w, d, n, p, kind) {
      const h = heat ? 0.035 : (3 * q) / max;
      if (q) place(bars, xx, h / 2, zz, w, h, d, col(s, q), { n, p, s, q, kind });
    }
    for (let i = 0; i < xs; i++) {
      const f = frames[i],
        n = f.event.n,
        xx = x(i);
      if (i % Math.ceil(xs / (width > 540 ? 5 : 3)) === 0 || compare)
        label(
          compare
            ? i
              ? 'After'
              : 'Before'
            : source === 'sample'
              ? (f.event.t / 1e6).toFixed(1) + ' s'
              : '#' + n,
          xx,
          0.02,
          5.58,
        );
      if (flow) {
        const [buy, sell] = groups[i];
        column(xx, 2, 1, buy, dx * 0.78, 2.6, n, null, 'Buy fills');
        column(xx, -2, -1, sell, dx * 0.78, 2.6, n, null, 'Sell fills');
      } else if (!trades) {
        for (const [s, p, q] of rows[i])
          column(
            xx,
            z(p),
            s,
            q,
            compare ? 3.4 : dx * 0.81,
            dz * 0.8,
            n,
            p,
            (compare ? (i ? 'After · ' : 'Before · ') : '') + (s === 1 ? 'Bid' : 'Ask'),
          );
      }
      if (flow || ($('trail').checked && f.mid != null)) {
        const a = new T.Vector3(xx, heat ? 0.12 : 3.52, flow ? -f.imbalance * 5 : z(f.mid));
        if (prev) beam(prev, a, 0.026, white);
        if (!heat && (i % 6 === 0 || i === xs - 1)) beam(new T.Vector3(xx, 0, a.z), a, 0.007, gray);
        if (i === xs - 1) place(dots, xx, a.y, a.z, 0.08, 0.08, 0.08, white, null);
        prev = a;
      } else prev = null;
    }
    // Preserve the latest markers on extreme sweeps and disclose any visual cap.
    const printLimit = trades ? bars.instanceMatrix.count : dots.instanceMatrix.count - 1;
    if (!flow)
      for (const [n, p, q, s] of prints.slice(-printLimit)) {
        const xx = xpos(n),
          zz = z(p);
        if (trades)
          column(
            xx,
            zz,
            s,
            q,
            (dx / step) * 0.82,
            dz * 0.86,
            n,
            p,
            s === 1 ? 'Buy execution' : 'Sell execution',
          );
        else {
          const r = 0.049 + Math.min(0.105, Math.sqrt(q) * 0.0034);
          place(dots, xx, heat ? 0.22 : 3.22, zz, r, r, r, yellow, { n, p, s, q, kind: 'Fill' });
        }
      }
    for (let i = labels.length; i < $('labels').children.length; i++)
      $('labels').children[i].hidden = true;
    liquid.opacity = heat ? 1 : 0.86;
    light.intensity = +$('light').value * 0.022;
    for (const mesh of pools) {
      mesh.instanceMatrix.needsUpdate = true;
      if (mesh.instanceColor) mesh.instanceColor.needsUpdate = true;
      mesh.boundingSphere = null;
    }
    $('scale').textContent =
      (compare ? 'Scenario' : source === 'sample' ? 'Time' : 'Event #') +
      '  /  ' +
      (flow ? 'Side' : 'Price (USD)') +
      '  /  ' +
      (heat ? 'Intensity' : 'Height') +
      ' ≤ ' +
      fmt(max) +
      ' shares' +
      (!flow && prints.length > printLimit ? ' · Latest ' + fmt(printLimit) + ' prints' : '');
    show(null);
    dirty = true;
  }
  function show(hit) {
    highlight.visible = false;
    $('tip').hidden = true;
    if (hit) {
      const info = hit.object.userData.items[hit.instanceId];
      if (info) {
        hit.object.getMatrixAt(hit.instanceId, highlight.matrix);
        highlight.matrixWorldNeedsUpdate = true;
        highlight.visible = hit.object === bars;
        $('tip').innerHTML =
          '<b>' +
          info.kind +
          ' · ' +
          fmt(info.q) +
          ' sh</b><br>' +
          (info.p == null ? '' : price(info.p) + ' · ') +
          '#' +
          info.n +
          '<br>' +
          eventTime(info.n);
        $('tip').hidden = false;
        $('tip').style.left = Math.max(0, Math.min(width - $('tip').offsetWidth, hover.x + 12)) + 'px';
        $('tip').style.top = Math.max(0, Math.min(height - $('tip').offsetHeight, hover.y + 12)) + 'px';
      }
    }
    dirty = true;
  }
  function hitTest(e) {
    const r = host.getBoundingClientRect();
    hover = { x: e.clientX - r.left, y: e.clientY - r.top };
    pointer.set((hover.x / width) * 2 - 1, 1 - (hover.y / height) * 2);
    ray.setFromCamera(pointer, camera);
    return ray.intersectObjects([bars, dots], false).find((h) => h.object.userData.items[h.instanceId]);
  }
  host.addEventListener('pointermove', (e) => {
    if (!e.buttons) show(hitTest(e));
  });
  host.addEventListener('pointerleave', () => show(null));
  host.addEventListener('pointerdown', (e) => {
    down = [e.clientX, e.clientY];
  });
  host.addEventListener('pointerup', (e) => {
    if (!down || Math.hypot(e.clientX - down[0], e.clientY - down[1]) > 5) return;
    const hit = hitTest(e);
    if (hit) onPick(hit.object.userData.items[hit.instanceId]);
  });
  function paint(force = false) {
    if (!dirty && !force) return false;
    renderer.render(scene, camera);
    for (const { el, point } of labels) {
      v.copy(point).applyMatrix4(deck.matrixWorld).project(camera);
      el.style.left = ((v.x + 1) * width) / 2 + 'px';
      el.style.top = ((1 - v.y) * height) / 2 + 'px';
    }
    dirty = false;
    return true;
  }
  return {
    view,
    update,
    paint,
    get top() {
      return top;
    },
    get stats() {
      return renderer.info.render;
    },
  };
}
