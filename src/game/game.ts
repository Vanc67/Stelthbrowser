import * as THREE from "three";
import { World } from "./world";
import { Actors, Net, Person, buildPerson, walkPose, sitPose, signalState } from "./actors";
import { SPECS, Spec, Vehicle, buildVehicle, buildInterior, samoyed } from "./vehicles";
import { Sound } from "./audio";
import { clamp, lerp } from "./util";
import { glowTex } from "./textures";

export const DISTRICTS: [string, number, number][] = [
  ["Центр · Площадь 1905 года", 56.8377, 60.5935], ["Плотинка", 56.8383, 60.6085], ["Уралмаш", 56.889, 60.594], ["Эльмаш", 56.887, 60.645],
  ["Пионерский", 56.859, 60.637], ["Втузгородок", 56.843, 60.655], ["ЖБИ", 56.829, 60.672], ["ВИЗ", 56.835, 60.545], ["Заречный", 56.855, 60.562],
  ["Сортировка", 56.874, 60.535], ["Юго-Западный", 56.798, 60.548], ["Академический", 56.787, 60.513], ["Широкая Речка", 56.815, 60.498],
  ["Автовокзал", 56.812, 60.61], ["Ботаника", 56.795, 60.633], ["Вторчермет", 56.779, 60.625], ["Уктус", 56.766, 60.645], ["Елизавет", 56.766, 60.69], ["Химмаш", 56.74, 60.7],
];

export type Settings = { quality: number; auto: boolean; tod: number; cycle: boolean; weather: number; car: number; color: number };
export type Hud = {
  speed: number; gear: string; street: string; district: string; fps: number; view: string; money: number; rides: number;
  mission: string; dist: number; toast: string; radio: string; station: string; clock: string; level: number; loading: number;
};
const QUALITY = [
  { ratio: 0.7, radius: 2, shadows: false, map: 0, cars: 10, peds: 16, snow: 900 },
  { ratio: 1, radius: 2, shadows: true, map: 1024, cars: 18, peds: 30, snow: 2500 },
  { ratio: 1.5, radius: 3, shadows: true, map: 2048, cars: 28, peds: 46, snow: 4500 },
];
const VIEWS = ["Сзади", "Сзади дальше", "Из салона", "С высоты"];
const STEP = 1 / 120;

type Car = { x: number; z: number; y: number; h: number; vx: number; vz: number; r: number; steer: number; pitch: number; roll: number };
type Taxi = {
  state: "off" | "pickup" | "boarding" | "ride" | "exit"; person?: Person; sitting?: Person; inside?: Person;
  tx: number; tz: number; name: string; t: number; from: THREE.Vector3; fare: number;
};

export class Game {
  renderer: THREE.WebGLRenderer;
  scene = new THREE.Scene();
  inScene = new THREE.Scene();
  camera = new THREE.PerspectiveCamera(62, 1, 0.6, 2200);
  inCamera = new THREE.PerspectiveCamera(70, 1, 0.02, 20);
  world: World;
  actors!: Actors;
  net!: Net;
  sound = new Sound();
  keys = new Set<string>();
  touch = new Set<string>();
  /** Аналоговый руль с сенсорного экрана: -1 (влево) … 1 (вправо). */
  steerAxis = 0;
  paused = true;
  spec!: Spec;
  private vehicle!: Vehicle;
  private interior!: ReturnType<typeof buildInterior>;
  private inRoot = new THREE.Group();
  private carRoot = new THREE.Group();
  private car: Car = { x: 0, z: 0, y: 0, h: 0, vx: 0, vz: 0, r: 0, steer: 0, pitch: 0, roll: 0 };
  private prev: Car = { ...this.car };
  private sun = new THREE.DirectionalLight(0xffffff, 2);
  private hemi = new THREE.HemisphereLight(0xcfe0ff, 0x8a8780, 1);
  private inSun = new THREE.DirectionalLight(0xffffff, 1);
  private inHemi = new THREE.HemisphereLight(0xdfe8ff, 0x555048, 1);
  private sky: THREE.Mesh;
  private skyU = { top: { value: new THREE.Color() }, bottom: { value: new THREE.Color() } };
  private stars: THREE.Points;
  private snow: THREE.Points;
  private heads: THREE.SpotLight[] = [];
  private beam: THREE.Mesh;
  private marker: THREE.Mesh;
  private skid!: THREE.Mesh;
  private skidI = 0;
  private skidLast: (number[] | null)[] = [null, null];
  private puffs!: THREE.Points;
  private puffData: number[][] = [];
  private raf = 0;
  private last = 0;
  private acc = 0;
  private time = 0;
  view = 0;
  private look = { yaw: 0, pitch: 0, drag: false, idle: 0 };
  private camH = 0;
  private camPos = new THREE.Vector3();
  private shake = 0;
  private rpm = 900;
  private gear = "N";
  private slip = 0;
  private throttle = 0;
  money = 0;
  rides = 0;
  private taxi: Taxi = { state: "off", tx: 0, tz: 0, name: "", t: 0, from: new THREE.Vector3(), fare: 0 };
  route: number[][] = [];
  private routeT = 0;
  private toastText = "";
  private toastT = 0;
  private fps = 60;
  private fpsT = 0;
  private frames = 0;
  private good = 0;
  level = 2;
  private hudT = 0;
  private street = "";
  private loaded = false;
  private snap = true;
  private cleanup: (() => void)[] = [];

