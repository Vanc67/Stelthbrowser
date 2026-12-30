// Скриншоты игры: поднимает dist/ на локальном сервере и открывает игру
// в headless Chromium (SwiftShader WebGL) — и на "десктопе", и на "телефоне".
// Запуск: npm run build && npm run shots
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import { existsSync, mkdirSync } from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import puppeteer from "puppeteer-core";
import chromium from "@sparticuz/chromium";
import { ensureNssLibs } from "./ensure_nss_libs.mjs";

// headless Chromium нужны системные NSS-библиотеки — подложим собранные локально
if (!process.env.LD_LIBRARY_PATH?.includes("nssbuild")) {
  const libDir = await ensureNssLibs();
  process.env.LD_LIBRARY_PATH = libDir + (process.env.LD_LIBRARY_PATH ? ":" + process.env.LD_LIBRARY_PATH : "");
  console.log("LD_LIBRARY_PATH +=", libDir);
}

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const DIST = path.join(ROOT, "dist");
const OUT = path.join(ROOT, "screenshots");
mkdirSync(OUT, { recursive: true });

const MIME = {
  ".html": "text/html; charset=utf-8", ".js": "text/javascript", ".css": "text/css",
  ".json": "application/json", ".bin": "application/octet-stream", ".png": "image/png",
  ".webmanifest": "application/manifest+json", ".ico": "image/x-icon", ".map": "application/json",
};

const server = createServer(async (req, res) => {
  try {
    let p = decodeURIComponent(new URL(req.url, "http://x").pathname);
    if (p === "/") p = "/index.html";
    if (p.includes("..")) throw new Error("bad path");
    const file = path.join(DIST, p);
    const data = await readFile(file);
    res.writeHead(200, { "content-type": MIME[path.extname(file)] || "application/octet-stream", "cache-control": "no-store" });
    res.end(data);
  } catch {
    res.writeHead(404);
    res.end("not found");
  }
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const base = `http://127.0.0.1:${server.address().port}`;
console.log("serving", DIST, "at", base);

const exe = await chromium.executablePath();
const browser = await puppeteer.launch({
  executablePath: exe,
  headless: true,
  args: [
    ...chromium.args.filter((a) => a !== "--single-process"),
    "--no-sandbox", "--disable-setuid-sandbox", "--disable-gpu-sandbox",
    "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--ignore-gpu-blocklist",
    "--autoplay-policy=no-user-gesture-required", "--mute-audio",
    "--force-color-profile=srgb", "--window-size=1600,900",
  ],
  defaultViewport: { width: 1600, height: 900 },
});

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const shot = (page, name) => page.screenshot({ path: path.join(OUT, name) }).then(() => console.log("📸", name));
const webgl2 = await (await browser.newPage()).evaluate(() => !!document.createElement("canvas").getContext("webgl2"));
console.log("WebGL2 in headless:", webgl2);

async function openGame(viewport, mobile, quality = 1) {
  const page = await browser.newPage();
  await page.setViewport({ ...viewport, deviceScaleFactor: mobile ? 2 : 1, isMobile: mobile, hasTouch: mobile });
  // фиксируем качество графики, чтобы автотюнер не снижал его на медленном SwiftShader
  await page.evaluateOnNewDocument((s) => { try { localStorage.setItem("ekb-drive", JSON.stringify(s)); } catch {} },
    { quality, auto: false, tod: 11.5, cycle: true, weather: 1, car: 0, color: 0 });
  page.on("pageerror", (e) => console.log("[pageerror]", String(e).slice(0, 300)));
  await page.goto(base + "/", { waitUntil: "domcontentloaded", timeout: 90000 });
  await page.waitForFunction(() => window.game && window.game.net, { timeout: 120000, polling: 500 });
  // ждём, пока район вокруг старта построится (кнопка станет «ПОЕХАЛИ»)
  await page.waitForFunction(
    () => [...document.querySelectorAll("button")].some((b) => /ПОЕХАЛИ|Продолжить/.test(b.textContent || "")),
    { timeout: 240000, polling: 1000 }
  );
  return page;
}

const clickPlay = (page) =>
  page.evaluate(() => {
    const b = [...document.querySelectorAll("button")].find((x) => /ПОЕХАЛИ|Продолжить/.test(x.textContent || ""));
    if (b) b.click();
  });
const ev = (page, fn, ...args) => page.evaluate(fn, ...args);

// ---------- Десктоп 1600x900 ----------
{
  const page = await openGame({ width: 1600, height: 900 }, false, 1);
  await sleep(1500);
  await shot(page, "01-menu-desktop.png");
  await clickPlay(page);
  await sleep(2500);
  // едем вперёд и чуть поворачиваем
  await page.keyboard.down("KeyW");
  await sleep(5000);
  await page.keyboard.down("KeyA");
  await sleep(1200);
  await page.keyboard.up("KeyA");
  await sleep(2500);
  await shot(page, "02-drive-day-desktop.png");

  // салон
  await ev(page, () => { window.game.view = 2; });
  await sleep(1500);
  await shot(page, "03-interior-desktop.png");
  await ev(page, () => { window.game.view = 0; });

  // ночной город с фарами
  await ev(page, () => { const g = window.game; g.settings.tod = 21.5; g.settings.cycle = false; });
  await sleep(2500);
  await shot(page, "04-night-desktop.png");

  // метель на закате, Плотинка
  await ev(page, () => { const g = window.game; g.settings.tod = 16.8; g.settings.weather = 2; g.teleport(56.8383, 60.6085); });
  await sleep(6000);
  await shot(page, "05-blizzard-plotinka-desktop.png");

  // такси: взяли заказ
  await ev(page, () => { const g = window.game; g.settings.weather = 1; g.toggleTaxi(); });
  await sleep(2500);
  await shot(page, "06-taxi-mission-desktop.png");

  // карта города (M)
  await page.keyboard.press("KeyM");
  await sleep(2000);
  await shot(page, "07-bigmap-desktop.png");
  await page.keyboard.press("Escape");
  await sleep(800);

  // вид с высоты
  await ev(page, () => { const g = window.game; g.view = 3; g.settings.tod = 12; });
  await sleep(2000);
  await shot(page, "08-aerial-desktop.png");
  await page.close();
}

// ---------- Телефон 844x390 (landscape), сенсорный ----------
{
  const page = await openGame({ width: 844, height: 390 }, true, 0);
  await sleep(1500);
  await shot(page, "09-menu-phone.png");
  await clickPlay(page);
  await sleep(2500);
  // "нажимаем" ГАЗ пальцем — через игровой touch-набор
  await ev(page, () => { window.game.touch.add("KeyW"); });
  await sleep(5000);
  await ev(page, () => { window.game.touch.delete("KeyW"); window.game.steerAxis = 0.4; });
  await sleep(1500);
  await ev(page, () => { window.game.steerAxis = 0; });
  await sleep(1200);
  await shot(page, "10-drive-phone.png");

  // карта на телефоне
  await page.keyboard.press("KeyM").catch(() => {});
  await ev(page, () => window.dispatchEvent(new KeyboardEvent("keydown", { code: "KeyM" })));
  await sleep(1500);
  await shot(page, "11-bigmap-phone.png");
  await page.close();
}

await browser.close();
server.close();
console.log("done →", OUT);
