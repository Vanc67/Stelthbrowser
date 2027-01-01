// Тест 33.0: +1000 иномарок (всего 1136), версии, оптимизация мобилок, работоспособность игры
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
await page.goto(`http://127.0.0.1:${server.address().port}/`, { waitUntil: "domcontentloaded", timeout: 120000 });
await sleep(10000);
const loadSec = Math.round((Date.now() - t0) / 100) / 10;
const A = [];
const ok = (n, c, x) => { A.push([n, !!c, x]); console.log(c ? "  ✓" : "  ✗", n, x ?? ""); };
const r = await page.evaluate(() => ({
  ekb33: window.EKB33 ? window.EKB33.count : -1,
  ekb32: window.EKB32 ? window.EKB32.count : -1,
  ekb31: typeof window.EKB31,
  menu: (document.body.innerText || "").includes("БИМКА НА ТЕЛЕФОН"),
  ver: (document.body.innerText || "").includes("33.0"),
}));
ok("машин ровно 1187 (137+50+1000)", r.ekb33 === 1187, "EKB33=" + r.ekb33);
ok("EKB32 тоже 1187 (счётчик исправлен)", r.ekb32 === 1187, "EKB32=" + r.ekb32);
ok("EKB31 жив (карьера)", r.ekb31 === "object");
ok("меню с версией 33.0", r.menu && r.ver);
ok("нет pageerror", errs.length === 0, errs[0] || "");
console.log("  ℹ загрузка:", loadSec, "с");
ok("загрузка ≤ 20 с", loadSec <= 20, loadSec + " с");
// оптимизация применилась (мобильный контекст → bimka_dop1 сохранён)
const dop = await page.evaluate(() => { try { return JSON.parse(localStorage.getItem("bimka_dop1") || "{}"); } catch { return {}; } });
ok("оптимизация мобилок (rs<100, без травы/теней)", dop.rs && dop.rs <= 85 && dop.grass === 0, JSON.stringify({ rs: dop.rs, grass: dop.grass, trafK: dop.trafK }));
// лента машин в меню: 1136 кнопок, есть иномарки
const strip = await page.evaluate(() => {
  const l = document.getElementById("mls_");
  if (!l) return { n: -1, txt: "" };
  const b = [...l.querySelectorAll("button")];
  return { n: b.length, txt: b.map((x) => x.getAttribute("aria-label") || "").join("|") };
});
ok("лента машин: ≥1187 кнопок", strip.n >= 1187, "n=" + strip.n);
ok("Toyota в ленте", strip.txt.includes("Toyota"), "");
ok("BMW в ленте", strip.txt.includes("BMW"), "");
ok("Porsche в ленте", strip.txt.includes("Porsche"), "");
ok("Lada в ленте (32.0 на месте)", /Lada|ВАЗ/.test(strip.txt), "");
// гараж: открыть и проверить
const found = await page.evaluate(() => {
  const b = [...document.querySelectorAll("button")].find((x) => /Гараж/.test(x.textContent || ""));
  if (b) { b.click(); return true; }
  return false;
});
await sleep(2500);
const txt = await page.evaluate(() => (document.body.innerText || ""));
ok("гараж открылся", found);
ok("ВАЗ-2101 «Копейка» доступен (лента)", txt.includes("из 1187") || strip.txt.includes("Копейка"));
await page.screenshot({ path: "screenshots/bimka-33.0-garage.png" });
ok("нет pageerror в конце", errs.length === 0, errs[0] || "");
console.log("\nИТОГ:", A.filter((x) => !x[1]).length + " провалов из " + A.length);
await browser.close(); server.close();
process.exit(A.some((x) => !x[1]) ? 1 : 0);
