// Offline unit test of the renderer using a small in-memory view adapter.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const html = fs.readFileSync(process.argv[2], 'utf8');
const ids = [...html.matchAll(/ id="([^"]+)"/g)].map(m => m[1]);
const elements = Object.fromEntries(ids.map(id => [id, {style:{}, clientWidth: 980, clientHeight: 200, value:'', classList:{toggle(){}}, scrollIntoView(){}, setAttribute(k,v){ this[k]=v; }}]));
elements.bands.children = Array.from({length:4}, () => ({setAttribute(){}}));
elements.metric.value = 'pnl';
elements.metric.selectedOptions = [{text:'P&L'}];
elements.filter.value = 'all';
const document = {documentElement:{dataset:{}},querySelectorAll:()=>[],getElementById(id){assert.ok(elements[id], id);return elements[id];}};
const context = vm.createContext({document, window:{scrollTo(){}}});
const code = html.split('<script>')[1].split('</script>')[0];
vm.runInContext(code, context);
assert.match(elements.metrics.innerHTML, /Hedge fills/);
assert.match(elements.means.innerHTML, /Unhedged/);
assert.match(elements.compare.innerHTML, /10 shares/);
assert.match(elements.compare.innerHTML, /80\.00%/);
assert.match(elements.compare.innerHTML, /—/);
assert.match(elements.compare.innerHTML, /¢/);
const initial = elements.metrics.innerHTML;
context.choose(1);
assert.notEqual(initial, elements.metrics.innerHTML);
for (const key of ['delta','drawdown','stress','spot','pnl']) {
    elements.metric.value = key;
    elements.metric.onchange();
    assert.match(elements.chart.innerHTML, /polyline/);
    assert.doesNotMatch(elements.chart.innerHTML, /NaN|Infinity/);
}
elements.scrub.oninput({target:{value:'0'}});
assert.match(elements.snapshot.innerHTML, /Event 1 /);
elements.filter.value='risk';
elements.filter.onchange();
assert.match(elements.audit.innerHTML, /position/);
elements.next.onclick();
assert.match(elements.range.textContent, /^9/);
context.choose(3);
assert.equal(elements.baseline.hidden,false);
assert.equal(elements.chart.innerHTML.split('<polyline').length,3);
if (elements.tails.innerHTML) {
    context.tab(1);
    assert.match(elements.tails.innerHTML,/Monte Carlo/);
    elements.portfolioTime.value='0';
    context.positions();
    assert.match(elements.holdings.innerHTML,/Stock/);
    context.tab(2);
    assert.match(elements.convergence.innerHTML,/paired/);
    assert.doesNotMatch(elements.smile.innerHTML,/NaN/);
    context.tab(3);
    elements.regime.value='jump';
    context.regimes();
    assert.match(elements.results.innerHTML,/Volatility band/);
    context.tab(0);
}

context.resetView();
assert.equal(elements.playerTime.textContent, '02:59:00');
context.theme();
assert.equal(document.documentElement.dataset.theme,'dark');
context.theme();
context.activity(1);
assert.match(elements.totalFills.innerHTML,/Option fills by interval/);
assert.equal(elements.volume.textContent,'48 contracts');
context.tab(4);
assert.equal(elements.page0.hidden,true);
context.inspect(0);
assert.equal(elements.page0.hidden,false);
assert.equal(elements.playerTime.textContent,'00:00:00');
elements.search.value='ledger';
elements.search.oninput();
assert.equal(elements.tab0.hidden,true);
assert.equal(elements.tab4.hidden,false);
context.expandChart();
assert.equal(elements.expand['aria-pressed'],true);
context.resetView();
assert.equal(elements.expand['aria-pressed'],false);
let tick;
context.setInterval=fn=>{tick=fn;return 1};
context.clearInterval=()=>{tick=null};
context.playback();
tick();
assert.match(elements.eventNo.textContent,/Event 2 of 419/);
context.playback();
assert.equal(tick,null);
let download,body;
context.Blob=class { constructor([text]){body=text} };
context.URL={createObjectURL(){return 'local'},revokeObjectURL(){}};
context.setTimeout=fn=>fn();
context.clearTimeout=()=>{};
document.body={append(){}};
document.createElement=()=>({remove(){},click(){download=this.download}});
for(const i of elements.tails.innerHTML?[0,1,2,3,4,5]:[0,4,5]){
 context.tab(i);
 context.exportPage();
 assert.match(download,/^fulcrum-.*\.csv$/);
 assert.ok(body.split('\r\n').length>1);
}
assert.doesNotMatch(html,/__(STYLES|FONT|CHARTS|CONTROLS|RESEARCH_DATA)__/);

context.resetView();
assert.equal(elements.page5.hidden,false);
context.tab(0);
context.resetView();
assert.match(html,/data:image\/png;base64,iVBOR/);
assert.doesNotMatch(html,/__MARKET__/);
assert.match(elements.profit.innerHTML,/230\.90/);
assert.equal(elements.spot.textContent,'$101.47');
assert.equal(elements.volume.textContent,'2,959 shares');
assert.equal(elements.activityChart.innerHTML.split('<button').length,6);
context.selectInterval(0);
assert.match(elements.eventNo.textContent,/Event 83 of 419/);
context.selectInterval(4);
assert.equal(elements.playerTime.textContent,'02:59:00');
context.activity(1);
assert.equal(elements.volume.textContent,'48 contracts');
context.focusSpot();
assert.equal(elements.metric.value,'spot');
assert.equal(elements.expand['aria-pressed'],true);
context.choose(3);
context.activity(0);
assert.equal(elements.volume.textContent,'0 shares');
assert.doesNotMatch(elements.activityChart.innerHTML,/NaN|Infinity/);

