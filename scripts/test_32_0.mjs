// Тест 32.0: 50 новых машин, ВАЗ, оптимизация мобилок, работоспособность игры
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
await page.goto(`http://127.0.0.1:${server.address().port}/`, { waitUntil: "domcontentloaded", timeout: 120000 });
await sleep(9000);
const A = [];
const ok = (n, c, x) => { A.push([n, !!c, x]); console.log(c ? "  ✓" : "  ✗", n, x ?? ""); };
const r = await page.evaluate(() => ({
  ekb32: window.EKB32 ? window.EKB32.count : -1,
  ekb31: typeof window.EKB31,
  menu: (document.body.innerText || "").includes("БИМКА НА ТЕЛЕФОН"),
  ver: (document.body.innerText || "").includes("34.0"),
}));
ok("машин ≥ 113 (63+50)", r.ekb32 >= 113, "count=" + r.ekb32);
ok("EKB31 жив", r.ekb31 === "object");
ok("меню с версией 34.0 (текущая)", r.menu && r.ver);
ok("нет pageerror", errs.length === 0, errs[0] || "");
// оптимизация применилась (мобильный контекст → bimka_dop1 сохранён)
const dop = await page.evaluate(() => { try { return JSON.parse(localStorage.getItem("bimka_dop1") || "{}"); } catch { return {}; } });
ok("оптимизация мобилок (rs<100, без травы/теней)", dop.rs && dop.rs <= 85 && dop.grass === 0, JSON.stringify({ rs: dop.rs, grass: dop.grass, trafK: dop.trafK }));
// ВАЗ в списке машин: открыть гараж? дешевле — проверить через EKB31.dev.cars недоступно для vaz; проверим через UI гаража
await evGarage(page, A);
async function evGarage(page, A) {
  // кнопка Гараж в меню
  const found = await page.evaluate(() => {
    const b = [...document.querySelectorAll("button")].find((x) => /Гараж/.test(x.textContent || ""));
    if (b) { b.click(); return true; }
    return false;
  });
  await sleep(2500);
  const txt = await page.evaluate(() => (document.body.innerText || ""));
  ok("гараж открылся", found);
  ok("ВАЗ-2101 «Копейка» в гараже", txt.includes("Копейка"));
  ok("Нива в гараже", txt.includes("Нива") || txt.includes("Niva"));
  ok("КамАЗ в гараже", txt.includes("КамАЗ"));
  ok("Гранта в гараже", txt.includes("Гранта"));
  await page.screenshot({ path: "screenshots/bimka-32.0-garage.png" });
}
ok("нет pageerror в конце", errs.length === 0, errs[0] || "");
console.log("\nИТОГ:", A.filter((x) => !x[1]).length + " провалов из " + A.length);
await browser.close(); server.close();
process.exit(A.some((x) => !x[1]) ? 1 : 0);
