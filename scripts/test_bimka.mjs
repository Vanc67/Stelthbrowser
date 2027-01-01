// Smoke-test игры «Бимка 31.5 DOP» из assets/www APK в headless Chromium.
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import path from "node:path";
import puppeteer from "puppeteer-core";
import chromium from "@sparticuz/chromium";

const WWW = process.argv[2] || new URL("../bimka/www", import.meta.url).pathname;
const MIME = {
  ".html": "text/html; charset=utf-8", ".js": "text/javascript", ".css": "text/css",
  ".json": "application/json", ".bin": "application/octet-stream", ".png": "image/png",
  ".webp": "image/webp", ".jpg": "image/jpeg", ".webmanifest": "application/manifest+json",
};
const server = createServer(async (req, res) => {
  try {
    let p = decodeURIComponent(new URL(req.url, "http://x").pathname);
    if (p === "/") p = "/index.html";
    if (p.includes("..")) throw new Error("bad path");
    const data = await readFile(path.join(WWW, p));
    res.writeHead(200, { "content-type": MIME[path.extname(p)] || "application/octet-stream", "cache-control": "no-store" });
    res.end(data);
  } catch {
    res.writeHead(404); res.end("not found");
  }
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const base = `http://127.0.0.1:${server.address().port}`;
console.log("serving", WWW, "at", base);

const exe = await chromium.executablePath();
const browser = await puppeteer.launch({
  executablePath: exe, headless: true,
  args: [
    ...chromium.args.filter((a) => a !== "--single-process"),
    "--no-sandbox", "--disable-setuid-sandbox", "--disable-gpu-sandbox",
    "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--ignore-gpu-blocklist",
    "--autoplay-policy=no-user-gesture-required", "--mute-audio", "--window-size=844,390",
  ],
  defaultViewport: { width: 844, height: 390, isMobile: true, hasTouch: true, deviceScaleFactor: 1 },
});
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const page = await browser.newPage();
page.on("pageerror", (e) => console.log("[pageerror]", String(e).slice(0, 400)));
page.on("console", (m) => { if (m.type() === "error" || m.type() === "warning") console.log("[console]", m.type(), m.text().slice(0, 300)); });
page.on("requestfailed", (r) => console.log("[reqfail]", r.url().slice(0, 120), r.failure()?.errorText));

await page.goto(base + "/", { waitUntil: "domcontentloaded", timeout: 90000 });
await sleep(6000);
const state1 = await page.evaluate(() => ({
  title: document.title,
  canvas: [...document.querySelectorAll("canvas")].map(c => ({ id: c.id, w: c.width, h: c.height })),
  buttons: [...document.querySelectorAll("button")].map(b => (b.id || "") + "|" + (b.textContent || "").trim().slice(0, 40)).slice(0, 40),
  bodySnippet: (document.body.innerText || "").slice(0, 500).replace(/\n+/g, " / "),
}));
console.log("STATE:", JSON.stringify(state1, null, 1).slice(0, 3000));
await page.screenshot({ path: "/tmp/bimka_menu.png" }).then(() => console.log("shot menu"));

// WebGL живой?
const gl = await page.evaluate(() => {
  const c = document.querySelector("canvas");
  if (!c) return "no canvas";
  return !!(c.getContext("webgl2") || c.getContext("webgl"));
});
console.log("WebGL present:", gl);
await browser.close(); server.close();
console.log("TEST_DONE");