// Exercise each view with the same test script for both report variants.
assert.doesNotMatch(html,/__PAGES__/);
const csvRows=()=>body.split('\r\n').slice(1);
const clean=ids=>ids.forEach(id=>assert.doesNotMatch(elements[id].innerHTML,/NaN|Infinity|undefined/,id));
if(elements.tails.innerHTML){
 context.tab(1);
 for(let i=0;i<20;i++){
  elements.portfolioTime.value=String(i);
  for(let j=0;j<3;j++){
   context.pick('riskMode',j);
   clean(['equity','riskCells','holdings','exposureMap','attribution']);
   assert.match(elements.equity.innerHTML,new RegExp('Event '+(i+1)+' ·'));
  }
  context.exportPage();
  assert.equal(csvRows().length,6);
  assert.ok(csvRows().every(row=>row.startsWith('"'+(i+1)+'",')));
 }
 elements.portfolioTime.value='0';context.positions();
 assert.equal(elements.riskCount.textContent,'0 open');
 assert.match(elements.equity.innerHTML,/100,000\.00/);
 context.resetView();
 assert.equal(elements.portfolioTime.value,'19');
 assert.equal(elements.page1.hidden,false);
 context.tab(2);
 for(const [i,days] of [30,60,90,120,180,270,365].entries()){
  context.pick('tenors',i);
  for(let j=0;j<17;j++){
   elements.strike.value=String(j);context.smile();
   clean(['smile','premium']);
   assert.match(elements.premium.innerHTML,new RegExp(days+' days'));
   assert.equal(elements.strikeValue.textContent,'$'+(80+2.5*j).toFixed(2));
  }
  context.exportPage();
  assert.equal(csvRows().length,17);
  assert.ok(csvRows().every(row=>row.startsWith('"'+days+'",')));
 }
 context.pick('samplers',1);
 assert.doesNotMatch(elements.convergence.innerHTML,/paired/);
 context.pick('samplers',2);
 assert.doesNotMatch(elements.convergence.innerHTML,/plain/);
 context.resetView();
 assert.equal(elements.maturity.value,'90');
 assert.equal(elements.strike.value,'8');
 context.tab(3);
 for(const [i,regime] of ['normal','volatile','jump','wide','thin','delayed'].entries()){
  context.pick('markets',i);
  for(const metric of ['turnover','fees','time_rms_delta','max_drawdown']){
   elements.studyMetric.value=metric;
   for(let j=0;j<7;j++){
    context.selectPolicy(j);
    clean(['studyPnl','studyBars','studySummary','results']);
    assert.equal(elements.studyBars.innerHTML.match(/aria-pressed="true"/g).length,1);
    assert.equal(elements.results.innerHTML.match(/class="active"/g).length,1);
   }
  }
  context.exportPage();
  assert.equal(csvRows().length,7);
  assert.ok(csvRows().every(row=>row.startsWith('"'+regime+'",')));
 }
 context.resetView();
 assert.equal(elements.regime.value,'normal');
 assert.equal(elements.studyMetric.value,'turnover');
}
context.tab(4);
for(const [band,code] of ['0','10','30','off'].entries()){
 context.choose(band);
 for(let j=0;j<3;j++){
  context.pick('filters',j);
  context.exportPage();
  assert.equal(download,'fulcrum-ledger-'+code+'-'+['all','fills','risk'][j]+'.csv');
  assert.equal(csvRows().length,vm.runInContext('filtered.length',context));
  if(j===0)assert.equal(csvRows().length,419);
  context.ledgerPage(999);
  assert.ok(elements.next.disabled);
  context.ledgerPage(-1);
  assert.ok(elements.prev.disabled);
  clean(['eventTrack','audit','eventSummary']);
 }
}
context.ledgerPage(0,0);
assert.match(elements.audit.innerHTML,/class="active"/);
context.tab(5);
for(let i=0;i<4;i++){
 context.pick('topics',i);
 assert.ok(elements.topicText.textContent.length>50);
 clean(['guideHero','guideFacts']);
 elements.guideAction.onclick();
 context.tab(5);
}
context.resetView();
assert.equal(elements.topicTitle.textContent,'Reading the replay');

context.tab(0);
context.resetView();
for(let i=0;i<4;i++){
 context.choose(i);
 for(let j=0;j<4;j++){
  if(j===i)continue;
  context.setReference(j);
  for(const metric of ['pnl','delta','stress','drawdown']){
   context.peakEvent(metric);
   const actual=vm.runInContext('at',context);
   const values=vm.runInContext('rows.map(row=>Math.abs(row[$("metric").value]))',context);
   assert.equal(actual,values.indexOf(Math.max(...values)));
   context.exportPair();
   assert.equal(csvRows().length,419);
   assert.ok(download.endsWith('-'+metric+'.csv'));
   clean(['chart','snapshot']);
  }
 }
}
context.focusSpot();
assert.equal(elements.pairLine.hidden,true);
assert.equal(elements.baseline.hidden,true);
