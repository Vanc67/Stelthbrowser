// Звук через HTTP с MIME-картой обвязки (bimka.local): SND_BIN должен загрузиться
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
    res.writeHead(200, { "content-type": MIME[path.extname(p)] || "application/octet-stream",
      "access-control-allow-origin": "*", "cache-control": "no-store" });
    res.end(data);
  } catch { res.writeHead(404); res.end(); }
});
await new Promise((r) => server.listen(0, "127.0.0.1", r));
const browser = await puppeteer.launch({
  executablePath: await chromium.executablePath(), headless: true,
  args: [...chromium.args.filter((a) => a !== "--single-process"), "--no-sandbox",
    "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--mute-audio"],
  defaultViewport: { width: 900, height: 430 },
});
const page = await browser.newPage();
page.on("console", (m) => { if (m.type() === "warning" && m.text().includes("snd.bin")) console.log("[snd warn]", m.text().slice(0, 120)); });
await page.goto(`http://127.0.0.1:${server.address().port}/`, { waitUntil: "domcontentloaded", timeout: 90000 });
await new Promise(r => setTimeout(r, 9000));
const r = await page.evaluate(() => ({ snd: window.SND_BIN ? window.SND_BIN.byteLength : 0, ekb: typeof window.EKB31 }));
console.log("HTTP_MIME_TEST:", JSON.stringify(r), r.snd > 8000000 ? "PASS" : "FAIL");
await browser.close(); server.close();
process.exit(r.snd > 8000000 ? 0 : 1);
