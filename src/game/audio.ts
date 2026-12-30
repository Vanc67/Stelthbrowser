const STATIONS = [
  { name: "Радио РОКС", url: "https://stream.roks.com:8443/live256" },
  { name: "Радио РОКС (резерв)", url: "https://stream.dixi.md:9443/Roks" },
  { name: "ROKS Classic Rock", url: "https://online.radioroks.ua/RadioROKS_ClassicRock_HD" },
];

export class Sound {
  private ctx?: AudioContext;
  private osc: OscillatorNode[] = [];
  private filter!: BiquadFilterNode;
  private engine!: GainNode;
  private skid!: GainNode;
  private wind!: GainNode;
  private master!: GainNode;
  private noise!: AudioBuffer;
  radio = new Audio();
  station = 0;
  radioOn = false;
  radioStatus = "выключено";
  volume = 0.5;
  sfx = 0.7;

  start() {
    if (this.ctx) { void this.ctx.resume(); return; }
    const c = (this.ctx = new AudioContext());
    this.master = c.createGain();
    this.master.gain.value = this.sfx;
    this.master.connect(c.destination);
    this.engine = c.createGain();
    this.engine.gain.value = 0;
    this.filter = c.createBiquadFilter();
    this.filter.type = "lowpass";
    this.filter.connect(this.engine).connect(this.master);
    for (const [type, gain] of [["sawtooth", 0.5], ["square", 0.25], ["sawtooth", 0.3], ["sine", 0.7]] as const) {
      const o = c.createOscillator(), g = c.createGain();
      o.type = type;
      g.gain.value = gain;
      o.connect(g).connect(this.filter);
      o.start();
      this.osc.push(o);
    }
    this.noise = c.createBuffer(1, c.sampleRate * 2, c.sampleRate);
    const d = this.noise.getChannelData(0);
    for (let i = 0; i < d.length; i++) d[i] = Math.random() * 2 - 1;
    const loop = (freq: number, q: number) => {
      const s = c.createBufferSource(), f = c.createBiquadFilter(), g = c.createGain();
      s.buffer = this.noise; s.loop = true;
      f.type = "bandpass"; f.frequency.value = freq; f.Q.value = q;
      g.gain.value = 0;
      s.connect(f).connect(g).connect(this.master);
      s.start();
      return g;
    };
    this.skid = loop(1100, 4);
    this.wind = loop(350, 0.6);
  }

  update(rpm: number, load: number, pitch: number, skid: number, speed: number, inside: boolean) {
    const c = this.ctx;
    if (!c) return;
    const f = (28 + rpm / 42) * pitch, t = c.currentTime;
    [f, f * 0.5, f * 1.505, f * 0.25].forEach((v, i) => this.osc[i].frequency.setTargetAtTime(v, t, 0.04));
    this.filter.frequency.setTargetAtTime((inside ? 260 : 500) + rpm * 0.22 + load * 500, t, 0.06);
    this.engine.gain.setTargetAtTime(0.09 + load * 0.09 + rpm / 90000, t, 0.08);
    this.skid.gain.setTargetAtTime(Math.min(0.14, skid * 0.025), t, 0.06);
    this.wind.gain.setTargetAtTime(Math.min(0.25, speed * speed * 0.00006) * (inside ? 0.6 : 1), t, 0.2);
    this.master.gain.value = this.sfx;
  }

  private blip(freq: number, dur: number, type: OscillatorType, vol: number) {
    const c = this.ctx;
    if (!c) return;
    const o = c.createOscillator(), g = c.createGain();
    o.type = type; o.frequency.value = freq;
    g.gain.setValueAtTime(vol, c.currentTime);
    g.gain.exponentialRampToValueAtTime(0.001, c.currentTime + dur);
    o.connect(g).connect(this.master);
    o.start(); o.stop(c.currentTime + dur);
  }
  horn(far = false) { this.blip(370, 0.45, "square", far ? 0.05 : 0.14); this.blip(466, 0.45, "square", far ? 0.05 : 0.14); }
  chime() { this.blip(880, 0.3, "sine", 0.2); setTimeout(() => this.blip(1320, 0.5, "sine", 0.2), 130); }
  door() { this.blip(90, 0.18, "triangle", 0.4); }
  crash(power: number) {
    const c = this.ctx;
    if (!c) return;
    const s = c.createBufferSource(), f = c.createBiquadFilter(), g = c.createGain();
    s.buffer = this.noise;
    f.type = "lowpass"; f.frequency.value = 900;
    g.gain.setValueAtTime(Math.min(0.8, power * 0.06), c.currentTime);
    g.gain.exponentialRampToValueAtTime(0.001, c.currentTime + 0.35);
    s.connect(f).connect(g).connect(this.master);
    s.start(); s.stop(c.currentTime + 0.4);
  }

  toggleRadio(on = !this.radioOn) {
    this.radioOn = on;
    if (!on) { this.radio.pause(); this.radio.removeAttribute("src"); this.radioStatus = "выключено"; return; }
    const tryPlay = (i: number, left: number) => {
      if (!this.radioOn) return;
      this.station = i;
      this.radioStatus = "подключение…";
      this.radio.src = STATIONS[i].url;
      this.radio.volume = this.volume;
      let failed = false;
      const fail = () => {
        if (failed || !this.radioOn) return;
        failed = true;
        if (left > 0) tryPlay((i + 1) % STATIONS.length, left - 1);
        else this.radioStatus = "нет сети";
      };
      this.radio.onerror = fail;
      this.radio.onplaying = () => (this.radioStatus = "в эфире");
      this.radio.play().catch(fail);
    };
    tryPlay(this.station, STATIONS.length - 1);
  }
  get stationName() { return STATIONS[this.station].name; }
  setVolume(v: number) { this.volume = v; this.radio.volume = v; }
  dispose() { this.toggleRadio(false); void this.ctx?.close(); this.ctx = undefined; this.osc = []; }
}
