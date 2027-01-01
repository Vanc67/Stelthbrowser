// Запуск в ПОРТРЕТЕ (как в момент, когда ломало игру) — игра должна подняться без текста исходника
import puppeteer from "puppeteer-core";
import chromium from "@sparticuz/chromium";
const browser = await puppeteer.launch({
  executablePath: await chromium.executablePath(), headless: true,
  args: [...chromium.args.filter((a) => a !== "--single-process"), "--no-sandbox",
    "--allow-file-access-from-files", "--allow-file-access",
    "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--mute-audio"],
  defaultViewport: { width: 430, height: 900, isMobile: true, hasTouch: true }, // ПОРТРЕТ
});
const page = await browser.newPage();
const errs = [];
page.on("pageerror", (e) => errs.push(String(e).slice(0, 200)));
await page.goto("file://" + new URL("../bimka/www/index.html", import.meta.url).pathname, { waitUntil: "domcontentloaded", timeout: 90000 });
await new Promise(r => setTimeout(r, 8000));
const r = await page.evaluate(() => ({
  ekb: typeof window.EKB31,
  text: (document.body.innerText || "").slice(0, 160).replace(/\n+/g, " / "),
  plaintext: !!document.querySelector("plaintext"),
  doctypeVisible: (document.body.innerText || "").includes("<!DOCTYPE"),
}));
console.log(JSON.stringify(r, null, 1));
console.log("portrait:", r.ekb === "object" && !r.plaintext && !r.doctypeVisible ? "PASS" : "FAIL", "| pageerror:", errs.length ? errs[0] : "нет");
await browser.close();
process.exit(r.ekb === "object" && !r.plaintext && !r.doctypeVisible ? 0 : 1);
