// Тест 34.0: +10000 машин (всего 11187), версии, оптимизация мобилок, работоспособность игры
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import path from "node:path";
import puppeteer from "puppeteer-core";
import chromium from "@sparticuz/chromium";
const WWW = new URL("../bimka/www", import.meta.url).pathname;
const MIME = { ".html": "text/html; charset=utf-8", ".bin": "application/octet-stream" };
const server = createServer(async (req, res) => {
  try {
    let p = decodeURIComponent(new URL(req.url, "http://x").pathname);
    if (p === "/") p = "/index.html";
    res.writeHead(200, { "content-type": MIME[path.extname(p)] || "application/octet-stream" });
    res.end(await readFile(path.join(WWW, p)));
  } catch { res.writeHead(404); res.end(); }
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const browser = await puppeteer.launch({
  executablePath: await chromium.executablePath(), headless: true,
  args: [...chromium.args.filter((a) => a !== "--single-process"), "--no-sandbox",
    "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--mute-audio"],
  defaultViewport: { width: 900, height: 430, isMobile: true, hasTouch: true },
});
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const page = await browser.newPage();
const errs = [];
page.on("pageerror", (e) => errs.push(String(e).slice(0, 200)));
const t0 = Date.now();
await page.goto(`http://127.0.0.1:${server.address().port}/`, { waitUntil: "domcontentloaded", timeout: 180000 });
await sleep(15000);
const loadSec = Math.round((Date.now() - t0) / 100) / 10;
const A = [];
const ok = (n, c, x) => { A.push([n, !!c, x]); console.log(c ? "  ✓" : "  ✗", n, x ?? ""); };
const r = await page.evaluate(() => ({
  ekb34: window.EKB34 ? window.EKB34.count : -1,
  ekb33: window.EKB33 ? window.EKB33.count : -1,
  ekb32: window.EKB32 ? window.EKB32.count : -1,
  ekb31: typeof window.EKB31,
  menu: (document.body.innerText || "").includes("БИМКА НА ТЕЛЕФОН"),
  ver: (document.body.innerText || "").includes("34.0"),
}));
ok("машин ровно 11187 (1187+10000)", r.ekb34 === 11187, "EKB34=" + r.ekb34);
ok("EKB33 тоже 11187", r.ekb33 === 11187, "EKB33=" + r.ekb33);
ok("EKB32 тоже 11187", r.ekb32 === 11187, "EKB32=" + r.ekb32);
ok("EKB31 жив (карьера)", r.ekb31 === "object");
ok("меню с версией 34.0", r.menu && r.ver);
ok("нет pageerror", errs.length === 0, errs[0] || "");
console.log("  ℹ загрузка:", loadSec, "с");
ok("загрузка ≤ 45 с", loadSec <= 45, loadSec + " с");
const dop = await page.evaluate(() => { try { return JSON.parse(localStorage.getItem("bimka_dop1") || "{}"); } catch { return {}; } });
ok("оптимизация мобилок (rs<100, без травы/теней)", dop.rs && dop.rs <= 85 && dop.grass === 0, JSON.stringify({ rs: dop.rs, grass: dop.grass, trafK: dop.trafK }));
// лента: 11188 кнопок, ретро и гиперкары присутствуют
const strip = await page.evaluate(() => {
  const l = document.getElementById("mls_");
  if (!l) return { n: -1, txt: "" };
  const b = [...l.querySelectorAll("button")];
  return { n: b.length, txt: b.map((x) => x.getAttribute("aria-label") || "").join("|") };
});
ok("лента машин: ≥11188 кнопок", strip.n >= 11188, "n=" + strip.n);
ok("Bugatti в ленте", strip.txt.includes("Bugatti"), "");
ok("Lamborghini в ленте", strip.txt.includes("Lamborghini"), "");
ok("Trabant в ленте (ретро)", strip.txt.includes("Trabant"), "");
ok("VW Retro Golf Mk1 в ленте", strip.txt.includes("Golf Mk1"), "");
ok("Koenigsegg в ленте", strip.txt.includes("Koenigsegg"), "");
ok("ВАЗ-2101 «Копейка» в ленте (32.0)", strip.txt.includes("Копейка"), "");
// гараж
const found = await page.evaluate(() => {
  const b = [...document.querySelectorAll("button")].find((x) => /Гараж/.test(x.textContent || ""));
  if (b) { b.click(); return true; }
  return false;
});
await sleep(3000);
const txt = await page.evaluate(() => (document.body.innerText || ""));
ok("гараж открылся", found);
ok("список машин в гараже рендерится", txt.includes("Машины") && (/Заря|Вихрь/.test(txt)), "");
const heap = await page.evaluate(() => (performance.memory ? Math.round(performance.memory.usedJSHeapSize / 1048576) : 0));
console.log("  ℹ куча JS:", heap, "МБ");
await page.screenshot({ path: "screenshots/bimka-34.0-garage.png" });
ok("нет pageerror в конце", errs.length === 0, errs[0] || "");
console.log("\nИТОГ:", A.filter((x) => !x[1]).length + " провалов из " + A.length);
await browser.close(); server.close();
process.exit(A.some((x) => !x[1]) ? 1 : 0);
