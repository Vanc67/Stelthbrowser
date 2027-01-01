#!/usr/bin/env python3
"""Обновление 31.6 для игры «Бимка на телефон»: патчит bimka/www/index.html.

Добавляет: профессии (работа за деньги), экзамен на права по ПДД (теория +
практика), штрафы за превышение скорости, ОСАГО, «Карта жизни» (статистика и
достижения) и новую машину «Автовоз «Гигант»». Логика монтируется внутрь
главного скрипта (перед последней `}` блока) — так мод видит SAVE/G/CARS/pay/
earn/save/roadS; UI строится поверх DOM. API мода: window.EKB31.

Запуск:  python3 scripts/patch_31_6.py   (идемпотентно: повторный запуск ничего не меняет)
"""
import os
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
HTML = os.path.join(ROOT, "bimka", "www", "index.html")

MOD = r'''
;(function(){try{
if(window.EKB31)return;
var $=function(id){return document.getElementById(id)};
var rub=function(v){return Math.round(v).toLocaleString("ru")+" ₽"};
var now=function(){return Date.now()};
/* ---------- Автовоз «Гигант» ---------- */
try{var _fz=null;for(var _i=0;_i<CARS.length;_i++)if(CARS[_i].id=="fura")_fz=CARS[_i];
if(_fz){var _av=false;for(var _i2=0;_i2<CARS.length;_i2++)if(CARS[_i2].id=="avtovoz")_av=true;
if(!_av){var cl=JSON.parse(JSON.stringify(_fz));
cl.id="avtovoz";cl.name="Автовоз «Гигант»";cl.kind="Перевозчик машин";
cl.paint=[.92,.44,.05];cl.price=49e5;cl.pw=470;cl.hp=440;cl.dur=90;
if(typeof cl.top=="number")cl.top=140;cl.top_="bar";
CARS.push(cl);}}}catch(e){try{console.warn("EKB31 avtovoz",e)}catch(_){}}
/* ---------- данные 31.6 ---------- */
if(!SAVE.ekb31)SAVE.ekb31={jobs:0,jearn:0,fines:0,fined:0,licT:0,licP:0,osago:0,min:0,ach:{}};
var S31=SAVE.ekb31;if(!S31.ach)S31.ach={};if(typeof S31.min!="number")S31.min=0;save();
var ACH={job1:["Первая смена","Выполнить одну работу"],job5:["Работяга","Выполнить 5 работ"],
job10:["Трудовой век","Выполнить 10 работ"],lic:["Водитель B","Сдать экзамен ПДД"],
osago:["Застрахован","Оформить ОСАГО"],rich:["Миллионер","Иметь 5 000 000 ₽"],
drv60:["Час за рулём","Наездить 60 минут"]};
var achUn=function(k){if(!S31.ach[k]){S31.ach[k]=1;save();try{say("🏅 Достижение: "+ACH[k][0],4)}catch(_){}}};
var achCheck=function(){try{
if(S31.jobs>=1)achUn("job1");if(S31.jobs>=5)achUn("job5");if(S31.jobs>=10)achUn("job10");
if(S31.licP)achUn("lic");if(S31.osago>now())achUn("osago");
if(SAVE.mon>=5e6)achUn("rich");if(S31.min>=60)achUn("drv60");}catch(_){}};
/* ---------- геометрия дорог ---------- */
var _rsRef=null,_segs=null;
var segs=function(){if(_segs&&_rsRef===roadS)return _segs;_rsRef=roadS;
var s=[];for(var i=0;i<roadS.length;i++){var r=roadS[i],P=r.p,w=r.w||7;
for(var j=0;j<P.length-1;j++)s.push([P[j][0],P[j][1],P[j+1][0],P[j+1][1],w]);}
return _segs=s};
var pos=function(){try{if(G.foot&&G.foot.p)return[G.foot.p[0],G.foot.p[2]];
if(G.car&&G.car.center)return[G.car.center[0],G.car.center[2]];}catch(_){}
return null};
var spd=function(){try{var c=G.car;if(!c||G.foot||!c.vel)return 0;
return Math.hypot(c.vel[0],c.vel[2])*3.6}catch(_){return 0}};
var _lastH=0;
var heading=function(){try{var c=G.car;if(c&&c.vel&&(Math.abs(c.vel[0])>.5||Math.abs(c.vel[2])>.5))_lastH=Math.atan2(c.vel[0],c.vel[2])}catch(_){}return _lastH};
var limitAt=function(x,z){var ss=segs(),bd=1e18,bw=7;
for(var i=0;i<ss.length;i++){var s=ss[i],dx=s[2]-s[0],dz=s[3]-s[1],L2=dx*dx+dz*dz||1;
var t=((x-s[0])*dx+(z-s[1])*dz)/L2;t=t<0?0:t>1?1:t;
var px=s[0]+dx*t-x,pz=s[1]+dz*t-z,dd=px*px+pz*pz;if(dd<bd){bd=dd;bw=s[4]}}
return (bd<2500&&bw<8.5)?60:90};
var roadPoint=function(minD,maxD){var p0=pos()||[0,0],ss=segs();
for(var t=0;t<60;t++){var s=ss[(Math.random()*ss.length)|0],u=Math.random();
var x=s[0]+(s[2]-s[0])*u,z=s[1]+(s[3]-s[1])*u,d=Math.hypot(x-p0[0],z-p0[1]);
if(d>=minD&&d<=maxD)return[x,z,s[4]]}
var s2=ss[(Math.random()*ss.length)|0];return[s2[0],s2[1],s2[4]]};
/* ---------- работа (профессии) ---------- */
var JOBS=[
{id:"kurer",n:"Курьер",v:"Любая машина",stops:3,d0:120,d1:420,p0:12e3,p1:22e3,cls:null,d:"Развези посылки по адресам"},
{id:"taksi",n:"Таксист",v:"Легковая",stops:4,d0:150,d1:520,p0:18e3,p1:34e3,cls:"car",d:"Возьми пассажиров и довези"},
{id:"gruz",n:"Дальнобойщик",v:"Фура или Автовоз",stops:2,d0:500,d1:1200,p0:55e3,p1:95e3,cls:"hvy",d:"Дальний рейс с грузом"},
{id:"bus",n:"Автобусник",v:"Автобус",stops:5,d0:150,d1:520,p0:28e3,p1:52e3,cls:"bus",d:"Маршрут с 5 остановками"},
{id:"evak",n:"Эвакуаторщик",v:"Тяжёлая техника",stops:3,d0:200,d1:620,p0:30e3,p1:55e3,cls:"hvy",d:"Забери сломанные машины"}];
var clsOf=function(){try{var c=G.car;if(!c)return"none";var s=c.S||{};
if(s.trailer)return"trailer";if(s.bus)return"bus";
if(s.hvy||s.W>=2.05)return"hvy";return"car"}catch(_){return"none"}};
var JOB=null,EX=null,TQ=null,_cool=0,_dirt=false;
var SV=function(){_dirt=true};
var E=window.EKB31={v:"31.6",data:S31};
E._tick=function(){tick()};
E.dev={
lic:function(){S31.licT=1;S31.licP=1;SV();achCheck()},
resetLic:function(){S31.licT=1;S31.licP=0;SV()},
money:function(v){SAVE.mon+=v;SV()},
jobHere:function(){E.job("kurer",true)},
examHere:function(){E.examStart(true)},
fineNow:function(){E.fine(1000,"тест")},
boost:function(){try{G.car.vel[0]=40;G.car.vel[2]=40}catch(_){}},
cars:function(){var r=[];for(var i=0;i<CARS.length;i++)if(CARS[i].id=="fura"||CARS[i].id=="avtovoz")
r.push([CARS[i].id,CARS[i].name,CARS[i].price,CARS[i].pw,CARS[i].kind]);return r}};
E.state=function(){try{return{g:G.state,car:!!G.car,foot:!!G.foot,p:pos(),v:Math.round(spd()),
lim:pos()?limitAt(pos()[0],pos()[1]):0,licT:!!S31.licT,licP:!!S31.licP,
osago:S31.osago>now(),mon:SAVE.mon,jobs:S31.jobs,fines:S31.fines,fined:S31.fined,
job:JOB?{cfg:JOB.cfg.id,i:JOB.i,n:JOB.pts.length}:null,
ex:EX?{i:EX.i}:null}}catch(e){return{err:String(e)}}};
E._job=function(){return JOB};E._ex=function(){return EX};
E.job=function(k,here){try{
if(EX){say("Сначала закончи экзамен",3);return}
if(JOB){say("Работа уже идёт — закончи её",3);return}
if(!S31.licP){say("Сначала сдай на права в разделе «Экзамен ПДД»",4);return}
if(G.state!="drive"||!G.car||G.foot){say("Сядь в машину, чтобы выйти на работу",3);return}
var cfg=null;for(var i=0;i<JOBS.length;i++)if(JOBS[i].id==k)cfg=JOBS[i];
if(!cfg)return;
var cc=clsOf();
if(cfg.cls=="car"&&cc!="car"){say("Нужна легковая машина",3);return}
if(cfg.cls=="hvy"&&cc!="hvy"){say("Нужна фура или автовоз",3);return}
if(cfg.cls=="bus"&&cc!="bus"){say("Нужен автобус",3);return}
if(cc=="trailer"){say("Нельзя с прицепом-грузом",3);return}
var pts=[];for(var j=0;j<cfg.stops;j++){var q=here?[pos()[0]+j*14,pos()[1]]:roadPoint(cfg.d0,cfg.d1);pts.push(q)}
JOB={cfg:cfg,pts:pts,i:0,dw:0,hud:1};SV();
say(cfg.n+": точек "+cfg.stops+". Едь к стрелке и остановись",4);
uiJob();refresh()}catch(e){say("Ошибка работы: "+e,4)}};
E.jobQuit=function(){if(JOB){JOB=null;uiJob();refresh();say("Работа брошена",2)}};
E.examStart=function(here){try{
if(JOB){say("Сначала закончи работу",3);return}
if(EX)return;
if(!S31.licT){say("Сначала сдай теорию",3);return}
if(G.state!="drive"||!G.car||G.foot){say("Сядь в машину для практического экзамена",3);return}
var pts=[];for(var j=0;j<3;j++){var q=here?[pos()[0]+j*14,pos()[1]]:roadPoint(180,600);pts.push(q)}
EX={pts:pts,i:0,dw:0,bad:0};SV();say("Экзамен: 3 точки, не превышай и не груби",4);
uiJob();refresh()}catch(e){say("Ошибка экзамена: "+e,4)}};
E.examQuit=function(){if(EX){EX=null;uiJob();refresh();say("Экзамен прерван",2)}};
E.fine=function(v,why){try{var has=S31.osago>now();
var f=Math.round((has?v:v*2)/10)*10;SAVE.mon=Math.max(0,SAVE.mon-f);
S31.fines++;S31.fined+=f;SV();achCheck();
say("⚠ Штраф "+rub(f)+(has?"":" (ОСАГО нет — ×2)")+" — "+why,5);
flash()}catch(_){}};
/* ---------- теория ПДД ---------- */
var QUEST=[
["Красный сигнал светофора — это…","Стоп: ехать нельзя","Можно повернуть направо","Ехать быстро","Стоп: ехать нельзя"],
["Максимальная скорость в жилой зоне?","20 км/ч","60 км/ч","90 км/ч","40 км/ч"],
["Максимальная скорость в населённом пункте?","60 км/ч","90 км/ч","110 км/ч","40 км/ч"],
["Сплошную линию разметки…","Пересекать запрещено","Можно при обгоне","Можно развернуться","Можно ночью"],
["Кто главный на пешеходном переходе?","Пешеход","Водитель","Кто быстрее","Никто"],
["За машиной с мигалкой и сиреной нужно…","Уступить дорогу","Догнать её","Сигналить","Игнорировать"],
["Жёлтый сигнал светофора означает…","Приготовиться, стоп если можно","Ехать","Разгоняться","Сворачивать"],
["Телефон за рулём без гарнитуры…","Запрещён","Разрешён","Разрешён на малой скорости","Разрешён у обочины"],
["Алкоголь за рулём…","Запрещён совсем","Разрешён немного","Разрешён ночью","Разрешён на парковке"],
["Ремень безопасности…","Обязателен всем","Только водителю","Не нужен","Только на трассе"],
["При поломке на трассе нужно…","Включить аварийку и поставить знак","Ждать в машине","Бежать вдоль дороги","Писать в чат"],
["При ДТП аварийная сигнализация…","Включается обязательно","Не нужна","Только ночью","Только если есть свидетели"],
["Знак «Дети» предупреждает…","Рядом могут быть дети-пешеходы","О детской площадке","О школе для водителей","О парке"],
["Дистанция до машины впереди должна…","Обеспечивать безопасную остановку","Быть минимальной","Любой","Только ночью"],
["Знак «Уступите дорогу» требует…","Не создавать помех","Останавливаться всегда","Сигналить","Ехать быстро"],
["Обгон запрещён, если…","Есть сплошная или знак","Мало машин","Хорошая видимость","Дорога широкая"],
["Пешеход должен переходить дорогу…","По переходу и на зелёный","Где удобно","Только на красный","По рельсам"],
["На круговом движении приоритет…","У тех, кто на круге","У въезжающих","У грузовиков","Никого"]];
E.theoryStart=function(){TQ={i:0,wrong:0,qs:[]};var q=QUEST.slice();
for(var i=q.length-1;i>0;i--){var j=(Math.random()*(i+1))|0,t=q[i];q[i]=q[j];q[j]=t}
TQ.qs=q.slice(0,12);E.open("exam");refresh()};
E.theoryAnswer=function(k){if(!TQ)return;var q=TQ.qs[TQ.i];
if(q[k+1]!=q[4])TQ.wrong++;TQ.i++;
if(TQ.i>=TQ.qs.length){var ok=TQ.wrong<=2;
if(ok){S31.licT=1;SV();achCheck();say("✅ Теория сдана! Теперь практика",5)}
else say("Теория не сдана ("+TQ.wrong+" ошибок). Попробуй ещё",5);
TQ=null;refresh();return}
refresh()};
/* ---------- ОСАГО ---------- */
E.osagoBuy=function(){if(S31.osago>now()){say("ОСАГО уже действует",2);return}
if(pay(30000)){S31.osago=now()+864e5*2;SV();achCheck();
say("🧾 ОСАГО оформлено на 2 дня",4);refresh()}};
/* ---------- watcher ---------- */
var flash=function(){var f=$("ekb31fl");if(!f)return;
f.style.transition="none";f.style.opacity=".5";
setTimeout(function(){f.style.transition="opacity .9s";f.style.opacity="0"},60)};
function tick(){try{
var p=pos(),dr=G.state=="drive"&&G.car&&!G.foot;
if(dr&&spd()>10)S31.min+=TICK/1000/60;
if(_cool>0)_cool-=TICK/1000;
if(dr&&p&&_cool<=0){var v=spd(),lim=limitAt(p[0],p[1]);
if(v>lim+20){if(Math.random()<.5){E.fine(Math.round(Math.min(15000,Math.max(500,(v-lim)*45))/10)*10,
"превышение "+Math.round(v-lim)+" км/ч");_cool=25;
if(EX){EX=null;uiJob();say("❌ Экзамен провален: превышение",5);refresh()}}}}
if(JOB&&p){var t=JOB.pts[JOB.i],d=Math.hypot(t[0]-p[0],t[1]-p[1]);
if(d<16&&spd()<6)JOB.dw+=TICK/1000;else JOB.dw=0;
if(JOB.dw>=1.2){JOB.i++;JOB.dw=0;
if(JOB.i>=JOB.pts.length){var c=JOB.cfg,vv=Math.round((c.p0+Math.random()*(c.p1-c.p0))/10)*10;
earn(vv);S31.jobs++;S31.jearn+=vv;SV();achCheck();
say("💼 "+c.n+": работа выполнена, +"+rub(vv),5);
try{SND.one("cash",.5)}catch(_){}
JOB=null}else say("Точка принята: "+JOB.i+" из "+JOB.pts.length,2.5);
uiJob();refresh()}}
if(EX&&p){var t2=EX.pts[EX.i],d2=Math.hypot(t2[0]-p[0],t2[1]-p[1]),v2=spd(),
lim2=limitAt(p[0],p[1]);
if(v2>lim2+30){EX.bad+=TICK/1000;if(EX.bad>3){EX=null;uiJob();say("❌ Экзамен провален: слишком быстро",5);refresh()}}
if(d2<14&&v2<6)EX.dw+=TICK/1000;else EX.dw=0;
if(EX&&EX.dw>=1.2){EX.i++;EX.dw=0;
if(EX.i>=EX.pts.length){S31.licP=1;SV();achCheck();say("🎉 Экзамен сдан! Права получены",6);
try{SND.one("cash",.5)}catch(_){}
EX=null}else say("Точка сдана: "+EX.i+" из 3",2.5);uiJob();refresh()}}
achCheck();
if(_dirt){save();_dirt=false}
uiTick()}catch(_){}}
var TICK=1200;setInterval(tick,TICK);
/* ---------- UI ---------- */
var st=document.createElement("style");st.textContent=
"#ekb31f{position:fixed;top:8px;left:8px;z-index:99970;width:42px;height:42px;border-radius:12px;"+
"background:linear-gradient(160deg,#ff8a1e,#c85a00);color:#fff;border:0;font:800 12px/42px system-ui;text-align:center;"+
"cursor:pointer;box-shadow:0 2px 10px rgba(0,0,0,.4);padding:0}"+
"#ekb31p{position:fixed;inset:0;z-index:99990;display:none;align-items:center;justify-content:center;"+
"background:rgba(3,7,14,.74)}#ekb31p.on{display:flex}"+
"#ekb31c{width:min(640px,94vw);max-height:88vh;overflow:auto;background:#0d1524;color:#e8eef8;border-radius:16px;"+
"border:1px solid #263247;padding:14px 16px;font:14px/1.45 system-ui;-webkit-user-select:none;user-select:none}"+
"#ekb31c h3{margin:6px 0 10px;font-size:17px}"+
".e31t{display:flex;gap:6px;margin-bottom:10px;flex-wrap:wrap}"+
".e31t button{background:#17233a;color:#cfe0f5;border:1px solid #263247;border-radius:10px;padding:7px 12px;font:600 13px system-ui;cursor:pointer}"+
".e31t button.on{background:#ff8a1e;color:#14100a;border-color:#ff8a1e}"+
".e31b{display:block;width:100%;text-align:left;background:#17233a;color:#e8eef8;border:1px solid #263247;"+
"border-radius:12px;padding:10px 12px;margin:7px 0;font:600 14px system-ui;cursor:pointer}"+
".e31b small{display:block;font:400 12px system-ui;color:#93a7c4;margin-top:2px}"+
".e31b:disabled{opacity:.45;cursor:default}"+
".e31go{background:#1d3a20;border-color:#2c6e39;color:#bfe9c8}"+
".e31x{position:sticky;top:0;display:flex;justify-content:space-between;align-items:center;background:#0d1524;z-index:2;padding-bottom:6px}"+
".e31x b{font-size:16px}.e31x button{background:#223;border:1px solid #263247;color:#fff;border-radius:10px;"+
"width:30px;height:30px;font:700 15px system-ui;cursor:pointer}"+
".e31g{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin:8px 0}"+
".e31g div{background:#131e33;border:1px solid #263247;border-radius:10px;padding:8px 10px}"+
".e31g b{display:block;font-size:15px}.e31g small{color:#93a7c4;font-size:11px}"+
".e31q{background:#131e33;border:1px solid #263247;border-radius:12px;padding:12px;margin:6px 0}"+
".e31a{display:block;width:100%;text-align:left;background:#17233a;color:#e8eef8;border:1px solid #263247;"+
"border-radius:10px;padding:9px 12px;margin:6px 0;font:500 14px system-ui;cursor:pointer}"+
".e31ok{color:#7fd08a}.e31bad{color:#e87f7f}"+
"#ekb31hud{position:fixed;top:52px;left:50%;transform:translateX(-50%);z-index:99980;display:none;"+
"background:rgba(10,16,28,.82);border:1px solid #263247;border-radius:14px;color:#fff;padding:8px 14px;"+
"font:600 13px system-ui;text-align:center;pointer-events:none}"+
"#ekb31hud b{color:#ff8a1e}"+
"#ekb31arr{display:inline-block;font-size:20px;margin-right:8px;transition:transform .3s}"+
"#ekb31fl{position:fixed;inset:0;z-index:99960;background:radial-gradient(circle,transparent 40%,rgba(220,30,30,.8));"+
"opacity:0;pointer-events:none}"+
".e31ach{display:flex;justify-content:space-between;background:#131e33;border:1px solid #263247;border-radius:10px;padding:7px 10px;margin:5px 0;font-size:13px}"+
".e31ach span.no{opacity:.4}"+
".e31warn{background:#2b1c10;border:1px solid #6e4a1e;border-radius:10px;padding:8px 10px;margin:8px 0;color:#f0c98c;font-size:13px}";
document.head.appendChild(st);
var fl=document.createElement("div");fl.id="ekb31fl";document.body.appendChild(fl);
var hud=document.createElement("div");hud.id="ekb31hud";hud.innerHTML='<span id="ekb31arr">▲</span><span id="ekb31tx"></span>';
document.body.appendChild(hud);
var btn=document.createElement("button");btn.id="ekb31f";btn.textContent="31.6";btn.title="Карьера · ПДД · ОСАГО";
btn.onclick=function(){E.open()};document.body.appendChild(btn);
var p=document.createElement("div");p.id="ekb31p";p.innerHTML='<div id="ekb31c"></div>';
document.body.appendChild(p);
p.addEventListener("click",function(ev){if(ev.target===p)E.close()});
document.addEventListener("keydown",function(ev){if(ev.key=="Escape"&&p.className=="on")E.close()});
var TAB="job";
E.open=function(t){TAB=t||TAB;p.className="on";refresh()};
E.close=function(){p.className=""};
E.tab=function(t){TAB=t;refresh()};
E.pick=function(k){E.job(k)};
function uiJob(){var h=hud,act=JOB||EX;
if(!act){h.style.display="none";return}
h.style.display="block";
var kind=JOB?"Работа · "+JOB.cfg.n:"Экзамен ПДД";
var total=JOB?JOB.pts.length:3;
h.innerHTML='<span id="ekb31arr">▲</span> <b>'+(JOB?JOB.cfg.n:"Экзамен")+'</b> '+
(JOB?JOB.i:EX.i)+"/"+total+' · <span id="ekb31d">—</span>'}
function uiTick(){var act=JOB||EX;if(!act)return;
var pp=pos();if(!pp)return;
var t=(JOB?JOB.pts:EX.pts)[(JOB?JOB.i:EX.i)]||null;if(!t)return;
var d=Math.round(Math.hypot(t[0]-pp[0],t[1]-pp[1]));
var de=$("ekb31d");if(de)de.textContent=d>=1000?(d/1000).toFixed(1)+" км":d+" м";
var Tb=Math.atan2(t[0]-pp[0],t[1]-pp[1]),rel=(Tb-heading())*180/Math.PI;
var ar=$("ekb31arr");if(ar)ar.style.transform="rotate("+Math.round(rel)+"deg)"}
function refresh(){var c=$("ekb31c");if(!c||p.className!="on")return;
var tabs='<div class="e31t">'+
'<button onclick="EKB31.tab(\'job\')" class="'+(TAB=="job"?"on":"")+'">💼 Работа</button>'+
'<button onclick="EKB31.tab(\'exam\')" class="'+(TAB=="exam"?"on":"")+'">🎓 Экзамен ПДД</button>'+
'<button onclick="EKB31.tab(\'osago\')" class="'+(TAB=="osago"?"on":"")+'">🧾 ОСАГО</button>'+
'<button onclick="EKB31.tab(\'life\')" class="'+(TAB=="life"?"on":"")+'">🌱 Карта жизни</button></div>';
var h='<div class="e31x"><b>Бимка 31.6 · Карьера</b><button onclick="EKB31.close()">✕</button></div>'+tabs;
if(TAB=="job"){h+='<h3>Профессии</h3>';
if(!S31.licP)h+='<div class="e31warn">Работы откроются после экзамена на права (вкладка «Экзамен ПДД»).</div>';
for(var i=0;i<JOBS.length;i++){var j=JOBS[i];
h+='<button class="e31b'+(S31.licP?" e31go":"")+'"'+(S31.licP?"":" disabled")+
' onclick="EKB31.pick(\''+j.id+'\')">'+j.n+' <span style="float:right">'+rub(j.p0)+" – "+rub(j.p1)+'</span>'+
"<small>"+j.d+" · "+j.v+" · точек: "+j.stops+"</small></button>"}
if(JOB)h+='<button class="e31b" onclick="EKB31.jobQuit()">Уволиться ('+JOB.cfg.n+", точка "+(JOB.i+1)+"/"+JOB.pts.length+")</button>";
}
if(TAB=="exam"){h+='<h3>Экзамен на права</h3>';
h+='<div class="e31g"><div><b>'+(S31.licT?'✅ сдана':'✖ не сдана')+'</b><small>Теория: 12 вопросов, допускается 2 ошибки</small></div>'+
'<div><b>'+(S31.licP?'✅ получены':'✖ нет')+'</b><small>Практика: 3 точки, без превышений</small></div></div>';
if(!S31.licT)h+='<button class="e31b e31go" onclick="EKB31.theoryStart()">📖 Сдать теорию ПДД</button>';
if(S31.licT&&!S31.licP)h+='<button class="e31b e31go" onclick="EKB31.examStart()">🚗 Сдать практику (нужна машина)</button>';
if(TQ){var q=TQ.qs[TQ.i];
h+='<div class="e31q"><b>Вопрос '+(TQ.i+1)+" из "+TQ.qs.length+" · ошибок: "+TQ.wrong+'</b><p style="margin:8px 0">'+q[0]+"</p>";
for(var k=0;k<3;k++)h+='<button class="e31a" onclick="EKB31.theoryAnswer('+k+')">'+q[k+1]+"</button>";
h+="</div>"}
if(EX)h+='<button class="e31b" onclick="EKB31.examQuit()">Прервать практику (точка '+(EX.i+1)+"/3)</button>";
}
if(TAB=="osago"){h+='<h3>ОСАГО</h3>';
var on=S31.osago>now();
h+='<div class="e31g"><div><b>'+(on?"Действует":"Отсутствует")+'</b><small>'+(on?
"до "+new Date(S31.osago).toLocaleString("ru"):"штрафы без полиса приходят вдвое больше")+"</small></div>"+
"<div><b>"+rub(30000)+'</b><small>цена полиса, срок 2 дня</small></div></div>';
if(!on)h+='<button class="e31b e31go" onclick="EKB31.osagoBuy()">🧾 Оформить ОСАГО — '+rub(30000)+"</button>";
h+='<div class="e31warn">Без ОСАГО любой штраф за скорость увеличивается ×2. Полис хранится в карте жизни.</div>';
}
if(TAB=="life"){h+='<h3>Карта жизни</h3>';
var lvl=1+Math.floor(S31.jobs/3);
h+='<div class="e31g">'+
"<div><b>"+rub(SAVE.mon)+"</b><small>кошелёк</small></div>"+
"<div><b>Уровень "+lvl+"</b><small>работ: "+S31.jobs+"</small></div>"+
"<div><b>"+(S31.licP?"Права есть":"Без прав")+"</b><small>ПДД: теория "+(S31.licT?"✓":"✖")+", практика "+(S31.licP?"✓":"✖")+"</small></div>"+
"<div><b>"+(S31.osago>now()?"ОСАГО ✓":"ОСАГО ✖")+"</b><small>"+(S31.osago>now()?"до "+new Date(S31.osago).toLocaleString("ru"):"оформи во вкладке ОСАГО")+"</small></div>"+
"<div><b>"+Math.round(S31.min)+" мин</b><small>стаж вождения</small></div>"+
"<div><b>"+S31.fines+"</b><small>штрафов на "+rub(S31.fined)+"</small></div>"+
"<div><b>"+rub(S31.jearn)+"</b><small>заработано работой</small></div>"+
"<div><b>"+(clsOf()=="hvy"?"Готов":"Найди технику")+"</b><small>к дальним рейсам</small></div></div>";
h+='<h3 style="margin-top:12px">Достижения</h3>';
for(var a in ACH){var has=S31.ach[a];
h+='<div class="e31ach"><span class="'+(has?"e31ok":"no")+'">'+(has?"🏅":"▫️")+" "+ACH[a][0]+"</span><small style='color:#93a7c4'>"+ACH[a][1]+"</small></div>"}
}
c.innerHTML=h}
try{var mt=$("tekb31");if(mt)mt.onclick=function(){E.open()}}catch(_){}
save();
}catch(e){try{console.warn("EKB31 init",e)}catch(_){}}})();
'''

