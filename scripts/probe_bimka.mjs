// Рантайм-проба: что из внутренностей игры доступно снаружи.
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
    "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--mute-audio"],
  defaultViewport: { width: 900, height: 420 },
});
const page = await browser.newPage();
page.on("pageerror", (e) => console.log("[pageerror]", String(e).slice(0, 200)));
await page.goto(`http://127.0.0.1:${server.address().port}/`, { waitUntil: "domcontentloaded", timeout: 90000 });
await new Promise(r => setTimeout(r, 6000));

const probe = await page.evaluate(() => {
  const names = ["SAVE", "G", "CARS", "FOLKS", "DOP", "OP", "ST", "PHN", "MNM", "SND", "MV", "SRV", "GOD",
    "earn", "pay", "save", "say", "rub", "monT", "nutT", "stage", "garage", "drawShop", "carOr", "mvPut", "mvOn",
    "flOwn", "launchFW", "hAt", "vadd", "GT", "CE", "ic", "$"];
  const out = {};
  for (const n of names) {
    try { out[n] = typeof eval(n); } catch { out[n] = "<нет>"; }
  }
  return out;
});
console.log(JSON.stringify(probe, null, 1));
await browser.close(); server.close();
