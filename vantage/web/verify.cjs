// Run from the repository root after generating the dashboard.
const { chromium } = require('playwright-core');
const { spawn, execFileSync } = require('node:child_process');
const fs = require('node:fs');
const assert = require('node:assert/strict');
const { pathToFileURL } = require('node:url');
const { once } = require('node:events');
const { resolve } = require('node:path');
const report = resolve('out/research/Fulcrum.html');
const out = 'out/vantage';
const bench = process.argv.includes('--bench');
fs.mkdirSync(out, { recursive: true });
async function run() {
  const server = spawn('python3', ['-u', 'vantage/serve.py', '--port', '0'], {
    stdio: ['ignore', 'pipe', 'inherit'],
  });
  let browser;
  try {
    const [url] = String((await once(server.stdout, 'data'))[0])
      .trim()
      .split(' ');
    browser = await chromium.launch({ channel: process.env.BROWSER_CHANNEL || 'chrome' });
    const p = await browser.newPage({ viewport: { width: 1440, height: 945 } });
    const errors = [];
    p.on('pageerror', (err) => errors.push(String(err)));
    p.setDefaultTimeout(10000);
    await p.goto(pathToFileURL(report).href);
    await p.click('#vantage');
    async function ready() {
      await p.locator('#studio').waitFor();
      const f = await (await p.$('#studio')).contentFrame();
      await f.waitForFunction(() => typeof framesPainted !== 'undefined' && framesPainted > 0);
      return f;
    }
    let f = await ready();
    const waitPaint = () =>
      f.evaluate(
        () => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(() => r(1)))),
      );
    await waitPaint();
    assert.equal(await f.textContent('#seq'), '#340');
    assert.equal(await f.textContent('#mid'), '$228.4250');
    assert.equal(await f.textContent('#bid'), '3,360');
    assert.equal(await f.textContent('#ask'), '2,191');
    await p.mouse.move(0, 0);
    await p.screenshot({ path: out + '/vantage.png' });
    const data = {
      browser: browser.version(),
      gpu: await f.evaluate(() => {
        const gl = document.querySelector('#plot canvas').getContext('webgl2');
        return gl.getParameter(gl.getExtension('WEBGL_debug_renderer_info').UNMASKED_RENDERER_WEBGL);
      }),
    };
    async function measure() {
      return await f.evaluate(async () => {
        const times = [];
        const before = framesPainted;
        for (let i = 0; i < 152; i++) {
          seek(i + 300);
          const t = await new Promise(requestAnimationFrame);
          if (i >= 30) times.push(t);
        }
        const deltas = times
          .slice(1)
          .map((v, i) => v - times[i])
          .sort((a, b) => a - b);
        return {
          frames: framesPainted - before,
          intervals: deltas.length,
          fps: (deltas.length * 1000) / (times.at(-1) - times[0]),
          frame_p95_ms: deltas[Math.floor(deltas.length * 0.95)],
          draws: plot.stats.calls,
          triangles: plot.stats.triangles,
          js_heap: performance.memory?.usedJSHeapSize,
        };
      });
    }
    if (bench) {
      data.normal = await measure();
      await f.evaluate(() => {
        $('samples').value = '72';
        $('stride').value = '2';
      });
      data.dense = await measure();
      await f.evaluate(() => {
        $('samples').value = '30';
        $('stride').value = '4';
        seek(340);
      });
    }
    await f.click('#top');
    await waitPaint();
    const area = await f.locator('#plot canvas').boundingBox();
    let found = 0;
    for (let i = 2; i < 9; i++) {
      await p.mouse.move(area.x + area.width * 0.512, area.y + (area.height * i) / 10);
      if (await f.isVisible('#tip')) {
        found = i;
        break;
      }
    }
    assert(found, 'No hover on bars');
    await p.mouse.click(area.x + area.width * 0.512, area.y + (area.height * found) / 10);
    await f.click('#info button');
    await f.locator('#scrub').evaluate((el) => {
      el.value = '340';
      el.dispatchEvent(new Event('input', { bubbles: true }));
    });
    await waitPaint();
    assert.equal(await f.textContent('#seq'), '#340');
    await f.click('#angle');
    await f.click('#full');
    await f.waitForFunction(() => !!document.fullscreenElement || document.querySelector('#stage.max'));
    await f.click('#full');
    for (let i = 0; i < 5; i++) {
      await f.locator('#modes button').nth(i).click();
      await waitPaint();
      assert(await f.evaluate(() => plot.stats.triangles > 0));
      if (i === 3) {
        await f.fill('#size', '100000');
        await waitPaint();
        assert.match(await f.textContent('#cost'), /2,191 filled/);
      }
      await p.screenshot({ path: out + '/mode' + i + '.png' });
    }
    await f.click('#first');
    await f.click('#next');
    await waitPaint();
    assert.equal(await f.textContent('#seq'), '#1');
    await f.click('#last');
    await f.click('#prev');
    await waitPaint();
    assert.equal(await f.textContent('#seq'), '#639');
    await f.click('#first');
    await f.selectOption('#speed', '10×');
    await f.click('#play');
    await f.waitForFunction(() => index > 4);
    await f.click('#play');
    await f.selectOption('#symbol', '1');
    await f.waitForFunction(() => historyView.at(1).s === 1);
    await f.locator('#ladder button').first().click();
    assert.match(await f.textContent('#report'), /Displayed/);
    await f.click('#info button');
    const file = out + '/demo.ndjson';
    fs.writeFileSync(
      file,
      execFileSync('build/release/fulcrum_vantage_itch', ['tests/golden/demo.bin', 'DEMO']),
    );
    await f.locator('#file').setInputFiles(file);
    await f.waitForFunction(() => source === 'recorded');
    assert.equal(await f.textContent('#status'), 'ITCH replay');
    await f.click('#back');
    await p.locator('#studio').waitFor({ state: 'detached' });
    await p.click('#tab1');
    assert(await p.isVisible('#page1'));
    await p.goto(url);
    f = await ready();
    await f.click('#live');
    await f.waitForFunction(() => source === 'live' && index > 100);
    await f.click('#play');
    const paused = await f.evaluate(() => index);
    await f.waitForFunction((n) => historyView.end > n + 3, paused);
    assert.equal(await f.evaluate(() => index), paused);
    await f.click('#last');
    if (bench) {
      data.latency = await f.evaluate(async () => {
        const samples = [];
        let last = framesPainted;
        const start = performance.now();
        while (samples.length < 100 && performance.now() - start < 14000) {
          await new Promise(requestAnimationFrame);
          if (last !== framesPainted) {
            last = framesPainted;
            samples.push(performance.timeOrigin + performance.now() - historyView.at(index).t / 1000);
          }
        }
        samples.sort((a, b) => a - b);
        return {
          count: samples.length,
          p50_ms: samples[50],
          p95_ms: samples[95],
          max_ms: samples.at(-1),
        };
      });
      assert.equal(data.latency.count, 100);
      fs.writeFileSync(out + '/browser.json', JSON.stringify(data, null, 2) + '\n');
      console.log(data);
    }
    await p.setViewportSize({ width: 390, height: 850 });
    await waitPaint();
    assert(await f.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
    assert.equal(await f.isVisible('#error'), false);
    assert.deepEqual(errors, []);
    console.log('Offline and live browser checks passed');
  } finally {
    server.kill('SIGINT');
    server.stdout.destroy();
    if (browser) await browser.close();
  }
}
run().catch((e) => {
  console.error(e);
  process.exitCode = 1;
});