  constructor(private canvas: HTMLCanvasElement, private nav: HTMLCanvasElement, public settings: Settings, private onHud: (h: Hud) => void) {
    this.renderer = new THREE.WebGLRenderer({ canvas, antialias: true, powerPreference: "high-performance" });
    this.renderer.autoClear = false;
    this.renderer.toneMapping = THREE.ACESFilmicToneMapping;
    this.renderer.shadowMap.type = THREE.PCFSoftShadowMap;
    this.world = new World(new URL("city/", document.baseURI).href, Math.min(8, this.renderer.capabilities.getMaxAnisotropy()));
    this.scene.fog = new THREE.Fog(0xbfd0e0, 200, 1400);
    this.scene.add(this.world.root, this.hemi, this.sun, this.sun.target, this.carRoot);
    this.inScene.add(this.inHemi, this.inSun, this.inRoot, this.inSun.target);

    // окружение для отражений на кузове
    const env = new THREE.Scene();
    env.add(new THREE.Mesh(new THREE.SphereGeometry(10, 24, 12), new THREE.ShaderMaterial({ side: THREE.BackSide,
      vertexShader: "varying vec3 p; void main(){p=position; gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}",
      fragmentShader: "varying vec3 p; void main(){float h=p.y/10.; vec3 c=h>0.?mix(vec3(.85,.9,1.),vec3(.25,.45,.8),h):mix(vec3(.55,.56,.58),vec3(.2),-h*3.); c+=step(.93,sin(atan(p.z,p.x)*6.))*step(0.,h)*step(h,.25)*.3; gl_FragColor=vec4(c,1.);}" })));
    const pm = new THREE.PMREMGenerator(this.renderer);
    const envTex = pm.fromScene(env, 0.02).texture;
    this.scene.environment = this.inScene.environment = envTex;
    pm.dispose();

    this.sky = new THREE.Mesh(new THREE.SphereGeometry(1800, 24, 12), new THREE.ShaderMaterial({ side: THREE.BackSide, depthWrite: false, fog: false, uniforms: this.skyU,
      vertexShader: "varying vec3 p; void main(){p=position; gl_Position=projectionMatrix*modelViewMatrix*vec4(position,1.);}",
      fragmentShader: "uniform vec3 top; uniform vec3 bottom; varying vec3 p; void main(){gl_FragColor=vec4(mix(bottom,top,pow(clamp(p.y/900.,0.,1.),.7)),1.);\n#include <tonemapping_fragment>\n#include <colorspace_fragment>\n}" }));
    this.sky.renderOrder = -10;
    const sp: number[] = [];
    for (let i = 0; i < 900; i++) { const a = Math.random() * 6.283, e = Math.random() * 1.4 + 0.08; sp.push(Math.cos(a) * Math.cos(e) * 1700, Math.sin(e) * 1700, Math.sin(a) * Math.cos(e) * 1700); }
    this.stars = new THREE.Points(new THREE.BufferGeometry().setAttribute("position", new THREE.Float32BufferAttribute(sp, 3)),
      new THREE.PointsMaterial({ color: 0xffffff, size: 1.6, sizeAttenuation: false, transparent: true, fog: false, depthWrite: false }));
    const fl = new Float32Array(4500 * 3);
    for (let i = 0; i < fl.length; i += 3) { fl[i] = Math.random() * 60; fl[i + 1] = Math.random() * 30; fl[i + 2] = Math.random() * 60; }
    this.snow = new THREE.Points(new THREE.BufferGeometry().setAttribute("position", new THREE.BufferAttribute(fl, 3)),
      new THREE.PointsMaterial({ color: 0xffffff, size: 0.11, map: glowTex("255,255,255"), transparent: true, depthWrite: false }));
    this.snow.frustumCulled = false;
    this.scene.add(this.sky, this.stars, this.snow);

    for (let i = 0; i < 2; i++) {
      const s = new THREE.SpotLight(0xfff2d8, 0, 70, 0.52, 0.65, 1.1);
      this.heads.push(s);
      this.scene.add(s, s.target);
    }
    this.beam = new THREE.Mesh(new THREE.PlaneGeometry(1, 1), new THREE.MeshBasicMaterial({ map: glowTex("255,240,210"), transparent: true, depthWrite: false, blending: THREE.AdditiveBlending, polygonOffset: true, polygonOffsetFactor: -8, polygonOffsetUnits: -16 }));
    this.scene.add(this.beam);
    this.marker = new THREE.Mesh(new THREE.CylinderGeometry(2.2, 2.2, 40, 24, 1, true), new THREE.MeshBasicMaterial({ color: 0xffc400, transparent: true, opacity: 0.3, side: THREE.DoubleSide, depthWrite: false, blending: THREE.AdditiveBlending }));
    this.marker.visible = false;
    this.scene.add(this.marker);
    this.initFx();
    this.bind();
  }

  async init(progress: (s: string) => void) {
    progress("Загружаю карту Екатеринбурга…");
    await this.world.init();
    progress("Строю дорожную сеть…");
    this.net = new Net(this.world.road);
    this.actors = new Actors(this.world, this.net, new Net(this.world.tram));
    this.scene.add(this.actors.group);
    this.setCar(this.settings.car, this.settings.color);
    this.applyQuality(this.settings.quality);
    this.teleport(56.83795, 60.6003);
    this.last = performance.now();
    this.raf = requestAnimationFrame(this.loop);
  }

  dispose() {
    cancelAnimationFrame(this.raf);
    this.cleanup.forEach((f) => f());
    this.sound.dispose();
    this.renderer.dispose();
  }

  private bind() {
    const on = (t: EventTarget, ev: string, fn: (e: any) => void) => {
      t.addEventListener(ev, fn);
      this.cleanup.push(() => t.removeEventListener(ev, fn));
    };
    on(window, "keydown", (e: KeyboardEvent) => {
      if ((e.target as HTMLElement).tagName === "INPUT") (e.target as HTMLElement).blur();
      if (["Space", "ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight"].includes(e.code)) e.preventDefault();
      this.keys.add(e.code);
      if (e.repeat || this.paused) return;
      if (e.code === "KeyC" || e.code === "KeyV") this.view = (this.view + 1) % VIEWS.length;
      if (e.code === "KeyH") this.sound.horn();
      if (e.code === "KeyT") this.toggleTaxi();
      if (e.code === "KeyR") this.unstuck();
      if (e.code === "KeyE") this.sound.toggleRadio();
    });
    on(window, "keyup", (e: KeyboardEvent) => this.keys.delete(e.code));
    on(window, "blur", () => this.keys.clear());
    on(this.canvas, "pointerdown", (e: PointerEvent) => { this.look.drag = true; this.canvas.setPointerCapture(e.pointerId); });
    on(this.canvas, "pointerup", () => (this.look.drag = false));
    on(this.canvas, "pointermove", (e: PointerEvent) => {
      if (!this.look.drag) return;
      this.look.yaw -= e.movementX * 0.005;
      this.look.pitch = clamp(this.look.pitch + e.movementY * 0.004, -0.5, 1);
      this.look.idle = 0;
    });
    on(window, "resize", () => this.resize());
    // телефон: адресная строка/клавиатура меняют visual viewport отдельно от window
    if (window.visualViewport) on(window.visualViewport, "resize", () => this.resize());
    on(window, "orientationchange", () => setTimeout(() => this.resize(), 80));
  }

  resize() {
    const w = window.innerWidth, h = window.innerHeight;
    this.renderer.setSize(w, h, false);
    this.camera.aspect = this.inCamera.aspect = w / h;
    this.camera.updateProjectionMatrix();
    this.inCamera.updateProjectionMatrix();
  }

