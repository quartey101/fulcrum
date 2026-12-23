const glyphs={
 grid:'M4 3h5a1 1 0 011 1v5a1 1 0 01-1 1H4a1 1 0 01-1-1V4a1 1 0 011-1Zm11 0h5a1 1 0 011 1v5a1 1 0 01-1 1h-5a1 1 0 01-1-1V4a1 1 0 011-1ZM3 15q0-1 1-1h5q1 0 1 1v5q0 1-1 1H4q-1 0-1-1zM14 15q0-1 1-1h5q1 0 1 1v5q0 1-1 1h-5q-1 0-1-1z',
 right:'M3 12h17m-7-7 7 7-7 7',arrow:'M5 19 19 5M6 5h13v13',
 shield:'M12 2 3 6v5q0 7 9 11 9-4 9-11V6zM8 12l3 3 5-6',
 cube:'M12 2 3 7v10l9 5 9-5V7zM3 7l9 5 9-5M12 12v10M8 5l8 5',
 flask:'M8 3h8m-6 0v7l-6 9q-1 2 1 2h14q2 0 1-2l-6-9V3M8 14h8',
 list:'M7 5h14M7 12h14M7 19h14M3 5h.1M3 12h.1M3 19h.1',
 book:'M12 6Q8 3 2 5v14q6-2 10 1 4-3 10-1V5q-6-2-10 1v14',
 search:'M17 10a7 7 0 1 1-14 0 7 7 0 0 1 14 0Zm-2 5 6 6',
 info:'M22 12a10 10 0 1 1-20 0 10 10 0 0 1 20 0ZM12 11v6M12 7v.5',
 play:'M7 4l13 8-13 8z',pause:'M8 5v14m8-14v14',prev:'M7 5v14m11-14L9 12l9 7z',next:'M17 5v14M6 5l9 7-9 7z',
 restart:'M3 4v6h6M4 9a9 9 0 118 12 9 9 0 01-8-5',
 download:'M12 3v12m-5-5 5 5 5-5M4 16v4h16v-4',
 moon:'M20 15a9 9 0 01-11-11 9 9 0 1011 11Z',
 sun:'M17 12a5 5 0 1 1-10 0 5 5 0 0 1 10 0ZM12 2v2m0 16v2M2 12h2m16 0h2M5 5l1 1m12 12 1 1M5 19l1-1M18 6l1-1',
 settings:'M3 6h10m4 0h4M3 12h4m4 0h10M3 18h10m4 0h4M17 6a2 2 0 1 1-4 0 2 2 0 0 1 4 0ZM11 12a2 2 0 1 1-4 0 2 2 0 0 1 4 0ZM17 18a2 2 0 1 1-4 0 2 2 0 0 1 4 0Z',
 expand:'M3 9V3h6m6 0h6v6M3 15v6h6m6 0h6v-6',shrink:'M9 3v6H3m18 0h-6V3M9 21v-6H3m12 6v-6h6',
 trend:'M2 17l7-7 4 4 8-9M14 5h7v7'
};
function icon(key){return '<svg class="ic" viewBox="0 0 24 24" aria-hidden="true"><path d="'+glyphs[key]+'"/></svg>'}
document.querySelectorAll('[data-icon]').forEach(el=>el.innerHTML=icon(el.dataset.icon));
document.querySelectorAll('[data-logo]').forEach(el=>el.innerHTML='<svg width="30" height="30" viewBox="0 0 32 32" aria-hidden="true"><path d="M3 26 13 5h6L9 26Z" fill="#fff"/><path fill="currentColor" d="M21 5h9l-2.7 5H18.5ZM17 13h8l-2.5 5h-8zM13 21h5l-2.5 5h-5z"/></svg>');
function cell(label,value,note){return '<div><small>'+label+'</small><strong>'+value+'</strong><small>'+note+'</small></div>'}
function theme(){
 const root=document.documentElement, dark=root.dataset.theme!=='dark';
 root.dataset.theme=dark?'dark':'light';
 $('theme').innerHTML=icon(dark?'sun':'moon');
 $('theme').setAttribute('aria-pressed',dark);
}
let view=0, timer=null, expanded=false;
const sections=['Dashboard','Portfolio risk','Pricing models','Hedge studies','Event ledger','Methodology'];
const available=i=>i===0||i>=4||!!data.evidence;
function search(){
 const term=$('search').value.trim().toLowerCase();
 let n=0;
 sections.forEach((name,i)=>{
   const match=available(i)&&name.toLowerCase().includes(term);
   $('tab'+i).hidden=!match;
   if(match)n++;
 });
 $('vantage').hidden=!'vantage'.includes(term);
 $('empty').hidden=n!==0||!$('vantage').hidden;
}
$('search').oninput=search;
$('search').onkeydown=e=>{
 if(e.key==='Escape'){$('search').value='';search()}
 if(e.key==='Enter'){
   const i=sections.findIndex((_,j)=>!$('tab'+j).hidden);
   if(i>=0)tab(i);else if(!$("vantage").hidden)location.hash="vantage";
 }
};
function tab(i){
 if(!available(i))return;
 stop();
 view=i;
 $('search').value='';search();
 sections.forEach((_,j)=>{
  $('page'+j).hidden=i!==j;
  $('tab'+j).setAttribute('aria-pressed',i===j);
 });
 $('source').textContent=[data.demo?'Simulated trading session':'Imported session', 'Six instruments · Two factors','Numerical validation','504 simulations · Six regimes','Order and risk history','Research notes'][i];
 $('export').title='Export '+['session events','selected holdings','volatility surface','policy results','filtered events','validation metrics'][i]+' as CSV';
 $('export').setAttribute('aria-label',$('export').title);
 if(i===0)chart();
 window.scrollTo({top:0,behavior:'instant'});
}
function jump(id){$(id).scrollIntoView({block:'start'})}
function expandChart(){
 expanded=!expanded;
 $('chartBox').classList.toggle('expanded',expanded);
 $('expand').setAttribute('aria-pressed',expanded);
 $('expand').innerHTML=icon(expanded?'shrink':'expand');
 $('expand').title=expanded?'Collapse chart':'Expand chart';
 $('expand').setAttribute('aria-label',$('expand').title);
 chart();
 if(expanded)jump('chartBox');
}
function focusSpot(){
 $('metric').value='spot';
 if(!expanded)expandChart();
 else jump('chartBox');
}
function resetView(){
 stop();
 $('search').value='';search();
 if(view===1){riskMeasure=0;$('portfolioTime').value=String(ev.portfolio.length-1);positions()}
 if(view===2){sampler=0;$('strike').value='8';$('maturity').value='90';smile();convergence()}
 if(view===3){policy=3;$('studyMetric').value='turnover';$('regime').value='normal';regimes()}
 if(view===4){$('filter').value='all';choose(0)}
 if(view===5){topic=0;guide();document.querySelectorAll('#notes details').forEach((el,i)=>el.open=i===0)}
 if(view===0){
  if(expanded)expandChart();
  $('speed').value='1';$('metric').value='pnl';$('filter').value='all';
  reference=3;at=cases[0].rows.length-1;activityMode=0;choose(0);
 }
 window.scrollTo({top:0,behavior:'instant'});
}
let lastCSV='',noticeTimer;
function showCSV(){
 $('csvText').value=lastCSV;
 $('csvDialog').showModal();
}
function saveRows(entries,filename){
 const keys=Object.keys(entries[0]||rows[0]);
 const quote=x=>'"'+String(x).replaceAll('"','""')+'"';
 const csv=[keys.join(','),...entries.map(d=>keys.map(k=>quote(d[k])).join(','))].join('\r\n');
 const url=URL.createObjectURL(new Blob([csv],{type:'text/csv;charset=utf-8'}));
 const link=document.createElement('a');
 link.href=url;
 link.download='fulcrum-'+filename+'.csv';
 link.hidden=true;
 document.body.append(link);
 lastCSV=csv;
 $('csvName').textContent=link.download;
 $('exportStatus').textContent=link.download+' · '+entries.length+(entries.length===1?' row':' rows');
 $('exportNotice').hidden=false;
 clearTimeout(noticeTimer);
 noticeTimer=setTimeout(()=>$('exportNotice').hidden=true,12000);
 try{link.click()}finally{
  link.remove();
  setTimeout(()=>URL.revokeObjectURL(url),60000);
 }
}
function exportPage(){
 switch(view){
  case 0:return saveRows(rows,'events-'+cases[selected].summary.band);
  case 1:return saveRows(ev.positions.filter(p=>p.event===ev.portfolio[+$('portfolioTime').value].event),'holdings-event-'+ev.portfolio[+$('portfolioTime').value].event);
  case 2:return saveRows(ev.surface.filter(p=>p.days===$('maturity').value),'surface-'+$('maturity').value+'d');
  case 3:return saveRows(ev['hedge-summary'].filter(p=>p.regime===$('regime').value),'regime-'+$('regime').value);
  case 4:return $('download').onclick();
  case 5:return saveRows([data.model],'validation');
 }
}
function playIcon(playing){
 $('state').classList.toggle('playing',playing);
 $('state').textContent=playing?'Playing':'Replay';
 $('run').title=playing?'Pause session':'Play session';
 for(const id of ['play','mobilePlay','run']){
  $(id).innerHTML=icon(playing?'pause':'play');
  $(id).setAttribute('aria-label',(playing?'Pause ':'Play ')+(id==='run'?'session':'replay'));
 }
}
function stop(){
 if(timer!==null){clearInterval(timer);timer=null;playIcon(false)}
}
function playback(){
 if(timer!==null)return stop();
 if(view!==0)tab(0);
 if(at===rows.length-1){at=0;chart()}
 playIcon(true);
 timer=setInterval(()=>{
  at=Math.min(rows.length-1,at+1);chart();
  if(at===rows.length-1)stop();
 },100/+$('speed').value);
}
function seek(i){
 stop();if(view!==0)tab(0);
 at=Math.min(rows.length-1,Math.max(0,i));chart();
}
function inspect(i){seek(i);jump('chartBox')}
$('speed').onchange=()=>{if(timer!==null){stop();playback()}};
$('scrub').oninput=$('mobileRange').oninput=e=>seek(+e.target.value);
$('metric').onchange=()=>chart();
window.onresize=()=>{if(!view)chart()};
