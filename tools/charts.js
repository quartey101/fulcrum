let activityMode=0,reference=3,largestGapIndex=0;
function setReference(index){
 reference=index;
 chart();
}
function peakEvent(metric){
 $('metric').value=metric;
 const peak=rows.reduce((best,row,i)=>Math.abs(row[metric])>Math.abs(rows[best][metric])?i:best,0);
 inspect(peak);
}
function exportPair(){
 const metric=$('metric').value;
 const compared=cases[reference];
 const entries=rows.map((row,i)=>{
  const other=compared.rows[i];
  return {event_number:i+1,time_ns:row.time_ns,seq:row.seq,metric,
   band:cases[selected].summary.band,reference_band:compared.summary.band,
   value:row[metric],reference_value:other[metric],difference:gap(row[metric],other[metric])};
 });
 saveRows(entries,'comparison-'+cases[selected].summary.band+'-vs-'+compared.summary.band+'-'+metric);
}
// The engine writes replay measures to six decimal places.
const gap=(a,b)=>Number((a-b).toFixed(6));
const elapsed=i=>Number(BigInt(rows[i].time_ns)-BigInt(rows[0].time_ns))/1e9;
const duration=()=>elapsed(rows.length-1);
function timeLabel(t){
 return [Math.floor(t/3600),Math.floor(t/60)%60,Math.floor(t)%60].map(v=>String(v).padStart(2,'0')).join(':');
}
function buckets(field,n,volume){
 const sums=Array(n).fill(0);
 rows.forEach((r,i)=>{
  const index=duration()?elapsed(i)/duration():i/rows.length;
  sums[Math.min(n-1,Math.floor(index*n))]+=volume?Math.abs(r[field]):Number(!!r[field]);
 });
 return sums;
}
const percent=v=>v<0?'—':fmt(100*v,2)+'%';
function summaryTiles(s){
 const rate=Math.max(0,s.option_full_rate);
 const cells=Array.from({length:20},(_,i)=>'<i class="'+(i>=20-Math.round(20*rate)?'lit':'')+'"></i>').join('');
 return '<button class="stat" onclick="activity(0)"><span class="row">Hedge fills '+icon('trend')+'</span><strong>'+fmt(s.hedge_fills,0)+'</strong>'+
 '<span class="thin"><i style="width:'+100*s.hedge_fills/rows.length+'%"></i></span><small>of '+fmt(rows.length,0)+' events</small></button>'+
 '<button class="stat" onclick="activity(1)"><span>Option fills</span><strong>'+fmt(s.option_fills,0)+'</strong><span class="matrix" aria-hidden="true">'+cells+'</span><small>'+(s.option_full_rate<0?'No orders':fmt(100*rate,0)+'% full')+'</small></button>';
}
function hero(s){
 const ref=selected===3?0:3,diff=s.pnl-cases[ref].summary.pnl;
 return '<div class="row"><span class="badge">'+icon('trend')+'Marked P&amp;L</span><button class="circle" aria-label="View event ledger" title="View event ledger" onclick="tab(4)">'+icon('arrow')+'</button></div>'+
 '<strong>'+(s.pnl>0?'+':'')+usd(s.pnl)+'</strong>'+
 '<div class="bottomline"><span class="'+(diff>0?'positive':'')+'">'+(diff>0?'+':'')+usd(diff)+'</span> vs. '+(ref?'unhedged':'immediate hedging')+'</div>';
}
let rangeLow,rangeHigh;
function currentEvent(r){
 const ratio=rangeHigh===rangeLow?.5:(r.spot-rangeLow)/(rangeHigh-rangeLow);
 const tick=Math.round(ratio*28);
 let marks='';
 for(let i=0;i<=28;i++){
  const x=100+Math.sin((i-14)*.042)*165, y=11+(1-Math.cos((i-14)*.042))*165;
  marks+='<g transform="translate('+x+' '+y+') rotate('+((i-14)*2.4)+')"><path stroke="'+(i===tick?'#ff7a22':'#ffffff80')+'" stroke-width="'+(i===tick?2.4:1.3)+'" d="M0 0v'+(i===tick?17:i%4?6:11)+'"/>'+(i===tick?'<path d="M-4 -10h8L0 -3Z" fill="#ff7a22"/>':'')+'</g>';
 }
 $('dial').innerHTML=marks;
 $('deltaNow').textContent='Δ '+fmt(r.delta);
 $('spot').textContent=usd(r.spot);
 $('chartTime').textContent=timeLabel(elapsed(at));
 $('inventory').innerHTML=[['Contracts',r.contracts,'cube'],['Shares',r.shares,'list']].map(([label,value,g])=>
 '<div><span>'+icon(g)+label+'</span><b>'+fmt(value,0)+'</b></div>').join('');
}
$('bands').innerHTML=names.map((n,i)=>'<button onclick="choose('+i+')">'+n+'</button>').join('');
function choose(i){
 stop();
 if(i===reference)reference=selected;
 selected=i;
 choices('reference',names.map((_,k)=>k).filter(k=>k!==i),names.filter((_,k)=>k!==i));
 $('reference').value=String(reference);
 rows=cases[i].rows;at=Math.min(at,rows.length-1);
 const s=cases[i].summary,b=cases[0].summary;
 [...$('bands').children].forEach((el,k)=>el.setAttribute('aria-pressed',k===i));
 $('policy').textContent=names[i];

 $('subtitle').textContent=fmt(rows.length,0)+' events · '+fmt(duration()/60,0)+' min';
 $('profit').innerHTML=hero(s);
 $('metrics').innerHTML=summaryTiles(s);
 rangeLow=rows.reduce((v,r)=>Math.min(v,r.spot),Infinity);
 rangeHigh=rows.reduce((v,r)=>Math.max(v,r.spot),-Infinity);
 $('compare').innerHTML=cases.map(({summary:t},k)=>'<tr class="'+(k===i?'active':'')+'"><td><button onclick="choose('+k+')">'+names[k]+'</button></td>'+
  [usd(t.pnl),usd(t.drawdown),percent(t.hedge_fill_rate),percent(t.option_fill_rate),percent(t.hedge_full_rate),percent(t.option_full_rate),usd(t.hedge_slippage),fmt(100*t.slippage_per_share,3)+'¢',fmt(t.slippage_bps),usd(t.option_slippage),fmt(t.rms_delta),usd(t.stress),fmt(t.turnover,0),t.hedge_fills,t.option_fills].map(v=>'<td>'+v+'</td>').join('')+'</tr>').join('');
 $('insight').textContent=i===0?'The zero-share band requests a hedge after every change in the rounded share target. Select another policy to compare trading activity and exposure.':
  'Compared with the zero-share band, hedge fills changed from '+b.hedge_fills+' to '+s.hedge_fills+' and RMS delta changed from '+fmt(b.rms_delta)+' to '+fmt(s.rms_delta)+' shares.';
 $('chartStats').innerHTML=[['Max drawdown',usd(s.drawdown),'tangerine'],['RMS delta',fmt(s.rms_delta),'green'],['Peak stress',usd(s.stress),'blue']].map(([label,v,c])=>'<div><small><i class="dot" style="background:var(--'+c+')"></i> '+label+'</small><strong>'+v+'</strong></div>').join('');
 const high=Math.max(1,...cases.map(c=>c.summary.turnover));
 $('bandsChart').innerHTML=cases.map(({summary:t},k)=>'<button class="comprow" aria-pressed="'+(k===i)+'" onclick="choose('+k+')"><span class="row"><span>'+names[k]+'</span><b>'+fmt(t.turnover,0)+'</b></span><span class="segment">'+Array.from({length:7},(_,a)=>'<i style="--amount:'+Math.min(100,Math.max(0,(7*t.turnover/high-a)*100))+'%"></i>').join('')+'</span></button>').join('');
 page=0;ledger();chart();activity(activityMode);
}
function selectInterval(i){
 const end=duration();
 const last=rows.reduce((a,r,k)=>(end?elapsed(k)/end:k/rows.length)<(i+1)/5?k:a,0);
 seek(i===4?rows.length-1:last);
}
function activity(mode){
 activityMode=mode;
 $('fillType').value=String(mode);
 const key=mode?'option_qty':'hedge_qty', values=buckets(key,5,false);
 const peak=Math.max(...values,1);

 $('totalFills').innerHTML=(mode?'Option':'Hedge')+' fills by interval';
 $('peak').textContent='Peak '+fmt(Math.max(...values),0);
 const stamp=j=>duration()<300?fmt(j*duration()/5,0)+'s':fmt(j*duration()/300,0)+'m';
 $('activityChart').innerHTML=values.map((v,i)=>{
  const h=v?Math.max(24,Math.round(88*v/peak)):0;
  const label=stamp(i)+'–'+stamp(i+1)+' · '+v+' fills';
  return '<button class="'+(h<47?'low':'')+'" onclick="selectInterval('+i+')" title="'+label+'" aria-label="'+label+'"><span style="height:'+h+'%"></span><b style="bottom:max(23px,calc('+h+'% - 26px))">'+v+'</b><em>'+stamp(i)+'</em></button>';
 }).join('');
 const volumes=buckets(key,36,true), high=Math.max(1,...volumes);
 $('volume').textContent=fmt(volumes.reduce((a,b)=>a+b),0)+(mode?' contracts':' shares');
 $('spikes').innerHTML=volumes.map(v=>'<i style="height:'+Math.max(5,v/high*100)+'%;opacity:'+(v?.45+.55*v/high:.13)+'"></i>').join('');
 $('times').innerHTML='<span>0m</span><span>'+stamp(5)+'</span>';
}
function chart(){
 const el=$('chart'),key=$('metric').value,r=rows[at],end=duration();
 const baseline=key!=='spot';
 $('baseline').hidden=$('pairLine').hidden=!baseline;
 const values=rows.map(d=>d[key]), other=baseline?cases[reference].rows.map(d=>d[key]):[];
 const all=values.concat(other);
 let min=all.reduce((a,v)=>Math.min(a,v),key==='spot'?Infinity:0),max=all.reduce((a,v)=>Math.max(a,v));
 if(max===min){max+=1;min-=1}
 const w=Math.max(245,el.clientWidth),h=Math.max(180,el.clientHeight);
 const format=v=>key==='delta'?fmt(v):usd(v);
 if(baseline){
  const diff=gap(r[key],other[at]);
  $('gapValue').textContent='Gap vs. '+names[reference]+'  '+(diff>0?'+':'')+format(diff);
  largestGapIndex=values.reduce((best,v,i)=>Math.abs(gap(v,other[i]))>Math.abs(gap(values[best],other[best]))?i:best,0);
  $('widest').title='Jump to event '+(largestGapIndex+1)+' · largest absolute difference';
 }
 const ticks=Array.from({length:5},(_,i)=>min+(max-min)*i/4);
 const left=Math.max(...ticks.map(v=>format(v).length))*6+10, width=w-left-11;
 const x=i=>left+width*(end?elapsed(i)/end:i/Math.max(1,rows.length-1));
 const y=v=>h-27-(v-min)/(max-min)*(h-58);
 const points=a=>a.map((v,i)=>x(i).toFixed(1)+','+y(v).toFixed(1)).join(' ');
 const px=x(at),py=y(r[key]), tag=format(r[key]), tw=tag.length*7+18;
 const tx=Math.min(w-tw/2,Math.max(left+tw/2,px));
 let svg='<defs><linearGradient id="glow" x1="0" y1="0" x2="0" y2="1"><stop stop-color="var(--chart)" stop-opacity=".23"/><stop offset="1" stop-color="var(--chart)" stop-opacity=".01"/></linearGradient></defs>';
 for(const v of ticks)svg+='<path d="M'+left+' '+y(v)+'h'+width+'" stroke="var(--divider)" stroke-dasharray="4 4"/><text fill="var(--muted)" x="2" y="'+(y(v)+3)+'" font-size="10">'+format(v)+'</text>';
 const n=w<410?3:5;
 for(let j=0;j<=n;j++)svg+='<text x="'+(left+width*j/n)+'" y="'+(h-7)+'" fill="var(--muted)" font-size="10" text-anchor="'+(j===n?'end':j?'middle':'start')+'">'+(end>=60?fmt(end*j/(60*n),0)+'m':fmt(end*j/n,1)+'s')+'</text>';
 if(baseline)svg+='<polyline points="'+points(other)+'" fill="none" stroke="var(--blue)" stroke-width="1.8" stroke-dasharray="4 4"/>';
 if(baseline)svg+='<circle cx="'+px+'" cy="'+y(other[at])+'" r="4" fill="var(--blue)" stroke="var(--card)" stroke-width="2"/>';
 const path=points(values);
 svg+='<polygon points="'+left+','+(h-27)+' '+path+' '+(left+width)+','+(h-27)+'" fill="url(#glow)"/><polyline points="'+path+'" fill="none" stroke="var(--chart)" stroke-width="2.3" stroke-linejoin="round"/>';
 svg+='<path d="M'+px+' 24V'+(h-27)+'" stroke="var(--chart)" stroke-width="1.2"/><circle cx="'+px+'" cy="'+py+'" r="5" fill="var(--chart)" stroke="var(--card)" stroke-width="2"/>'+
 '<rect x="'+(tx-tw/2)+'" y="1" width="'+tw+'" height="22" rx="11" fill="var(--ink)"/><text x="'+tx+'" y="16" fill="var(--paper)" text-anchor="middle" font-size="11">'+tag+'</text>';
 el.setAttribute('viewBox','0 0 '+w+' '+h);
 el.innerHTML=svg;
 el.onclick=e=>{
  const target=(e.clientX-el.getBoundingClientRect().left-left)/width;
  if(!end)return seek(Math.round(target*(rows.length-1)));
  let idx=0;
  for(let i=1;i<rows.length;i++)if(Math.abs(elapsed(i)-end*target)<=Math.abs(elapsed(idx)-end*target))idx=i;
  seek(idx);
 };
 for(const id of ['scrub','mobileRange']){$(id).max=rows.length-1;$(id).value=at}
 currentEvent(r);
 $('point').textContent=$('playerTime').textContent=timeLabel(elapsed(at));
 $('eventNo').textContent='Event '+(at+1)+' of '+rows.length;
 $('snapshot').innerHTML='<span>Event '+(at+1)+' / '+rows.length+' · '+safe(r.event)+'</span><span>Spot '+usd(r.spot)+'</span><span>Delta '+fmt(r.delta)+'</span><span>P&amp;L '+usd(r.pnl)+'</span>';
}
