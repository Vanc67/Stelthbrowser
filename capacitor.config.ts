import type { CapacitorConfig } from "@capacitor/cli";

const config: CapacitorConfig = {
  appId: "ru.ekbdrive.game",
  appName: "Екатеринбург за рулём",
  webDir: "dist",
  // Готовый веб-билд (dist/index.html + dist/city/*) вкладывается прямо в APK —
  // никакого внешнего сервера и интернета в игре не нужно.
  bundledWebRuntime: false,
  android: {
    // Игра рассчитана на горизонтальную ориентацию; телефон блокируем в landscape.
    // Раскомментируйте, если нужен и портретный режим:
    // screenOrientation: "sensorLandscape",
    allowMixedContent: false,
    backgroundColor: "#0b1020",
    buildOptions: {
      releaseType: "AAB",
    },
    webContentsDebuggingEnabled: false,
  },
  ios: {
    contentInset: "always",
  },
  plugins: {
    SplashScreen: {
      backgroundColor: "#0b1020",
      launchAutoHide: true,
      androidSplashResourceName: "splash",
      showSpinner: false,
    },
  },
  server: {
    // Весь город лежит внутри приложения (assets), но на случай dev-сервера:
    // androidScheme: "https",
  },
};

export default config;
