// Оболочка для Windows: игра и карта лежат внутри приложения, свой сервер не нужен.
const { app, BrowserWindow, protocol, net, Menu } = require("electron");
const path = require("path");
const { pathToFileURL } = require("url");

protocol.registerSchemesAsPrivileged([{ scheme: "app", privileges: { standard: true, secure: true, supportFetchAPI: true, stream: true } }]);
app.commandLine.appendSwitch("autoplay-policy", "no-user-gesture-required");
app.commandLine.appendSwitch("ignore-gpu-blocklist");
app.commandLine.appendSwitch("force_high_performance_gpu");

app.whenReady().then(() => {
  const root = path.join(__dirname, "dist");
  protocol.handle("app", (request) => {
    let p = decodeURIComponent(new URL(request.url).pathname);
    if (p === "/") p = "/index.html";
    const file = path.normalize(path.join(root, p));
    if (!file.startsWith(root)) return new Response("forbidden", { status: 403 });
    return net.fetch(pathToFileURL(file).toString());
  });
  Menu.setApplicationMenu(null);
  const win = new BrowserWindow({
    width: 1600, height: 900, backgroundColor: "#0b1020", title: "Екатеринбург за рулём",
    show: false, webPreferences: { backgroundThrottling: true },
  });
  win.once("ready-to-show", () => { win.maximize(); win.show(); });
  win.webContents.on("before-input-event", (e, input) => {
    if (input.type === "keyDown" && input.key === "F11") { win.setFullScreen(!win.isFullScreen()); e.preventDefault(); }
  });
  win.webContents.setWindowOpenHandler(() => ({ action: "deny" }));
  win.loadURL("app://game/index.html");
});
app.on("window-all-closed", () => app.quit());
