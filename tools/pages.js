// The offline evidence bundle is optional for custom replay tapes.
const ev=data.evidence;
const safe=s=>String(s).replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;').replaceAll('"','&quot;');
function table(id, headings, entries, active=-1){
 const row=(values,t,highlight=false)=>'<tr'+(highlight?' class="active"':'')+'>'+values.map(x=>'<'+t+'>'+safe(x)+'</'+t+'>').join('')+'</tr>';
 $(id).innerHTML='<table><thead>'+row(headings,'th')+'</thead><tbody>'+entries.map((x,i)=>row(x,'td',i===active)).join('')+'</tbody></table>';
}
function pills(id,labels,active){
 const el=$(id);
 if(!el.innerHTML)el.innerHTML=labels.map((label,i)=>'<button onclick="pick(\''+id+'\','+i+')">'+safe(label)+'</button>').join('');
 Array.from(el.children||[]).forEach((b,i)=>b.setAttribute('aria-pressed',i===active));
}
function choices(id,values,labels=values){
 $(id).innerHTML=values.map((v,i)=>'<option value="'+safe(v)+'">'+safe(labels[i])+'</option>').join('');
}
function highlight(id,glyph,label,value,note,anchor){
 $(id).innerHTML='<div class="row"><span class="badge">'+icon(glyph)+safe(label)+'</span><button class="circle" aria-label="View details" onclick="jump(\''+anchor+'\')">'+icon('arrow')+'</button></div><strong>'+safe(value)+'</strong><div class="bottomline">'+safe(note)+'</div>';
}
function readings(id,items){
 $(id).innerHTML=items.map(([k,v,tone])=>'<div><small>'+safe(k)+'</small><b class="'+(tone||'')+'">'+safe(v)+'</b></div>').join('');
}
const riskModes=['Market value','Delta','Gamma'],measures=['mark','delta','gamma'];
const regimesList=['normal','volatile','jump','wide','thin','delayed'];
const regimeLabels=['Normal','Volatile','Jump','Wide spread','Thin book','Delayed'];
const policyLabels=['Immediate','10 shares','30 shares','Volatility band','Cost threshold','5-minute schedule','Unhedged'];
const filterKeys=['all','fills','risk'],filterLabels=['All events','Fills only','Risk decisions'];
const methods=['All','Plain','Paired'];
const tenors=ev?[...new Set(ev.surface.map(p=>p.days))]:[];
let riskMeasure=0,sampler=0,policy=3,topic=0,ledgerDestinations=[];
function pick(id,i){
 switch(id){
  case 'riskMode':riskMeasure=i;positions();break;
  case 'tenors':$('maturity').value=tenors[i];smile();break;
  case 'samplers':sampler=i;convergence();break;
  case 'markets':$('regime').value=regimesList[i];regimes();break;
  case 'filters':$('filter').value=filterKeys[i];$('filter').onchange();break;
  case 'topics':topic=i;guide();break;
 }
}
function positions(){
 const e=ev.portfolio[+$('portfolioTime').value];
 const group=ev.positions.filter(p=>p.event===e.event);
 pills('riskMode',riskModes,riskMeasure);
 const label=p=>+p.strike?p.right+' $'+p.strike:'Stock';
 const values=group.map(p=>p.qty*p.multiplier*p[measures[riskMeasure]]);
 const max=Math.max(...values.map(Math.abs))||1;
 $('riskCaption').textContent='Event '+e.event+' · '+riskModes[riskMeasure];
 $('riskCount').textContent=group.filter(p=>+p.qty).length+' open';
 $('riskUnits').textContent=['USD','Share equivalents','Delta per $1 move'][riskMeasure];
 $('exposureMap').innerHTML=group.map((p,i)=>{
  const x=values[i],width=Math.abs(x)*50/max;
  return '<div><span><b>F'+(+p.factor+1)+'</b> '+safe(label(p))+'</span><span class="trackLine"><i class="'+(x>=0?'gain':'loss')+'" style="width:'+width+'%"></i></span><span>'+(riskMeasure?fmt(x):usd(x))+'</span></div>';
 }).join('');
 highlight('equity','shield','Portfolio equity',usd(+e.equity),'Event '+e.event+' · '+e.command+' · '+e.result,'positionPanel');
 readings('riskCells',[['Gross value',usd(+e.gross)],['Net value',usd(+e.net)],['Cash',usd(+e.cash_ticks/10000)]]);
 $('riskEvent').textContent='Event '+e.event+' · '+e.command+' · '+e.result;
 table('holdings',['Instrument','Factor','Units','Multiplier','Unit mark','Position value','Share delta','Gamma'],
 group.map(p=>[label(p),+p.factor+1,p.qty,p.multiplier,usd(+p.mark),
 usd(p.qty*p.multiplier*p.mark),fmt(p.qty*p.multiplier*p.delta),fmt(p.qty*p.multiplier*p.gamma)]));
 readings('attribution',[['Realized',usd(+e.realized)],['Unrealized',usd(+e.unrealized)],['Fees',usd(+e.fees)],['Executions',e.executions]]);
}
function smile(){
 const term=$('maturity').value;
 const a=ev.surface.filter(p=>p.days===term);
 pills('tenors',tenors.map(d=>d+'d'),tenors.indexOf(term));
 const index=+$('strike').value,q=a[index];
 const X=p=>51+(+p.strike-80)*12.1,Y=p=>145-(+p.volatility-.18)*1020;
 let s='<defs><linearGradient id="volWash" x2="0" y2="1"><stop stop-color="var(--chart)" stop-opacity=".25"/><stop offset="1" stop-color="var(--chart)" stop-opacity=".01"/></linearGradient></defs>';
 for(let v=18;v<=28;v+=2){
  const y=145-(v-18)*10.2;
  s+='<path d="M51 '+y+'H535" stroke="var(--divider)" stroke-dasharray="4 5"/><text x="8" y="'+(y+4)+'" fill="var(--muted)">'+v+'%</text>';
 }
 for(let k=80;k<=120;k+=10)s+='<text x="'+(51+(k-80)*12.1)+'" y="170" text-anchor="middle" fill="var(--muted)">$'+k+'</text>';
 const points=a.map(p=>X(p)+','+Y(p)).join(' ');
 s+='<polygon points="51,145 '+points+' 535,145" fill="url(#volWash)"/><polyline fill="none" stroke="var(--chart)" stroke-width="3" points="'+points+'"/>';
 for(const p of a)if(p.source==='synthetic')s+='<circle cx="'+X(p)+'" cy="'+Y(p)+'" r="4" fill="var(--blue)"/>';
 const x=X(q),y=Y(q),cx=Math.max(50,Math.min(510,x));
 s+='<path d="M'+x+' '+y+'V145" stroke="var(--green)" stroke-dasharray="3 3"/><circle cx="'+x+'" cy="'+y+'" r="6" stroke="var(--card)" stroke-width="2" fill="var(--green)"/><rect x="'+(cx-35)+'" y="'+(y-34)+'" width="70" height="24" rx="12" fill="var(--ink)"/><text x="'+cx+'" y="'+(y-17)+'" fill="var(--paper)" text-anchor="middle">'+fmt(+q.volatility*100)+'%</text>';
 $('smile').innerHTML=s;
 $('quoteLegend').textContent=a.some(p=>p.source==='synthetic')?'Blue dots · Generated quotes':'Interpolated maturity';
 $('strikeValue').textContent=usd(+q.strike);
 highlight('premium','cube','Call premium',usd(+q.call),term+' days · '+q.source+' · per share','validationPanel');
}
$('smile').onclick=e=>{
 const r=$('smile').getBoundingClientRect();
 $('strike').value=Math.min(16,Math.max(0,Math.round(((e.clientX-r.left)/r.width*560-51)/30.25)));
 smile();
};
function convergence(){
 pills('samplers',methods,sampler);
 table('convergence',['Paths','Sampling','Bias','RMSE','Coverage'],ev.convergence.filter(d=>!sampler||d.method===methods[sampler].toLowerCase()).map(d=>[fmt(+d.paths,0),d.method,fmt(+d.bias,4),fmt(+d.rmse,4),fmt(+d.coverage*100,1)+'%']));
}
function selectPolicy(i){policy=i;regimes()}
function regimes(){
 const regime=$('regime').value, index=regimesList.indexOf(regime);
 pills('markets',regimeLabels,index);
 const a=ev['hedge-summary'].filter(p=>p.regime===regime);
 const key=$('studyMetric').value,peak=Math.max(...a.map(p=>+p[key]))||1;
 const format=v=>key==='turnover'?fmt(v,0):key==='time_rms_delta'?fmt(v):usd(v);
 $('studyBars').innerHTML=a.map((p,i)=>{
  const value=format(+p[key]);
  return '<button onclick="selectPolicy('+i+')" aria-pressed="'+(policy===i)+'" title="'+policyLabels[i]+' · '+value+'"><span class="barVal">'+value+'</span><span class="colTrack"><i style="--level:'+100*p[key]/peak+'%;height:var(--level)"></i></span><span>'+['Immediate','10 shares','30 shares','Volatility','Cost','5 min','Unhedged'][i]+'</span></button>';
 }).join('');
 const p=a[policy];
 highlight('studyPnl','trend','Mean P&L',usd(+p.pnl),policyLabels[policy]+' · '+regimeLabels[index],'studyDetail');
 readings('studySummary',[['Shares traded',fmt(+p.turnover,0)],['Fees',usd(+p.fees)],['RMS delta',fmt(+p.time_rms_delta)]]);
 $('regimeName').textContent=regimeLabels[index]+' · 12 paths per policy';
 table('results',['Policy','RMS delta','RMS gamma','Shares traded','Fees','Max drawdown','Mean P&L','P&L std. dev.'],
 a.map((p,i)=>[policyLabels[i],fmt(+p.time_rms_delta),fmt(+p.time_rms_gamma),fmt(+p.turnover,0),usd(+p.fees),usd(+p.max_drawdown),usd(+p.pnl),usd(+p.pnl_sd)]),policy);
 $('tradeoff').textContent=policy===0?'Immediate hedging is the reference for the paired comparison. Select another bar to compare its time-weighted RMS delta.':policyLabels[policy]+' changed time-weighted RMS delta by '+fmt(+p.delta_change)+' ± '+fmt(+p.paired_ci_halfwidth)+' shares versus immediate hedging (paired 95% t interval).';
}
function ledgerPage(i,focus=-1){
 page=Math.min(Math.max(0,i),Math.max(0,Math.ceil(filtered.length/8)-1));
 drawLedger(focus);
}
function ledger(){
 const mode=$('filter').value;
 pills('filters',filterLabels,filterKeys.indexOf(mode));
 $('ledgerBand').value=String(selected);
 $('ledgerLabel').textContent=names[selected]+' · '+filterLabels[filterKeys.indexOf(mode)];
 filtered=rows.map((d,i)=>({d,i})).filter(({d})=>mode==='all'||(mode==='risk'?d.rejections:d.option_qty||d.hedge_qty));
 const n=24,end=duration();
 const counts=Array(n).fill(0);
 ledgerDestinations=Array(n).fill(-1);
 filtered.forEach(({i},j)=>{
  const k=Math.min(n-1,Math.floor(n*(end?elapsed(i)/end:i/rows.length)));
  if(counts[k]++===0)ledgerDestinations[k]=j;
 });
 const max=Math.max(1,...counts);
 $('eventTrack').innerHTML=counts.map((count,k)=>{
  const title=timeLabel(end*k/n)+' · '+count+' events';
  return '<button title="'+title+'" aria-label="'+title+'" '+(count?'':'disabled')+' onclick="ledgerPage(Math.floor(ledgerDestinations['+k+']/8),ledgerDestinations['+k+'])"><i style="height:'+count/max*100+'%"></i></button>';
 }).join('');
 $('period').textContent=timeLabel(end);
 highlight('eventSummary','list',filterLabels[filterKeys.indexOf(mode)],fmt(filtered.length,0),'of '+fmt(rows.length,0)+' events · '+names[selected],'ledgerTable');
 ledgerPage(0);
}
function drawLedger(focus){
 const start=page*8,end=Math.min(start+8,filtered.length);
 $('audit').innerHTML=filtered.slice(start,end).map(({d,i},j)=>'<tr class="'+(start+j===focus?'active':'')+'"><td><button onclick="inspect('+i+')">#'+(i+1)+'</button></td>'+
    [d.event,usd(d.spot),sign(d.option_qty),sign(d.hedge_qty),d.contracts,d.shares,fmt(d.delta),usd(d.pnl),d.rejections||'—'].map((v,k)=>(k===8&&d.rejections?'<td class="decision">':'<td>')+safe(v)+'</td>').join('')+'</tr>').join('')||'<tr><td colspan="10">No matching events for this hedge band.</td></tr>';
 $('range').textContent=filtered.length?(start+1)+'–'+end+' of '+filtered.length:'No matching events';
 $('prev').disabled=!page;$('next').disabled=end>=filtered.length;
 Array.from($('eventTrack').children||[]).forEach((button,k)=>{
  const j=ledgerDestinations[k],next=ledgerDestinations.slice(k+1).find(v=>v>=0)??filtered.length;
  button.setAttribute('aria-pressed',j>=0&&j<end&&next>start);
 });
}
choices('ledgerBand',names.map((_,i)=>i),names);
$('filter').onchange=ledger;
$('prev').onclick=()=>ledgerPage(page-1);$('next').onclick=()=>ledgerPage(page+1);
$('download').onclick=()=>saveRows(filtered.map(({d})=>d),'ledger-'+cases[selected].summary.band+'-'+$('filter').value);
function guide(){
 const topics=['Replay','Hedging','Pricing','Risk'];
 pills('topics',topics,topic);
 const notes=[
  ['Reading the replay','Select a policy and press play. The stock price, delta and open positions follow the selected event. The orange P&L card and activity bars summarize the entire session.',0,'View dashboard','list','Session events',fmt(rows.length,0),'Elapsed time · '+timeLabel(duration()),[['Hedge policies','4'],['Shares per contract','100'],['Playback at 1×','10 events/s']]],
  ['When a hedge trades','Immediate hedging acts on any change in the rounded share target. A 10-share band waits until the gap exceeds ten shares. Unhedged leaves the stock position alone.',ev?3:0,ev?'Compare studies':'Compare policies','trend','Hedge bands','0 · 10 · 30','Shares above the trading threshold',[['Stock order cap','500 shares'],['Option order cap','5 contracts'],['Option position cap','3 contracts']]],
  ['How quotes are priced','The replay uses analytical European option prices. A separate regression estimates price and delta. Its predictions never enter the quote or risk calculations.',ev?2:5,ev?'Explore models':'View validation','cube','Validation cases',fmt(+model.holdout,0),'Held out from training',[['Training cases',model.training],['Volatility','20%'],['Rate','4%']]],
  ['What the limits cover','The simulator reprices inventory across six combinations of spot and volatility changes. A proposal above the stress limit must strictly reduce existing risk. A drawdown stop prevents further quotes.',ev?1:4,ev?'Explore portfolio':'View decisions','shield','Stress limit','$2,500','Per proposed trade in the replay',[['Drawdown stop','$1,000'],['Stock shock','±5%'],['Volatility shock','±5 points']]]
 ];
 const [title,body,target,action,glyph,label,value,note,facts]=notes[topic];
 $('topicLabel').textContent=topics[topic]+' · '+(topic+1)+' of 4';
 $('topicTitle').textContent=title;
 $('topicText').textContent=body;
 $('guideAction').innerHTML=action+icon('arrow');
 $('guideAction').onclick=()=>{
  if(target===5){$('modelNote').open=true;jump('modelNote')}
  else {tab(target);if(topic===1&&!ev)jump('comparison')}
 };
 highlight('guideHero',glyph,label,value,note,'notes');
 readings('guideFacts',facts);
}
$('guideScene').style.backgroundImage='linear-gradient(transparent 30%,#101215cc),url("'+$('skyline').src+'")';
guide();
if(ev){
 const r=ev.risk;
 $('riskSource').textContent=(r.source==='synthetic'?'Synthetic factor returns':'LOBSTER sample shocks applied to a simulated portfolio')+' · '+r.observations+' observations · '+r.minutes+' minute horizon';
 $('confidence').textContent=fmt(r.confidence*100,0)+'% confidence';
 $('factorVol').textContent='Linear dollar volatility '+usd(+r.portfolio_dollar_vol);
 table('tails',['Loss model','VaR','Expected shortfall'],['historical','linear','gaussian','monte_carlo'].map((k,i)=>[['Empirical revaluation','Empirical linear','Gaussian linear','Monte Carlo revaluation'][i],usd(r[k].var),usd(r[k].es)]));
 choices('portfolioTime',ev.portfolio.map((_,i)=>i),ev.portfolio.map(d=>d.event+' · '+d.command));
 $('portfolioTime').value=String(ev.portfolio.length-1);positions();
 table('shocks',['Shock','Repriced loss','Approximate loss','Difference'],Object.entries(r.stress).filter(([k,v])=>'loss' in v).map(([k,v])=>[k,usd(v.loss),usd(v.delta_gamma_loss),usd(v.loss-v.delta_gamma_loss)]));
 const maxError=field=>Math.max(...ev.quantlib.map(x=>+x[field+'_abs_error'])).toExponential(2);
 $('caseCount').textContent=ev.quantlib.length+' cases';
 $('gridCheck').textContent='Maximum absolute price difference $'+maxError('price')+' per share. The figures below show the largest absolute differences for the five Greeks.';
 readings('greekErrors',['delta','gamma','theta','vega','rho'].map(key=>[key,maxError(key)]));
 choices('maturity',tenors);
 $('strike').value='8';$('maturity').value='90';smile();convergence();
 table('neural',['Model','RMSE','Maximum error','Bound violations'],['polynomial','linear','neural'].map(k=>[k,fmt(ev.asian[k].rmse,4),fmt(ev.asian[k].worst,4),ev.asian[k].bound_violations]));
 $('decision').textContent='The network remains offline. Its raw out-of-domain RMSE reached '+usd(ev.asian.out_of_domain.raw_neural_rmse)+' on 32 challenge cases. The simulator uses analytical prices for quotes.';
 choices('regime',regimesList,regimeLabels);
 $('studyMetric').value='turnover';$('regime').value='normal';regimes();
}