  applyQuality(level: number) {
    this.level = level;
    const q = QUALITY[level];
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio, q.ratio));
    this.renderer.shadowMap.enabled = q.shadows;
    this.sun.castShadow = q.shadows;
    if (q.shadows) {
      this.sun.shadow.mapSize.set(q.map, q.map);
      this.sun.shadow.map?.dispose();
      this.sun.shadow.map = null;
      const c = this.sun.shadow.camera;
      c.left = c.bottom = -70; c.right = c.top = 70; c.near = 1; c.far = 500;
      c.updateProjectionMatrix();
      this.sun.shadow.bias = -0.0004;
      this.sun.shadow.normalBias = 0.6;
    }
    this.world.radius = q.radius;
    this.actors.maxCars = q.cars;
    this.actors.maxPeds = q.peds;
    this.snow.geometry.setDrawRange(0, q.snow);
    this.resize();
  }

  setCar(i: number, color: number) {
    this.settings.car = i;
    this.settings.color = color;
    this.spec = SPECS[i];
    const col = this.spec.colors[color % this.spec.colors.length];
    this.carRoot.clear();
    this.inRoot.clear();
    this.vehicle = buildVehicle(this.spec, col);
    const dog = samoyed();
    const [ex, ey, ez] = this.spec.eye;
    dog.position.set(this.spec.id === "bus" ? -0.6 : this.spec.id === "belaz" ? 1.2 : this.spec.id === "mtz" ? -0.4 : -ex, ey - (this.spec.id === "belaz" || this.spec.id === "bus" ? 0.55 : 0.68), ez);
    dog.scale.setScalar(0.85);
    this.carRoot.add(this.vehicle.group, dog);
    this.interior = buildInterior(this.spec, col, this.nav);
    this.inRoot.add(this.interior.group);
    this.car.vx = this.car.vz = this.car.r = 0;
    this.skidLast = [null, null];
    if (this.taxi.state !== "off") this.stopTaxi();
  }

  teleport(lat: number, lon: number) {
    const m = this.world.meta;
    this.teleportXZ((lon - m.lon0) * 111320 * Math.cos((m.lat0 * Math.PI) / 180), -(lat - m.lat0) * 111320);
  }

  teleportXZ(x: number, z: number) {
    const net = this.net;
    const n = net.nearestNode(x, z, (e) => net.cls(e) >= 1 && net.cls(e) <= 4);
    const k = net.adj[n].find((a) => a.fwd) || net.adj[n][0];
    const dx = net.X[k.to] - net.X[n], dz = net.Z[k.to] - net.Z[n], L = Math.hypot(dx, dz) || 1;
    const off = net.ow(k.e) ? 0 : net.w(k.e) * 0.25, t = Math.min(L * 0.5, 8);
    const c = this.car;
    c.x = net.X[n] + (dx / L) * t - (dz / L) * off;
    c.z = net.Z[n] + (dz / L) * t + (dx / L) * off;
    c.h = this.camH = Math.atan2(dx, dz);
    c.y = this.world.h(c.x, c.z) + 0.15 + net.L[n];
    c.vx = c.vz = c.r = c.pitch = c.roll = 0;
    this.prev = { ...c };
    this.actors.clear();
    this.snap = true;
    this.loaded = false;
    this.route = [];
    if (this.taxi.state !== "off") this.stopTaxi();
  }

  private unstuck() { this.teleportXZ(this.car.x, this.car.z); this.toast("Машина возвращена на дорогу"); }
  toast(s: string) { this.toastText = s; this.toastT = 4.5; }

  // ---------- физика ----------
  private input(code: string[]) { return code.some((c) => this.keys.has(c) || this.touch.has(c)); }

  private physics(dt: number) {
    const c = this.car, s = this.spec;
    this.prev = { ...c };
    const up = this.input(["KeyW", "ArrowUp"]), down = this.input(["KeyS", "ArrowDown"]), hand = this.input(["Space"]);
    const left = this.input(["KeyA", "ArrowLeft"]), right = this.input(["KeyD", "ArrowRight"]);
    let fx = Math.sin(c.h), fz = Math.cos(c.h);
    let vf = c.vx * fx + c.vz * fz;
    const surf = this.world.surface(c.x, c.z, c.y);
    const mu = (surf.road ? 0.92 : 0.66) * (this.settings.weather === 2 ? 0.82 : 1);

    const max = s.steer / (1 + (Math.abs(vf) / 17) ** 2);
    const want = clamp(this.steerAxis + (left ? 1 : 0) - (right ? 1 : 0), -1, 1) * max;
    c.steer += clamp(want - c.steer, -dt * (want === 0 ? 2.6 : 1.5), dt * (want === 0 ? 2.6 : 1.5));

    let a = 0, braking = false;
    if (up && vf > -0.5) a = s.accel * mu * Math.max(0, 1 - (vf / s.vmax) ** 2);
    else if (up) { a = s.brake * mu; braking = true; }
    if (down && vf > 0.5) { a = -s.brake * mu; braking = true; }
    else if (down) a = -s.accel * 0.5 * Math.max(0, 1 - (-vf / 9) ** 2);
    if (this.paused) { a = 0; braking = true; }
    this.throttle = up ? 1 : down && vf < 0.5 ? 0.6 : 0;
    const roll = surf.road ? 0.25 : 1.2;
    const drag = vf === 0 ? 0 : Math.sign(vf) * Math.min(Math.abs(vf) / dt, roll + vf * vf * 0.0006);
    // уклон дороги
    const slope = (this.world.surface(c.x + fx * 2, c.z + fz * 2, c.y).y - this.world.surface(c.x - fx * 2, c.z - fz * 2, c.y).y) / 4;
    const g = Math.abs(vf) > 0.3 || up || down ? clamp(slope, -0.2, 0.2) * 5 : 0;
    const nvf = vf + (a - drag - g) * dt;
    vf = !up && !down && Math.abs(nvf) < 0.12 ? 0 : nvf;

    // поворот: ограничен сцеплением; ручник срывает заднюю ось
    let yaw = (vf / s.base) * Math.tan(c.steer);
    const lim = (s.grip * mu * (hand ? 1.7 : 1)) / Math.max(3, Math.abs(vf));
    yaw = clamp(yaw * (hand ? 1.6 : 1), -lim, lim);
    let vl = c.vx * fz - c.vz * fx;
    c.r += (yaw - c.r) * Math.min(1, dt * (hand ? 3 : 9));
    const vx = fx * vf + fz * vl, vz = fz * vf - fx * vl;
    c.h += c.r * dt;
    fx = Math.sin(c.h); fz = Math.cos(c.h);
    vf = vx * fx + vz * fz;
    vl = vx * fz - vz * fx;
    const grip = s.grip * mu * (hand && Math.abs(vf) > 4 ? 0.28 : 1) * (Math.abs(vl) > 4 ? 0.75 : 1);
    vl -= Math.sign(vl) * Math.min(Math.abs(vl), grip * dt + Math.abs(vl) * dt * (hand ? 0.3 : 2.5));
    if (hand && vf > 0) vf = Math.max(0, vf - 2.5 * dt);
    this.slip = Math.max(0, Math.abs(vl) - 1.2) + (braking && Math.abs(vf) > 12 ? 1.5 : 0) + (up && vf < 4 && vf >= 0 && s.accel > 6 ? 0.8 : 0);
    c.vx = fx * vf + fz * vl;
    c.vz = fz * vf - fx * vl;
    c.x += c.vx * dt;
    c.z += c.vz * dt;

    this.collisions(fx, fz);

    const sy = this.world.surface(c.x, c.z, c.y).y;
    c.y = sy > c.y - 0.6 ? c.y + (sy - c.y) * Math.min(1, dt * 22) : Math.max(sy, c.y - 12 * dt);
    const hb = s.base / 2, hw = s.track / 2;
    const yf = this.world.surface(c.x + fx * hb, c.z + fz * hb, c.y).y, yb = this.world.surface(c.x - fx * hb, c.z - fz * hb, c.y).y;
    const yl = this.world.surface(c.x + fz * hw, c.z - fx * hw, c.y).y, yr = this.world.surface(c.x - fz * hw, c.z + fx * hw, c.y).y;
    const lean = s.id === "belaz" || s.id === "bus" ? 0.0035 : 0.005;
    c.pitch += (-Math.atan2(clamp(yf - yb, -1.5, 1.5), s.base) - a * 0.0028 - c.pitch) * Math.min(1, dt * 8);
    c.roll += (Math.atan2(clamp(yl - yr, -0.5, 0.5), s.track) + clamp(c.r * vf, -10, 10) * lean - c.roll) * Math.min(1, dt * 7);

    // коробка передач
    const sp = Math.abs(vf), top = s.vmax / s.gears;
    const gn = Math.min(s.gears, 1 + Math.floor(Math.sqrt(sp / s.vmax) * s.gears * 0.999));
    const lo = ((gn - 1) / s.gears) ** 2 * s.vmax, hi = (gn / s.gears) ** 2 * s.vmax;
    this.gear = vf < -0.3 ? "R" : sp < 0.3 && !up ? "N" : String(gn);
    const target = s.id === "belaz" || s.id === "mtz" || s.id === "bus" ? 700 + clamp((sp - lo) / Math.max(top * 0.6, hi - lo), 0, 1) * 1500 + this.throttle * 300 : 850 + clamp((sp - lo) / (hi - lo || 1), 0, 1) * 4300 + this.throttle * 900;
    this.rpm += (target - this.rpm) * Math.min(1, dt * 9);
    this.vehicle.tail.emissive.setHex(braking && !this.paused ? 0xff1a10 : this.world.night.value > 0.3 ? 0x880000 : 0x330000);
  }

  private collisions(fx: number, fz: number) {
    const c = this.car, s = this.spec, r = s.W / 2 * 0.95;
    const n = s.L > 7 ? 5 : 3;
    const hit = (nx: number, nz: number, off: number, ox = 0, oz = 0) => {
      const vn = (c.vx - ox) * nx + (c.vz - oz) * nz;
      if (vn < 0) {
        const imp = -vn;
        c.vx -= nx * vn * 1.2; c.vz -= nz * vn * 1.2;
        c.vx *= 0.995; c.vz *= 0.995;
        c.r += clamp((fx * nz - fz * nx) * off * -imp * 0.04, -0.5, 0.5);
        if (imp > 2) { this.sound.crash(imp); this.shake = Math.min(0.35, imp * 0.018); }
      }
    };
    for (let i = 0; i < n; i++) {
      const off = lerp(-(s.L / 2 - r), s.L / 2 - r, i / (n - 1));
      const x = c.x + fx * off, z = c.z + fz * off;
      const [px, pz] = this.world.collide(x, z, r, c.y + 1);
      const d = Math.hypot(px, pz);
      if (d > 1e-4) { c.x += px; c.z += pz; hit(px / d, pz / d, off); }
      for (const m of this.actors.cars) {
        if (Math.abs(m.x - x) > 12 || Math.abs(m.z - z) > 12 || Math.abs(m.y - c.y) > 3) continue;
        const k = m.len / 2 - m.r;
        for (const mo of [-k, 0, k]) {
          const mx = m.x + Math.sin(m.h) * mo, mz = m.z + Math.cos(m.h) * mo;
          const dx = x - mx, dz = z - mz, dd = Math.hypot(dx, dz), min = r + m.r;
          if (dd >= min || dd < 1e-3) continue;
          const nx = dx / dd, nz = dz / dd, mass = m.tram ? 30000 : m.len > 8 ? 11000 : 1500, share = mass / (mass + s.mass);
          c.x += nx * (min - dd) * share; c.z += nz * (min - dd) * share;
          m.x -= nx * (min - dd) * (1 - share); m.z -= nz * (min - dd) * (1 - share);
          const mvx = Math.sin(m.h) * m.v, mvz = Math.cos(m.h) * m.v;
          const rel = (c.vx - mvx) * nx + (c.vz - mvz) * nz;
          if (rel < 0) {
            m.kx += nx * rel * (1 - share) * 1.1; m.kz += nz * rel * (1 - share) * 1.1;
            m.spin += clamp((Math.sin(m.h) * nz - Math.cos(m.h) * nx) * mo * rel * 0.03, -0.6, 0.6);
            m.v *= 0.6;
            hit(nx, nz, off, mvx, mvz);
          }
        }
      }
    }
  }

  // ---------- эффекты ----------
  private initFx() {
    const g = new THREE.BufferGeometry();
    g.setAttribute("position", new THREE.BufferAttribute(new Float32Array(2400 * 18), 3));
    this.skid = new THREE.Mesh(g, new THREE.MeshBasicMaterial({ color: 0x0c0c0e, transparent: true, opacity: 0.5, depthWrite: false, side: THREE.DoubleSide, polygonOffset: true, polygonOffsetFactor: -5, polygonOffsetUnits: -10 }));
    this.skid.frustumCulled = false;
    const p = new THREE.BufferGeometry();
    p.setAttribute("position", new THREE.BufferAttribute(new Float32Array(160 * 3).fill(-9999), 3));
    this.puffs = new THREE.Points(p, new THREE.PointsMaterial({ color: 0xe8ecf2, size: 1.1, map: glowTex("255,255,255"), transparent: true, opacity: 0.35, depthWrite: false }));
    this.puffs.frustumCulled = false;
    this.scene.add(this.skid, this.puffs);
  }

  private effects(dt: number) {
    const c = this.car, s = this.spec, fx = Math.sin(c.h), fz = Math.cos(c.h);
    const pos = this.skid.geometry.attributes.position as THREE.BufferAttribute;
    for (let k = 0; k < 2; k++) {
      const side = (k ? 1 : -1) * s.track / 2;
      const x = c.x + fx * s.zr + fz * side, z = c.z + fz * s.zr - fx * side;
      const skidding = this.slip > 0.5 && this.surfaceRoad;
      if (!skidding) { this.skidLast[k] = null; continue; }
      const w = s.W * 0.07, y = this.world.surface(x, z, c.y).y + 0.075;
      const sp = Math.hypot(c.vx, c.vz) || 1;
      const nx = sp > 1 ? (-c.vz / sp) * w : fz * w, nz = sp > 1 ? (c.vx / sp) * w : -fx * w;
      const cur = [x + nx, y, z + nz, x - nx, y, z - nz];
      const l = this.skidLast[k];
      if (l && Math.hypot(l[0] - cur[0], l[2] - cur[2]) < 0.35) continue;
      if (l && Math.hypot(l[0] - cur[0], l[2] - cur[2]) < 4) {
        pos.array.set([l[0], l[1], l[2], l[3], l[4], l[5], cur[0], cur[1], cur[2], l[3], l[4], l[5], cur[3], cur[4], cur[5], cur[0], cur[1], cur[2]], this.skidI * 18);
        this.skidI = (this.skidI + 1) % 2400;
        pos.needsUpdate = true;
        if (this.puffData.length < 160 && Math.random() < 0.8) this.puffData.push([x, y + 0.2, z, (Math.random() - 0.5) * 2, 0.6 + Math.random(), (Math.random() - 0.5) * 2, 0.9]);
      }
      this.skidLast[k] = cur;
    }
    const pp = this.puffs.geometry.attributes.position as THREE.BufferAttribute;
    this.puffData = this.puffData.filter((p) => (p[6] -= dt) > 0);
    for (let i = 0; i < 160; i++) {
      const p = this.puffData[i];
      if (p) { p[0] += p[3] * dt; p[1] += p[4] * dt; p[2] += p[5] * dt; pp.setXYZ(i, p[0], p[1], p[2]); }
      else pp.setXYZ(i, 0, -9999, 0);
    }
    pp.needsUpdate = true;
  }
  private surfaceRoad = true;

  // ---------- такси ----------
  toggleTaxi() {
    if (this.taxi.state === "off") this.newOrder();
    else { this.stopTaxi(); this.toast("Смена такси окончена"); }
  }

  private stopTaxi() {
    const t = this.taxi;
    t.person?.removeFromParent(); t.sitting?.removeFromParent(); t.inside?.removeFromParent();
    this.taxi = { state: "off", tx: 0, tz: 0, name: "", t: 0, from: new THREE.Vector3(), fare: 0 };
    this.marker.visible = false;
    this.route = [];
    this.vehicle.door.rotation.y = 0;
  }

  private newOrder() {
    const c = this.car, net = this.net;
    const list = net.edgesNear(c.x, c.z, 500).filter((e) => net.cls(e) >= 2 && net.cls(e) <= 4 && net.len(e) > 16);
    for (let i = 0; i < 200; i++) {
      const e = list[Math.floor(Math.random() * list.length)];
      if (e === undefined) break;
      const side = -1 + 2 * Math.round(Math.random());
      const [x, z] = this.actors.pedPos(e, net.len(e) / 2, side);
      const d = Math.hypot(x - c.x, z - c.z);
      if (d < 70 || d > 550 || this.world.roadAt(x, z, 0.2)) continue;
      const person = buildPerson();
      person.position.set(x, this.world.h(x, z) + 0.1, z);
      this.scene.add(person);
      this.taxi = { state: "pickup", person, tx: x, tz: z, name: net.name(e) || "двор", t: 0, from: new THREE.Vector3(), fare: 0 };
      this.marker.visible = true;
      this.routeT = 0;
      this.toast(`Новый заказ: ${this.taxi.name}. Остановитесь рядом с пассажиром`);
      this.sound.chime();
      return;
    }
    this.toast("Заказов рядом нет — подъедьте ближе к жилым улицам");
  }

  private doorPoint() {
    const c = this.car, s = this.spec;
    const lz = s.id === "bus" ? -0.6 : s.id === "belaz" ? 1 : -0.7, lx = -(s.W / 2 + 0.55);
    return new THREE.Vector3(c.x + Math.cos(c.h) * lx + Math.sin(c.h) * lz, c.y, c.z - Math.sin(c.h) * lx + Math.cos(c.h) * lz);
  }

  private updateTaxi(dt: number) {
    const t = this.taxi, c = this.car, speed = Math.hypot(c.vx, c.vz);
    if (t.state === "off") return;
    const p = t.person!;
    this.marker.position.set(t.tx, this.world.h(t.tx, t.tz) + 20, t.tz);
    const dist = Math.hypot(t.tx - c.x, t.tz - c.z);
    const walk = (to: THREE.Vector3, v: number) => {
      const dx = to.x - p.position.x, dz = to.z - p.position.z, d = Math.hypot(dx, dz);
      if (d > 0.08) {
        const step = Math.min(d, v * dt);
        p.position.x += (dx / d) * step; p.position.z += (dz / d) * step;
        p.position.y = this.world.h(p.position.x, p.position.z) + 0.1;
        p.rotation.y = Math.atan2(dx, dz);
        walkPose(p, this.time * 8);
      }
      return d;
    };
    const big = this.spec.id === "bus" || this.spec.id === "belaz";
    if (t.state === "pickup") {
      p.rotation.y = Math.atan2(c.x - p.position.x, c.z - p.position.z);
      p.userData.arms[0].rotation.z = dist < 80 ? -2.5 + Math.sin(this.time * 7) * 0.3 : -0.09;
      if (dist < 13 + this.spec.L / 2 && speed < 0.6) { t.state = "boarding"; t.t = 0; p.userData.arms[0].rotation.z = -0.09; this.marker.visible = false; this.route = []; }
    } else if (t.state === "boarding") {
      if (speed > 2) { this.toast("Подождите, пассажир ещё не сел!"); }
      if (t.t === 0) {
        if (walk(this.doorPoint(), 2.2) <= 0.1) { t.t = 0.001; t.from.copy(p.position); this.sound.door(); }
      } else {
        t.t += dt;
        // открыл дверь → пригнулся → сел → закрыл
        this.vehicle.door.rotation.y = Math.min(1, t.t / 0.5, Math.max(0, (2.2 - t.t) / 0.4)) * (big ? 0.2 : 1.15);
        const k = clamp((t.t - 0.55) / 1, 0, 1);
        const dp = this.doorPoint(), lx = Math.cos(c.h), lz = -Math.sin(c.h);
        p.position.set(dp.x + lx * k * (this.spec.W / 2 + 0.2), dp.y + Math.sin(k * Math.PI) * 0.12 - k * 0.25 + (big ? k * 0.9 : 0), dp.z + lz * k * (this.spec.W / 2 + 0.2));
        p.rotation.y = c.h + (1 - k) * Math.PI / 2;
        p.rotation.x = Math.sin(k * Math.PI) * 0.5;
        p.scale.setScalar(1 - k * 0.12);
        p.userData.legs.forEach((l, i) => (l.rotation.x = -k * 1.4 - (i ? Math.sin(k * Math.PI) * 0.4 : 0)));
        if (t.t > 2.3) {
          p.removeFromParent();
          this.vehicle.door.rotation.y = 0;
          this.sound.door();
          this.seatPassenger();
          this.pickDestination();
        }
      }
    } else if (t.state === "ride") {
      if (dist < 25 && speed < 0.6) {
        t.state = "exit"; t.t = 0; this.marker.visible = false; this.route = [];
        t.sitting?.removeFromParent(); t.inside?.removeFromParent();
        p.scale.setScalar(1); p.rotation.set(0, 0, 0);
        const d = this.doorPoint();
        p.position.set(d.x, this.world.h(d.x, d.z) + 0.1, d.z);
        t.from.set(d.x - Math.cos(c.h) * 7, 0, d.z + Math.sin(c.h) * 7);
        this.scene.add(p);
        this.sound.door();
        this.money += t.fare; this.rides++;
        this.toast(`Приехали: ${t.name}. +${t.fare} ₽. Спасибо, отличная поездка!`);
        this.sound.chime();
      }
    } else if (t.state === "exit") {
      t.t += dt;
      this.vehicle.door.rotation.y = Math.min(1, t.t / 0.3, Math.max(0, (1.6 - t.t) / 0.4)) * (big ? 0.2 : 1.15);
      walk(t.from, 1.6);
      if (t.t > 5) { this.stopTaxi(); this.newOrder(); }
    }
  }

  private seatPassenger() {
    const t = this.taxi, s = this.spec, [, ey, ez] = s.eye;
    const big = s.id === "bus" || s.id === "belaz";
    const put = (root: THREE.Object3D) => {
      const q = t.person!.clone() as Person;
      q.userData = { legs: [q.children[1], q.children[3]], arms: [q.children[2], q.children[4]] };
      q.scale.setScalar(0.85);
      q.rotation.set(0, 0, 0);
      sitPose(q);
      q.position.set(big ? (s.id === "bus" ? -0.85 : 1.0) : s.id === "mtz" ? -0.45 : -0.42, ey - (big ? 1.7 : 1.45), ez - (s.id === "mtz" ? 0.1 : big ? 0.9 : 1.02));
      root.add(q);
      return q;
    };
    t.sitting = put(this.vehicle.group);
    t.inside = put(this.interior.group);
  }

  private pickDestination() {
    const c = this.car, t = this.taxi;
    const cand = this.world.pois.filter((p) => { const d = Math.hypot(p[1] - c.x, p[2] - c.z); return d > 600 && d < 3200; });
    const p = cand.length ? cand[Math.floor(Math.random() * cand.length)] : this.world.pois[0];
    const n = this.net.nearestNode(p[1], p[2], (e) => this.net.cls(e) <= 4);
    t.tx = this.net.X[n]; t.tz = this.net.Z[n]; t.name = p[0];
    t.state = "ride";
    t.fare = Math.round((150 + Math.hypot(t.tx - c.x, t.tz - c.z) * 0.09) / 10) * 10;
    this.marker.visible = true;
    this.routeT = 0;
    this.toast(`«Здравствуйте! Мне в ${t.name}, пожалуйста» · ${t.fare} ₽`);
  }

  setDestination(x: number, z: number) {
    const n = this.net.nearestNode(x, z);
    this.route = this.net.route(this.net.nearestNode(this.car.x, this.car.z), n);
  }

  // ---------- навигатор и карта ----------
  drawNav() {
    const g = this.nav.getContext("2d")!, W = this.nav.width, H = this.nav.height, c = this.car, net = this.net;
    g.setTransform(1, 0, 0, 1, 0, 0);
    g.fillStyle = "#151b26"; g.fillRect(0, 0, W, H);
    const sc = clamp(1.5 - Math.hypot(c.vx, c.vz) * 0.015, 0.7, 1.5);
    g.translate(W / 2, H * 0.62);
    g.rotate(Math.PI + c.h);
    g.scale(sc, sc);
    g.translate(-c.x, -c.z);
    g.lineCap = "round";
    const list = net.edgesNear(c.x, c.z, 480);
    for (const [color, filter, width] of [["#3a465c", 4, 7], ["#5b6b88", 3, 9], ["#c9a24a", 1, 11]] as const) {
      g.strokeStyle = color; g.lineWidth = width; g.beginPath();
      for (const e of list) {
        const cl = net.cls(e);
        if (filter === 4 ? cl !== 4 : filter === 3 ? cl < 2 || cl > 3 : cl > 1) continue;
        g.moveTo(net.X[net.a(e)], net.Z[net.a(e)]); g.lineTo(net.X[net.b(e)], net.Z[net.b(e)]);
      }
      g.stroke();
    }
    if (this.route.length) {
      g.strokeStyle = "#2ee6ff"; g.lineWidth = 7; g.lineJoin = "round"; g.beginPath();
      g.moveTo(c.x, c.z);
      this.route.forEach((p) => g.lineTo(p[0], p[1]));
      g.stroke();
    }
    if (this.taxi.state === "pickup" || this.taxi.state === "ride") {
      g.fillStyle = "#ffc400"; g.beginPath(); g.arc(this.taxi.tx, this.taxi.tz, 11, 0, 7); g.fill();
    }
    g.fillStyle = "#9fb0cc"; g.font = "bold 14px sans-serif"; g.textAlign = "center";
    const seen = new Set<string>();
    for (const e of list) {
      const name = net.name(e);
      if (!name || net.cls(e) > 3 || seen.has(name)) continue;
      const x = (net.X[net.a(e)] + net.X[net.b(e)]) / 2, z = (net.Z[net.a(e)] + net.Z[net.b(e)]) / 2;
      if (Math.hypot(x - c.x, z - c.z) > 170) continue;
      seen.add(name);
      g.save(); g.translate(x, z); g.rotate(-Math.PI - c.h); g.fillText(name, 0, 4); g.restore();
    }
    g.setTransform(1, 0, 0, 1, W / 2, H * 0.62);
    g.fillStyle = "#ff3d3d"; g.strokeStyle = "#fff"; g.lineWidth = 3;
    g.beginPath(); g.moveTo(0, -16); g.lineTo(11, 12); g.lineTo(0, 6); g.lineTo(-11, 12); g.closePath(); g.stroke(); g.fill();
  }

  get position() { return { x: this.car.x, z: this.car.z, h: this.car.h }; }

  // ---------- окружение ----------
  private environment(dt: number) {
    const s = this.settings;
    if (s.cycle && !this.paused) s.tod = (s.tod + dt / 40) % 24;
    const h = s.tod;
    const day = clamp((h - 7.8) / 1.8, 0, 1) * clamp((17.6 - h) / 1.8, 0, 1);
    const dusk = clamp(1 - Math.abs(h - 8.7) / 1.3, 0, 1) + clamp(1 - Math.abs(h - 16.6) / 1.3, 0, 1);
    const night = 1 - day, w = s.weather;
    const top = new THREE.Color(0x070b1c).lerp(new THREE.Color(w ? 0x8b97a8 : 0x4f86c8), day);
    const bot = new THREE.Color(0x1c2038).lerp(new THREE.Color(w ? 0xb9c1cc : 0xc3d6ea), day);
    bot.lerp(new THREE.Color(0xf09a68), dusk * (w ? 0.2 : 0.65));
    this.skyU.top.value.copy(top);
    this.skyU.bottom.value.copy(bot);
    const fog = this.scene.fog as THREE.Fog;
    fog.color.copy(bot);
    const view = this.world.radius * 480 + 100;
    fog.near = w === 2 ? 15 : w === 1 ? 60 : view * 0.4;
    fog.far = w === 2 ? 240 : w === 1 ? view * 0.75 : view * 1.05;
    if (this.view === 3 && w !== 2) { fog.near += 200; fog.far += 200; }
    this.hemi.intensity = lerp(1.15, 1.55, day);
    this.hemi.color.setHex(0x8090c8).lerp(new THREE.Color(0xdbe8ff), day);
    this.sun.intensity = day * (w ? 0.6 : 1.7) + night * 0.25;
    this.sun.color.setHex(0x9ab0ff).lerp(new THREE.Color(0xfff1dc), day).lerp(new THREE.Color(0xffa060), dusk * 0.6);
    // солнце следует за машиной; привязка к пикселям тени убирает дрожание
    const c = this.car, snap = 140 / (this.sun.shadow.mapSize.x || 1024);
    const sx = Math.round(c.x / snap) * snap, sz = Math.round(c.z / snap) * snap;
    const ang = ((h - 12.5) / 24) * Math.PI * 2;
    this.sun.position.set(sx + Math.sin(ang) * 140 + 30, c.y + 130, sz + Math.cos(ang) * 110);
    this.sun.target.position.set(sx, c.y, sz);
    this.inSun.position.copy(this.sun.position);
    this.inSun.target.position.copy(this.sun.target.position);
    this.inSun.color.copy(this.sun.color);
    this.inSun.intensity = this.sun.intensity * 0.5;
    this.inHemi.intensity = lerp(0.55, 1.3, day);
    this.scene.environmentIntensity = lerp(0.18, 0.7, day);
    this.inScene.environmentIntensity = lerp(0.12, 0.45, day);
    this.renderer.toneMappingExposure = 1;
    (this.stars.material as THREE.PointsMaterial).opacity = w ? 0 : clamp(night * 1.4 - 0.4, 0, 1);
    this.world.updateLights(this.time, night);
    this.snow.visible = w > 0;
    return night;
  }

  private updateSnow(dt: number) {
    if (!this.snow.visible) return;
    const p = this.snow.geometry.attributes.position as THREE.BufferAttribute, a = p.array as Float32Array, cam = this.camera.position;
    const blizzard = this.settings.weather === 2;
    const count = Math.min(p.count, this.snow.geometry.drawRange.count);
    const x0 = cam.x - 30, y0 = cam.y - 10, z0 = cam.z - 30;
    const wrap = (v: number, lo: number, size: number) => lo + ((((v - lo) % size) + size) % size);
    for (let i = 0; i < count; i++) {
      const k = i * 3;
      a[k] = wrap(a[k] + (Math.sin(this.time + i) * 0.4 + (blizzard ? 7 : 0.3)) * dt, x0, 60);
      a[k + 1] = wrap(a[k + 1] - (blizzard ? 3 : 1.3) * dt, y0, 30);
      a[k + 2] = wrap(a[k + 2] + Math.cos(this.time * 0.7 + i) * 0.4 * dt, z0, 60);
    }
    p.needsUpdate = true;
  }

  // ---------- кадр ----------
  private loop = (now: number) => {
    this.raf = requestAnimationFrame(this.loop);
    const real = (now - this.last) / 1000;
    this.last = now;
    const dt = Math.min(real, 0.1);
    this.frames++;
    this.fpsT += real;
    if (this.fpsT > 2) {
      this.fps = this.frames / this.fpsT;
      this.frames = 0; this.fpsT = 0;
      // автоподстройка под слабый компьютер
      if (this.settings.auto && this.loaded && !document.hidden) {
        if (this.fps < 28 && this.level > 0) { this.applyQuality(this.level - 1); this.good = 0; this.toast("Графика понижена для плавности"); }
        else if (this.fps > 56 && this.level < this.settings.quality) { if (++this.good > 7) { this.applyQuality(this.level + 1); this.good = 0; } }
        else this.good = 0;
      }
    }
    const c = this.car;
    this.world.update(c.x, c.z, this.loaded ? 5 : 40);
    const ready = this.world.ready(c.x, c.z);
    if (!this.loaded && ready >= 1) { this.loaded = true; this.actors.update(0.2, this.time, { x: c.x, z: c.z, y: c.y, r: this.spec.W / 2, speed: 0 }, true); c.y = this.world.surface(c.x, c.z, c.y + 3).y; this.prev = { ...c }; }

    if (this.loaded && !this.paused) {
      this.time += dt;
      this.acc += dt;
      let n = 0;
      while (this.acc >= STEP && n++ < 14) { this.physics(STEP); this.acc -= STEP; }
      if (n >= 14) this.acc = 0;
      const speed = Math.hypot(c.vx, c.vz);
      this.actors.update(dt, this.time, { x: c.x, z: c.z, y: c.y, r: this.spec.W / 2, speed }, false);
      if (this.actors.honk === 1) { this.sound.horn(true); this.actors.honk = 4; }
      this.surfaceRoad = this.world.surface(c.x, c.z, c.y).road;
      this.effects(dt);
      this.updateTaxi(dt);
      this.routeT -= dt;
      if (this.routeT <= 0 && (this.taxi.state === "pickup" || this.taxi.state === "ride")) { this.setDestination(this.taxi.tx, this.taxi.tz); this.routeT = 4; }
    } else this.acc = 0;

    // интерполяция между шагами физики — без микрорывков
    const k = this.paused ? 1 : clamp(this.acc / STEP, 0, 1), p = this.prev;
    const x = lerp(p.x, c.x, k), y = lerp(p.y, c.y, k), z = lerp(p.z, c.z, k), h = lerp(p.h, c.h, k);
    const euler = new THREE.Euler(lerp(p.pitch, c.pitch, k), h, lerp(p.roll, c.roll, k), "YXZ");
    this.carRoot.position.set(x, y + 0.01, z);
    this.carRoot.rotation.copy(euler);
    this.inRoot.position.copy(this.carRoot.position);
    this.inRoot.rotation.copy(euler);
    const vf = c.vx * Math.sin(c.h) + c.vz * Math.cos(c.h);
    if (!this.paused)
      for (const wh of this.vehicle.wheels) {
        wh.spin.rotation.x += (vf / wh.r) * dt;
        wh.pivot.rotation.y = wh.front ? c.steer : 0;
      }

    const night = this.environment(dt);
    // лампы светофоров
    const colors = [0xff2a20, 0xffb000, 0x20ff70];
    for (const ch of this.world.chunks.values())
      for (const im of ch.lamps) {
        const st = signalState(this.time, im.userData.ph), l = im.userData.l;
        const on = (l === 0 && st === 0) || (l === 1 && st === 1) || (l === 2 && st === 2);
        if (im.userData.on === on) continue;
        im.userData.on = on;
        const col = new THREE.Color(on ? colors[l] : 0x1a1a1a);
        for (let i = 0; i < im.count; i++) im.setColorAt(i, col);
        im.instanceColor!.needsUpdate = true;
      }

    // камера
    this.look.idle += dt;
    if (!this.look.drag && this.look.idle > 1.5 && Math.abs(vf) > 2) { const d = Math.exp(-dt * 2.5); this.look.yaw *= d; this.look.pitch *= d; }
    let dh = h - this.camH;
    dh = Math.atan2(Math.sin(dh), Math.cos(dh));
    this.camH += dh * (this.snap ? 1 : 1 - Math.exp(-dt * 5));
    this.shake *= Math.exp(-dt * 7);
    const inside = this.view === 2;
    const s = this.spec;
    this.carRoot.visible = !inside;
    this.camera.near = inside ? 0.5 : 0.6;
    this.camera.fov = inside ? 72 : 60 + Math.min(12, Math.abs(vf) * 0.2);
    if (inside) {
      this.inRoot.updateMatrixWorld(true);
      const eye = new THREE.Vector3(...s.eye).applyMatrix4(this.inRoot.matrixWorld);
      eye.y += Math.sin(this.time * 37) * this.shake * 0.1;
      const yaw = this.look.yaw, pit = (s.id === "bus" || s.id === "belaz" || s.id === "mtz" ? 0.33 : 0.18) + this.look.pitch * 0.8;
      const dir = new THREE.Vector3(Math.sin(yaw) * Math.cos(pit), -Math.sin(pit), Math.cos(yaw) * Math.cos(pit)).applyEuler(euler);
      this.camera.position.copy(eye);
      this.camera.up.set(0, 1, 0).applyEuler(euler);
      this.camera.lookAt(eye.clone().add(dir));
      this.inCamera.position.copy(eye);
      this.inCamera.quaternion.copy(this.camera.quaternion);
      this.inCamera.fov = this.camera.fov;
      this.inCamera.updateProjectionMatrix();
      this.interior.update({ speed: Math.abs(vf) * 3.6, rpm: this.rpm, gear: this.gear, steer: c.steer, t: this.time });
    } else {
      this.camera.up.set(0, 1, 0);
      const a = this.camH + this.look.yaw;
      const tall = Math.max(0, s.H - 1.7);
      let dist = (this.view === 1 ? 11 : 6.6) + Math.max(0, s.L - 4.5) * 1.25, height = (this.view === 1 ? 4.4 : 2.4) + tall * 1.1 + this.look.pitch * 6;
      if (this.view === 3) { dist = 26; height = 55 + this.look.pitch * 30; }
      const target = new THREE.Vector3(x, y + 1.1 + tall * 0.7, z);
      const want = new THREE.Vector3(x - Math.sin(a) * dist, y + Math.max(0.8, height), z - Math.cos(a) * dist);
      // не даём камере уйти внутрь дома
      const free = this.world.ray(x, z, want.x, want.z, want.y);
      if (free < 1) { const f = Math.max(0.22, free - 0.06); want.x = x + (want.x - x) * f; want.z = z + (want.z - z) * f; want.y += (1 - f) * 1.6; }
      want.y = Math.max(want.y, this.world.h(want.x, want.z) + 0.8);
      const rel = want.sub(target);
      if (this.snap) this.camPos.copy(rel); else this.camPos.lerp(rel, 1 - Math.exp(-dt * 10));
      this.camera.position.copy(target).add(this.camPos);
      this.camera.position.x += Math.sin(this.time * 41) * this.shake * 0.5;
      this.camera.position.y += Math.sin(this.time * 53) * this.shake * 0.5;
      this.camera.lookAt(target.x + Math.sin(a) * 2, target.y, target.z + Math.cos(a) * 2);
    }
    if (this.loaded) this.snap = false;
    this.camera.updateProjectionMatrix();
    this.sky.position.copy(this.camera.position);
    this.stars.position.copy(this.camera.position);
    this.updateSnow(dt);

    // фары
    const lit = night > 0.25 || this.settings.weather === 2;
    const fx = Math.sin(h), fz = Math.cos(h), [hx, hy, hz] = this.vehicle.headPos;
    this.heads.forEach((l, i) => {
      const sx = (i ? 1 : -1) * hx;
      l.position.set(x + fx * (hz + 0.15) + fz * sx, y + hy, z + fz * (hz + 0.15) - fx * sx);
      l.target.position.set(x + fx * (hz + 20) + fz * sx * 1.6, y - 0.6, z + fz * (hz + 20) - fx * sx * 1.6);
      l.intensity = lit ? 90 : 0;
    });
    this.beam.visible = lit;
    const bx = x + fx * (hz + 8), bz = z + fz * (hz + 8);
    this.beam.position.set(bx, this.world.surface(bx, bz, y).y + 0.1, bz);
    this.beam.rotation.set(-Math.PI / 2, h, 0, "YXZ");
    this.beam.scale.set(s.W * 4, 17, 1);
    (this.beam.material as THREE.MeshBasicMaterial).opacity = 0.16 * night;

    this.sound.update(this.rpm, this.throttle, s.pitch, this.paused ? 0 : this.slip, this.paused ? 0 : Math.abs(vf), inside);

    this.renderer.clear();
    this.renderer.render(this.scene, this.camera);
    if (inside) { this.renderer.clearDepth(); this.renderer.render(this.inScene, this.inCamera); }

    this.hudT -= dt;
    this.toastT -= dt;
    if (this.hudT <= 0) {
      this.hudT = 0.1;
      this.street = this.world.streetAt(c.x, c.z) || this.street;
      this.drawNav();
      const m = this.world.meta, lat = m.lat0 - c.z / 111320, lon = m.lon0 + c.x / (111320 * Math.cos((m.lat0 * Math.PI) / 180));
      let district = "", bd = 1e9;
      for (const d of DISTRICTS) { const dd = Math.hypot(d[1] - lat, (d[2] - lon) * 0.55); if (dd < bd) { bd = dd; district = d[0].split(" · ")[0]; } }
      const t = this.taxi;
      const hh = Math.floor(this.settings.tod), mm = Math.floor((this.settings.tod % 1) * 60);
      this.onHud({
        speed: Math.round(Math.abs(vf) * 3.6), gear: this.gear, street: this.street, district, fps: Math.round(this.fps), view: VIEWS[this.view], money: this.money, rides: this.rides,
        mission: t.state === "pickup" ? `Заберите пассажира: ${t.name}` : t.state === "boarding" ? "Пассажир садится…" : t.state === "ride" ? `Везём: ${t.name}` : t.state === "exit" ? "Пассажир выходит" : "",
        dist: t.state === "pickup" || t.state === "ride" ? Math.round(Math.hypot(t.tx - c.x, t.tz - c.z)) : 0,
        toast: this.toastT > 0 ? this.toastText : "", radio: this.sound.radioStatus, station: this.sound.stationName,
        clock: `${String(hh).padStart(2, "0")}:${String(mm).padStart(2, "0")}`, level: this.level, loading: this.loaded ? 1 : ready,
      });
    }
  };
}
