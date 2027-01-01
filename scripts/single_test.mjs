// Тест единого HTML: file://, портрет, звук из data-URI, меню
import puppeteer from "puppeteer-core";
import chromium from "@sparticuz/chromium";
const browser = await puppeteer.launch({
  executablePath: await chromium.executablePath(), headless: true,
  args: [...chromium.args.filter((a) => a !== "--single-process"), "--no-sandbox",
    "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--mute-audio"],
  defaultViewport: { width: 430, height: 900, isMobile: true, hasTouch: true },
});
const page = await browser.newPage();
const errs = [];
page.on("pageerror", (e) => errs.push(String(e).slice(0, 200)));
await page.goto("file://" + new URL("../release/Bimka-31.6-single.html", import.meta.url).pathname, { waitUntil: "domcontentloaded", timeout: 120000 });
await new Promise(r => setTimeout(r, 12000));
const r = await page.evaluate(() => ({
  ekb: typeof window.EKB31,
  snd: window.SND_BIN ? window.SND_BIN.byteLength : 0,
  sndUri: !!window.SND_DATA_URI,
  menu: (document.body.innerText || "").includes("БИМКА НА ТЕЛЕФОН"),
  plaintext: !!document.querySelector("plaintext"),
  source: (document.body.innerText || "").includes("<!DOCTYPE"),
}));
console.log(JSON.stringify(r));
console.log("SINGLE_HTML:", r.ekb === "object" && r.snd === 8821246 && r.menu && !r.plaintext && !r.source ? "PASS" : "FAIL", "| pageerror:", errs.length ? errs[0] : "нет");
await browser.close();
process.exit(r.ekb === "object" && r.snd === 8821246 && r.menu && !r.plaintext && !r.source ? 0 : 1);
