// Автотест обновления 31.6: карьера, ПДД, ОСАГО, карта жизни, автовоз.
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import path from "node:path";
import puppeteer from "puppeteer-core";
import chromium from "@sparticuz/chromium";

const WWW = new URL("../bimka/www", import.meta.url).pathname;
const MIME = { ".html": "text/html; charset=utf-8", ".bin": "application/octet-stream", ".js": "text/javascript" };
const server = createServer(async (req, res) => {
  try {
    let p = decodeURIComponent(new URL(req.url, "http://x").pathname);
    if (p === "/") p = "/index.html";
    const data = await readFile(path.join(WWW, p));
    res.writeHead(200, { "content-type": MIME[path.extname(p)] || "application/octet-stream" });
    res.end(data);
  } catch { res.writeHead(404); res.end(); }
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const browser = await puppeteer.launch({
  executablePath: await chromium.executablePath(), headless: true,
  args: [...chromium.args.filter((a) => a !== "--single-process"), "--no-sandbox",
    "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--mute-audio",
    "--autoplay-policy=no-user-gesture-required"],
  defaultViewport: { width: 900, height: 430, isMobile: true, hasTouch: true },
});
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const page = await browser.newPage();
const errors = [];
page.on("pageerror", (e) => errors.push(String(e).slice(0, 300)));
await page.goto(`http://127.0.0.1:${server.address().port}/`, { waitUntil: "domcontentloaded", timeout: 90000 });
await sleep(7000);

const A = [];
const ok = (name, cond, extra) => { A.push([name, !!cond, extra]); console.log(cond ? "  ✓" : "  ✗", name, extra ?? ""); };
const ev = (fn, ...a) => page.evaluate(fn, ...a);
const S = () => ev(() => EKB31.state());

// --- 1. Инициализация мода ---
console.log("== Инициализация ==")
const s0 = await S();
ok("EKB31 есть, v=31.6", s0 && !s0.err, JSON.stringify(s0));
const cars = await ev(() => EKB31.dev.cars());
ok("автовоз в CARS", cars.some((c) => c[0] == "avtovoz"), JSON.stringify(cars));
ok("тайл меню", await ev(() => !!document.getElementById("tekb31")));
ok("плавающая кнопка", await ev(() => !!document.getElementById("ekb31f")));
ok("нет pageerror при загрузке", errors.length == 0, errors[0] || "");

// --- 2. Панель, вкладки ---
await ev(() => EKB31.open());
await sleep(300);
ok("панель открылась", await ev(() => document.getElementById("ekb31p").className == "on"));
ok("вкладка Работа: предупреждение без прав", (await ev(() => document.getElementById("ekb31c").innerText)).includes("после экзамена"));
await page.screenshot({ path: "screenshots/bimka-31.6-job.png" });

// --- 3. Теория ПДД: поток вопросов и провал ---
console.log("== Теория ==")
await ev(() => EKB31.tab("exam"));
await ev(() => EKB31.theoryStart());
await sleep(200);
ok("вопрос показан", await ev(() => !!document.querySelector(".e31q")));
for (let i = 0; i < 12; i++) await ev(() => EKB31.theoryAnswer(0));
const s1 = await S();
ok("теория провалена при неверных ответах", !s1.licT, "licT=" + s1.licT);
await ev(() => EKB31.dev.lic());
const s2 = await S();
ok("dev.grant: права", s2.licT && s2.licP);
await page.screenshot({ path: "screenshots/bimka-31.6-exam.png" });

// --- 4. Выезд в город ---
await ev(() => EKB31.dev.lic());
console.log("== Выезд ==")
await ev(() => EKB31.close());
await ev(() => document.getElementById("play").click());
let st = null;
for (let i = 0; i < 120; i++) { await sleep(500); st = await S(); if (st.g == "drive") break; }
ok("режим вождения", st && st.g == "drive", JSON.stringify(st));
ok("нет pageerror", errors.length == 0, errors[0] || "");
const mon0 = st.mon, lim0 = st.lim;
ok("лимит скорости определён", [60, 90].includes(lim0), "lim=" + lim0);

// --- 5. Работа: полный цикл ---
console.log("== Работа ==")
await ev(() => EKB31.dev.jobHere());
let sj = await S();
ok("работа началась", sj.job && sj.job.i === 0 && sj.job.cfg == "kurer", JSON.stringify(sj.job));
ok("HUD работы виден", await ev(() => document.getElementById("ekb31hud").style.display == "block"));
await sleep(2600); // точка 0 стоит прямо на машине — dwell 1.2 c
sj = await S();
ok("точка 1 принята", sj.job && sj.job.i >= 1, JSON.stringify(sj.job));
await ev(() => { const j = EKB31._job(); if (j) { j.pts[1] = EKB31.state().p; j.pts[2] = EKB31.state().p; } });
await sleep(3600); // dwell 1.2 c на каждую из двух точек
sj = await S();
ok("работа завершена", sj.job === null && sj.jobs >= 1, JSON.stringify({ job: sj.job, jobs: sj.jobs }));
ok("деньги пришли", sj.mon >= mon0 + 12000, `+${sj.mon - mon0} ₽`);
ok("HUD скрылся", await ev(() => document.getElementById("ekb31hud").style.display == "none"));

// --- 6. Экзамен-практика: сдача ---
console.log("== Практика ==")
await ev(() => EKB31.dev.resetLic());
await ev(() => EKB31.dev.examHere());
let se = await S();
ok("экзамен начался", se.ex && se.ex.i === 0, JSON.stringify(se.ex));
await sleep(2600);
se = await S();
ok("точка 1 сдана", se.ex && se.ex.i >= 1, JSON.stringify(se.ex));
await ev(() => { const x = EKB31._ex(); x.pts[1] = EKB31.state().p; x.pts[2] = EKB31.state().p; });
await sleep(3600);
se = await S();
ok("экзамен сдан", se.ex === null && se.licP, JSON.stringify({ ex: se.ex, licP: se.licP }));

// --- 7. ОСАГО и штрафы ---
console.log("== ОСАГО и штрафы ==")
const f0 = (await S()).fined;
await ev(() => EKB31.dev.fineNow());   // без ОСАГО: 1000 → 2000
let sf = await S();
ok("штраф без ОСАГО ×2", sf.fines >= 1 && sf.fined - f0 === 2000, `fined=${sf.fined} Δ=${sf.fined - f0}`);
await ev(() => EKB31.dev.money(100000));
await ev(() => EKB31.osagoBuy());
sf = await S();
ok("ОСАГО куплено (−30000, money учтён pay)", sf.osago && sf.mon < mon0 + 12000 + 100000, `mon=${sf.mon}`);
const f1 = sf.fined;
await ev(() => EKB31.dev.fineNow());
sf = await S();
ok("штраф с ОСАГО не удваивается", sf.fined - f1 === 1000, `Δ=${sf.fined - f1}`);

// --- 8. Провал экзамена на скорости ---
console.log("== Провал на скорости ==")
await ev(() => EKB31.dev.resetLic());
await ev(() => EKB31.dev.examHere());
await ev(() => {
  const x = EKB31._ex(), p = EKB31.state().p;
  x.pts = [[p[0] + 5000, p[1]], [p[0] + 5000, p[1]], [p[0] + 5000, p[1]]];
  for (let i = 0; i < 4; i++) { EKB31.dev.boost(); EKB31._tick(); }
});
se = await S();
ok("экзамен провален на скорости", se.ex === null && !se.licP, JSON.stringify(se));

// --- 9. Карта жизни ---
await ev(() => EKB31.open("life"));
await sleep(300);
const life = await ev(() => document.getElementById("ekb31c").innerText);
ok("карта жизни: стаж/штрафы/достижения", life.includes("стаж") && life.includes("Достижения") && life.includes("Уровень"));
await page.screenshot({ path: "screenshots/bimka-31.6-life.png" });
await ev(() => EKB31.close());

// --- 10. Панель не мешает игре ---
ok("нет pageerror в конце", errors.length == 0, errors[0] || "");
console.log("\nИТОГ:", A.filter((x) => !x[1]).length + " провалов из " + A.length);
await browser.close(); server.close();
process.exit(A.some((x) => !x[1]) ? 1 : 0);
