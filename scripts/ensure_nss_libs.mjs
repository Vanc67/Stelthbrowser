// Headless Chromium (@sparticuz/chromium) в "голом" Linux-контейнере не находит
// системные libnss3/libnspr4. Эта функция скачивает исходники NSS/NSPR
// с GitHub и собирает их (нужны gcc, make, python3 и `pip install gyp-next ninja`).
// Возвращает путь к каталогу с libnss3.so — его надо подставить в LD_LIBRARY_PATH.
import { existsSync, mkdirSync } from "node:fs";
import { execSync } from "node:child_process";
import path from "node:path";
import os from "node:os";

const CANDIDATES = [
  process.env.NSS_LIB_DIR,
  "/tmp/nssbuild/dist/Debug/lib",
  "/tmp/nssbuild/dist/Release/lib",
  path.join(os.tmpdir(), "nssbuild/dist/Debug/lib"),
].filter(Boolean);

export async function ensureNssLibs() {
  for (const dir of CANDIDATES) if (existsSync(path.join(dir, "libnss3.so"))) return dir;

  const root = "/tmp/nssbuild";
  console.log("NSS libs not found — building from mozilla/nss + mozilla/nspr (one-time, ~1 min)…");
  execSync(`rm -rf ${root} && mkdir -p ${root} && cd ${root} \
    && curl -sL -o nss.tgz https://codeload.github.com/mozilla/nss/tar.gz/refs/heads/main \
    && curl -sL -o nspr.tgz https://codeload.github.com/mozilla/nspr/tar.gz/refs/heads/main \
    && tar xzf nss.tgz && tar xzf nspr.tgz && mv nss-main nss && mv nspr-main nspr`, { stdio: "inherit" });
  try {
    execSync("pip install --break-system-packages -q gyp-next ninja || pip install -q gyp-next ninja", { shell: "/bin/bash", stdio: "inherit" });
  } catch { /* возможно, уже стоят */ }
  // signtool может не собраться без zlib.h — он нам не нужен, игнорируем код ошибки
  execSync("cd /tmp/nssbuild/nss && ./build.sh --disable-tests || true", { stdio: "inherit", timeout: 900000 });
  for (const rel of ["dist/Debug/lib", "dist/Release/lib"]) {
    const dir = path.join(root, rel);
    if (existsSync(path.join(dir, "libnss3.so"))) return dir;
  }
  throw new Error("NSS build finished but libnss3.so not found — see log above");
}