def main():
    d = open(HTML, encoding="utf-8").read()
    if "window.EKB31" in d:
        print("31.6 уже на месте — пропуск")
        return
    orig = d

    def rep(old, new, what):
        nonlocal d
        n = d.count(old)
        assert n == 1, "якорь '%s' встречается %d раз" % (what, n)
        d = d.replace(old, new)

    rep("<b>Бимка на телефон <em>31.5</em></b>",
        "<b>Бимка на телефон <em>31.6</em></b>", "версия на загрузке")
    rep("<i>31.5 ULTIMATE CRASH UPDATE</i>",
        "<i>31.6 JOBS · ПДД · ОСАГО UPDATE</i>", "версия в меню")
    rep('<b>Мастерская</b><small>Моторы</small></button>',
        '<b>Мастерская</b><small>Моторы</small></button>'
        '<button class="mt3" id="tekb31"><svg viewBox="0 0 24 24">'
        '<path d="M12 3 4 7.500v9L12 21l8-4.500v-9Z"/><path d="M12 12v9M4 7.500 12 12l8-4.500M8.2 5.2l8 4.5"/>'
        '</svg><b>Карьера 31.6</b><small>Работа · ПДД · ОСАГО</small></button>',
        "тайл меню")

    tail = "DOP.init()}\n</script>"
    rep(tail, "DOP.init();" + MOD + "\n}\n</script>", "конец главного скрипта")

    open(HTML, "w", encoding="utf-8").write(d)
    print("31.6 применён: index.html %.1f МБ (+%.1f КБ)" %
          (len(d) / 1e6, (len(d) - len(orig)) / 1e3))

if __name__ == "__main__":
    main()
