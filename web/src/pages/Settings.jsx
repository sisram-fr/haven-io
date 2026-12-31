// haven-io: "Settings" screen: Integration (MQTT, screen, syslog), Network (Wi-Fi, address, fallback), System, Guests.
import { useCallback, useEffect, useState } from "preact/hooks";
import { BatteryMedium, ChevronLeft, ChevronRight, Cpu, DoorOpen, Download, ExternalLink, FileJson, HardDriveDownload, LifeBuoy, Monitor, Network, Pause, Play, Power, RefreshCw, Search, Send, Server, ShieldCheck, Upload, Wifi, Lock } from "lucide-preact";
import { api } from "../api.js";
import { useI18n } from "../i18n/index.js";
import { formatUptime, useApp } from "../store.jsx";
import { isNewerVersion, latestFromBoardOrGitHub } from "../version.js";
import { Button, Card, Field, FilePicker, Modal, Notice, PasswordInput, Spinner, TextInput, Toggle } from "../components/ui.jsx";

// Examples shown in empty fields (a typical home network): never used to connect.
const EXAMPLE = { server: "192.168.1.10", ip: "192.168.1.50", mask: "255.255.255.0", gateway: "192.168.1.1", dns2: "1.1.1.1" };  // NOSONAR: S1313, placeholders only

// Loads a setting from the board; null until it has arrived.
function useConfig(url, read) {
  const [value, setValue] = useState(null);
  const [error, setError] = useState(null);
  useEffect(() => {
    api.get(url).then((d) => setValue(read(d || {}))).catch((e) => { setError(e); setValue(read({})); });
  }, []);
  const patch = useCallback((changes) => setValue((v) => ({ ...v, ...changes })), []);  // same function at each display
  return [value, patch, error];
}

function Loading() {
  return <div class="flex justify-center py-6 text-slate-400"><Spinner size={22} /></div>;
}

function Row({ children }) {
  return <div class="grid gap-x-3 sm:grid-cols-2">{children}</div>;
}

function MqttCard() {
  const { t } = useI18n();
  const { act } = useApp();
  const [busy, setBusy] = useState(false);
  const [c, set] = useConfig("/api/mqtt", (d) => ({
    // The board never sends the saved password back (audit C3): empty = keep it.
    server: d.server || "", port: d.port || "", user: d.user || "", password: "", passwordSet: !!d.passwordSet, discovery: d.discovery || "",
  }));
  // An empty user removes it; clearPassword removes the saved password (audit B7).
  const save = async (clearPassword = false) => {
    setBusy(true);
    const body = { server: c.server, port: c.port, user: c.user, password: clearPassword ? "" : c.password, discovery: c.discovery, clearPassword };
    const r = await act(() => api.post("/api/mqtt", body), t("common.saved"));
    if (r) set({ password: "", passwordSet: clearPassword ? false : c.passwordSet || !!body.password });
    setBusy(false);
  };
  return (
    <Card title={t("mqtt.title")} icon={Server}>
      {!c ? <Loading /> : (
        <>
          <Row>
            <Field label={t("mqtt.server")}><TextInput value={c.server} onValue={(v) => set({ server: v })} placeholder={EXAMPLE.server} /></Field>
            <Field label={t("mqtt.port")}><TextInput type="number" value={c.port} onValue={(v) => set({ port: v })} placeholder="1883" /></Field>
            <Field label={t("mqtt.user")}><TextInput value={c.user} onValue={(v) => set({ user: v })} autoComplete="off" /></Field>
            <Field label={t("mqtt.password")} hint={c.passwordSet ? t("wifi.passwordKeep") : undefined}><PasswordInput value={c.password} onValue={(v) => set({ password: v })} autoComplete="new-password" /></Field>
          </Row>
          <Field label={t("mqtt.discovery")}><TextInput value={c.discovery} onValue={(v) => set({ discovery: v })} placeholder="homeassistant" /></Field>
          <div class="mt-5 flex flex-wrap gap-2">
            <Button busy={busy} onClick={() => save()}>{t("common.save")}</Button>
            {c.passwordSet && <Button variant="ghost" busy={busy} onClick={() => save(true)}>{t("mqtt.clearPassword")}</Button>}
          </div>
        </>
      )}
    </Card>
  );
}

// Power saving on battery; hidden on boards that do not measure a battery (Heltec V2).
// The battery line: no battery, on battery (level and voltage) or plugged in.
function batteryState(t, c) {
  if (!c.batteryPresent) return t("power.noBattery");
  if (c.onBattery) return t("power.onBattery", { percent: c.percent, volts: (c.millivolts / 1000).toFixed(2) });
  return t("power.onUsb", { percent: c.percent });
}

function BatteryCard() {
  const { t } = useI18n();
  const { act } = useApp();
  const [busy, setBusy] = useState(false);
  const [c, set] = useConfig("/api/power", (d) => d);
  const change = async (enabled) => {
    set({ enabled });
    setBusy(true);
    const r = await act(() => api.post("/api/power", { enabled }));
    setBusy(false);
    set({ enabled: r ? r.enabled !== false : !enabled });
  };
  if (c && !c.available) return null;
  const state = c ? batteryState(t, c) : "";
  return (
    <Card title={t("power.title")} icon={BatteryMedium}>
      {!c ? <Loading /> : (
        <>
          {c.low ? <Notice tone="warn">{t("power.low")}</Notice> : <Notice>{state}{c.active ? " · " + t("power.active") : ""}</Notice>}
          <Toggle label={t("power.enable")} checked={c.enabled} disabled={busy} onChange={change} />
          <p class="text-xs text-slate-500 dark:text-slate-400">{t("power.hint")}</p>
        </>
      )}
    </Card>
  );
}

const DISPLAY_REFRESH_MS = 5000;  // the screen changes page every 5 s

function DisplayCard() {
  const { t } = useI18n();
  const { act } = useApp();
  const [busy, setBusy] = useState(false);
  const [c, set] = useConfig("/api/display", (d) => ({ enabled: d.enabled !== false, page: d.page }));
  // Change saved right away.
  const change = async (enabled) => {
    set({ enabled });
    setBusy(true);
    const r = await act(() => api.post("/api/display", { enabled }));
    setBusy(false);
    set({ enabled: r ? r.enabled !== false : !enabled, page: r ? r.page : undefined });
  };
  // Page control: previous, next, hold on a page, loop again.
  const pageAction = async (action) => {
    setBusy(true);
    const r = await act(() => api.post("/api/display/page", { action }));
    setBusy(false);
    if (r) set({ page: r.page });
  };
  // While looping, the page shown changes: read it again (not when the tab is hidden).
  const looping = !!(c && c.enabled && c.page && !c.page.held);
  useEffect(() => {
    if (!looping) return undefined;
    const timer = setInterval(() => {
      if (!document.hidden) api.get("/api/display").then((d) => set({ page: d && d.page })).catch(() => {});
    }, DISPLAY_REFRESH_MS);
    return () => clearInterval(timer);
  }, [looping, set]);
  const page = c && c.page;
  const shown = page && page.count > 0;
  const control = (action, Icon, label, disabled) => (
    <button type="button" class="icon-btn" title={label} aria-label={label} disabled={busy || disabled} onClick={() => pageAction(action)}>
      <Icon size={17} />
    </button>
  );
  return (
    <Card title={t("display.title")} icon={Monitor}>
      {!c ? <Loading /> : (
        <>
          <Toggle label={t("display.enable")} checked={c.enabled} disabled={busy} onChange={change} />
          <p class="text-xs text-slate-500 dark:text-slate-400">{c.enabled ? t("display.on") : t("display.off")}</p>
          {c.enabled && shown && (
            <div class="mt-3 flex flex-wrap items-center justify-between gap-2">
              <span class="text-sm font-medium" role="status">
                {t("display.page", { index: page.index + 1, count: page.count, title: page.title })}
                {page.held ? " · " + t("display.held") : ""}
              </span>
              <span class="flex items-center gap-1">
                {control("previous", ChevronLeft, t("display.previous"))}
                {control("next", ChevronRight, t("display.next"))}
                {control("hold", Pause, t("display.hold"), page.held)}
                {control("loop", Play, t("display.loop"), !page.held)}
              </span>
            </div>
          )}
        </>
      )}
    </Card>
  );
}

function SyslogCard() {
  const { t } = useI18n();
  const { act } = useApp();
  const [busy, setBusy] = useState("");  // the action running ("save"…), "" when none
  const [c, set] = useConfig("/api/syslog", (d) => ({ enabled: d.enabled !== false, server: d.server || "", port: d.port || "", tag: d.tag || "" }));
  const save = async () => {
    setBusy("save");
    const r = await act(() => api.post("/api/syslog", { ...c, port: Number.parseInt(c.port, 10) || 514 }), t("common.saved"));
    if (r) set({ enabled: r.enabled !== false, server: r.server ?? c.server, port: r.port ?? c.port, tag: r.tag ?? c.tag });
    setBusy("");
  };
  const test = async () => {
    setBusy("test");
    const r = await act(() => api.post("/api/syslog/test", {}).then((x) => {
      if (x.success === false) throw new Error(x.message || "test");
      return { message: t("syslog.testSent") };
    }));
    setBusy("");
    return r;
  };
  return (
    <Card title={t("syslog.title")} icon={Send}>
      {!c ? <Loading /> : (
        <>
          <Toggle label={t("syslog.enable")} checked={c.enabled} onChange={(v) => set({ enabled: v })} />
          <Row>
            <Field label={t("syslog.server")}><TextInput value={c.server} onValue={(v) => set({ server: v })} placeholder={EXAMPLE.server} /></Field>
            <Field label={t("syslog.port")}><TextInput type="number" value={c.port} onValue={(v) => set({ port: v })} placeholder="514" /></Field>
          </Row>
          <Field label={t("syslog.tag")}><TextInput value={c.tag} onValue={(v) => set({ tag: v })} placeholder={t("syslog.tagHint")} /></Field>
          <Notice><ShieldCheck size={14} class="mr-1.5 inline -translate-y-px" />{t("syslog.privacy")}</Notice>
          <div class="mt-5 flex flex-wrap gap-2">
            <Button busy={busy === "save"} onClick={save}>{t("common.save")}</Button>
            <Button variant="ghost" icon={Send} busy={busy === "test"} onClick={test}>{t("syslog.test")}</Button>
          </div>
        </>
      )}
    </Card>
  );
}

// List of visible Wi-Fi networks (one per name, the strongest), sorted from strongest to weakest.
export function cleanNetworks(result) {
  const list = Array.isArray(result) ? result : (result && result.networks) || [];
  const best = new Map();
  list.forEach((n) => { if (n && n.ssid && (!best.has(n.ssid) || best.get(n.ssid).rssi < n.rssi)) best.set(n.ssid, n); });
  return [...best.values()].sort((a, b) => b.rssi - a.rssi);
}

// The board's address on the home network: it serves only HTTP (no certificate for a local name).
const localAddress = (hostname) => (hostname ? "http://" + hostname + ".local" : "");  // NOSONAR: S5332, the board has no HTTPS

// Wi-Fi signal in 4 steps (dBm).
function signalLevel(rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -67) return 3;
  if (rssi >= -78) return 2;
  return 1;
}

export function SignalBars({ rssi }) {
  const level = signalLevel(rssi);
  return (
    <span class="flex h-4 items-end gap-0.5" aria-label={rssi + " dBm"}>
      {[1, 2, 3, 4].map((i) => (
        <span key={i} class={"w-1 rounded-sm " + (i <= level ? "bg-brand dark:bg-sky-accent" : "bg-slate-300 dark:bg-slate-700")} style={{ height: i * 25 + "%" }} />
      ))}
    </span>
  );
}

export function NetworkList({ networks, onPick, selected }) {
  const { t } = useI18n();
  return (
    <ul class="max-h-72 space-y-1.5 overflow-y-auto">
      {networks.map((n) => (
        <li key={n.ssid}>
          <button type="button" onClick={() => onPick(n.ssid)}
            class={"flex w-full items-center gap-3 rounded-xl border px-3.5 py-2.5 text-left text-sm transition " + (selected === n.ssid
              ? "border-sky-accent bg-sky-500/10"
              : "border-slate-200 hover:border-sky-accent dark:border-slate-800 dark:bg-slate-950/50")}>
            <SignalBars rssi={n.rssi} />
            <span class="flex-1 truncate font-semibold">{n.ssid}</span>
            {n.secure === false ? <span class="text-xs text-slate-500">{t("wifi.open")}</span> : <Lock size={14} class="text-slate-400" />}
          </button>
        </li>
      ))}
    </ul>
  );
}

function ScanModal({ onPick }) {
  const { t } = useI18n();
  const { closeModal, errText } = useApp();
  const [networks, setNetworks] = useState(null);
  const [error, setError] = useState(null);
  useEffect(() => {
    api.scanWifi().then((r) => setNetworks(cleanNetworks(r))).catch((e) => { setError(errText(e)); setNetworks([]); });
  }, []);
  return (
    <Modal title={t("wifi.networks")} onClose={closeModal}>
      {!networks && <div class="flex items-center justify-center gap-3 py-8 text-sm text-slate-500"><Spinner size={20} />{t("wifi.scanning")}</div>}
      {networks && networks.length === 0 && <Notice tone={error ? "error" : "warn"}>{error || t("wifi.noNetworks")}</Notice>}
      {networks && networks.length > 0 && (
        <div class="mt-3"><NetworkList networks={networks} onPick={(ssid) => { onPick(ssid); closeModal(); }} /></div>
      )}
    </Modal>
  );
}

function ConfirmModal({ text, label, onYes, danger }) {
  const { t } = useI18n();
  const { closeModal } = useApp();
  return (
    <Modal title={label} onClose={closeModal}
      footer={[<Button key="c" variant="ghost" onClick={closeModal}>{t("common.cancel")}</Button>,
        <Button key="y" variant={danger ? "danger" : "primary"} onClick={() => { closeModal(); onYes(); }}>{t("common.confirm")}</Button>]}>
      <p class="mt-2 text-sm text-slate-600 dark:text-slate-300">{text}</p>
    </Modal>
  );
}

function WifiCard() {
  const { t } = useI18n();
  const { act, openModal } = useApp();
  const [busy, setBusy] = useState(false);
  const [done, setDone] = useState(false);
  const [c, set] = useConfig("/api/wifi", (d) => ({ ssid: d.ssid || d.currentSsid || "", password: "", connected: !!d.connected, current: d.currentSsid || d.ssid || "" }));
  const save = () => {
    if (!c.ssid.trim()) return act(() => Promise.reject(new Error(t("wifi.needSsid"))));
    openModal(<ConfirmModal label={t("common.saveReboot")} text={t("system.rebootConfirm")} onYes={async () => {
      setBusy(true);
      const r = await act(() => api.post("/api/wifi", { ssid: c.ssid.trim(), password: c.password }), t("wifi.saved"));
      setBusy(false);
      if (r) setDone(true);
    }} />);
  };
  return (
    <Card title={t("wifi.title")} icon={Wifi}>
      {!c ? <Loading /> : (
        <>
          <Notice tone={c.connected ? "ok" : "warn"}>{c.connected ? t("wifi.connected", { ssid: c.current }) : t("wifi.disconnected")}</Notice>
          <Row>
            <Field label={t("wifi.ssid")}>
              <div class="flex gap-2">
                <TextInput value={c.ssid} onValue={(v) => set({ ssid: v })} autoCapitalize="off" maxLength={32} />
                <Button variant="ghost" icon={Search} title={t("wifi.scan")} aria-label={t("wifi.scan")} onClick={() => openModal(<ScanModal onPick={(ssid) => set({ ssid })} />)} />
              </div>
            </Field>
            <Field label={t("wifi.password")}>
              <PasswordInput value={c.password} onValue={(v) => set({ password: v })} autoComplete="new-password" maxLength={64} />
            </Field>
          </Row>
          <p class="mt-1.5 text-xs text-slate-500 dark:text-slate-400">{t("wifi.passwordKeep")}</p>
          <Button class="mt-5" icon={Power} busy={busy} disabled={done} onClick={save}>{t("common.saveReboot")}</Button>
        </>
      )}
    </Card>
  );
}

function NetworkCard() {
  const { t } = useI18n();
  const { act, openModal } = useApp();
  const [busy, setBusy] = useState(false);
  const [c, set] = useConfig("/api/network", (d) => ({
    hostname: d.hostname || "", dhcp: d.dhcp !== false, ip: d.ip || "", mask: d.mask || "", gateway: d.gateway || "",
    dns1: d.dns1 || "", dns2: d.dns2 || "", sntp: d.sntp || "",
  }));
  const save = () => openModal(<ConfirmModal label={t("common.saveReboot")} text={t("system.rebootConfirm")} onYes={async () => {
    setBusy(true);
    await act(() => api.post("/api/network", c), t("net.saved"));
    setBusy(false);
  }} />);
  const ipField = (key, label, placeholder) => (
    <Field label={label}><TextInput class="input mono" value={c[key]} onValue={(v) => set({ [key]: v })} placeholder={placeholder} inputMode="decimal" /></Field>
  );
  return (
    <Card title={t("net.title")} icon={Network}>
      {!c ? <Loading /> : (
        <>
          <Field label={t("net.hostname")} hint={localAddress(c.hostname)}>
            <TextInput value={c.hostname} onValue={(v) => set({ hostname: v })} autoCapitalize="off" maxLength={32} />
          </Field>
          <div class="mt-2"><Toggle label={t("net.dhcp")} checked={c.dhcp} onChange={(v) => set({ dhcp: v })} /></div>
          {!c.dhcp && (
            <Row>
              {ipField("ip", t("net.ip"), EXAMPLE.ip)}
              {ipField("mask", t("net.mask"), EXAMPLE.mask)}
              {ipField("gateway", t("net.gateway"), EXAMPLE.gateway)}
              {ipField("dns1", t("net.dns1"), EXAMPLE.gateway)}
              {ipField("dns2", t("net.dns2"), EXAMPLE.dns2)}
            </Row>
          )}
          <Field label={t("net.sntp")}><TextInput value={c.sntp} onValue={(v) => set({ sntp: v })} placeholder="pool.ntp.org" /></Field>
          <Button class="mt-5" icon={Power} busy={busy} onClick={save}>{t("common.saveReboot")}</Button>
        </>
      )}
    </Card>
  );
}

function FallbackCard() {
  const { t } = useI18n();
  const { act } = useApp();
  const [busy, setBusy] = useState(false);
  const [c, set] = useConfig("/api/fallback", (d) => ({
    enabled: d.enabled !== false, retriesBoot: d.retriesBoot || 3, retriesRunning: d.retriesRunning || 3, timeout: d.timeout || 600,
  }));
  const save = async () => {
    setBusy(true);
    await act(() => api.post("/api/fallback", {
      enabled: c.enabled, retriesBoot: Number(c.retriesBoot) || 3, retriesRunning: Number(c.retriesRunning) || 3, timeout: Number(c.timeout) || 600,
    }), t("common.saved"));
    setBusy(false);
  };
  return (
    <Card title={t("fallback.title")} icon={LifeBuoy}>
      {!c ? <Loading /> : (
        <>
          <Toggle label={t("fallback.enable")} checked={c.enabled} onChange={(v) => set({ enabled: v })} />
          <div class="grid gap-x-3 sm:grid-cols-3">
            <Field label={t("fallback.bootRetries")}><TextInput type="number" min="1" max="20" value={c.retriesBoot} onValue={(v) => set({ retriesBoot: v })} /></Field>
            <Field label={t("fallback.runRetries")}><TextInput type="number" min="1" max="20" value={c.retriesRunning} onValue={(v) => set({ retriesRunning: v })} /></Field>
            <Field label={t("fallback.timeout")}><TextInput type="number" min="30" max="3600" value={c.timeout} onValue={(v) => set({ timeout: v })} /></Field>
          </div>
          <Button class="mt-5" busy={busy} onClick={save}>{t("common.save")}</Button>
        </>
      )}
    </Card>
  );
}

function UploadRow({ label, url, accept, disabled, after }) {
  const { t } = useI18n();
  const { act, toast } = useApp();
  const [file, setFile] = useState(null);
  const [busy, setBusy] = useState(false);
  const send = async () => {
    if (!file) return toast(t("update.noFile"), true);
    setBusy(true);
    toast(t("update.sending"), false, 4000);
    const r = await act(() => api.upload(url, file), t("common.saved"));
    setBusy(false);
    if (r) { setFile(null); if (after) await after(); }
  };
  return (
    <div class="mt-3">
      <span class="label">{label}</span>
      <div class="flex gap-2">
        <FilePicker file={file} onFile={setFile} accept={accept} />
        <Button icon={Upload} busy={busy} disabled={disabled || !file} onClick={send}>{t("update.send")}</Button>
      </div>
    </div>
  );
}

// Optional password of the web interface (audit C1). The browser asks for it.
function SecurityCard() {
  const { t } = useI18n();
  const { act, toast, refreshInfo } = useApp();
  const [busy, setBusy] = useState(false);
  const [c, set] = useConfig("/api/security", (d) => ({ user: d.user || "admin", passwordSet: !!d.passwordSet, current: "", password: "", confirm: "" }));
  const save = async (password) => {
    if (password && password.length < 8) return toast(t("security.tooShort"), true);
    if (password && password !== c.confirm) return toast(t("security.mismatch"), true);
    setBusy(true);
    // The board asks for the current password before changing or removing it.
    const r = await act(() => api.post("/api/security", { currentPassword: c.current, password }));
    if (r) { set({ current: "", password: "", confirm: "", passwordSet: !!r.passwordSet }); refreshInfo(); }
    setBusy(false);
  };
  return (
    <Card title={t("security.title")} icon={Lock}>
      {!c ? <Loading /> : (
        <>
          <Notice tone={c.passwordSet ? undefined : "warn"}>{c.passwordSet ? t("security.on", { user: c.user }) : t("security.off")}</Notice>
          {c.passwordSet && (
            <Field label={t("security.current")}>
              <PasswordInput value={c.current} onValue={(v) => set({ current: v })} autoComplete="current-password" maxLength={64} />
            </Field>
          )}
          <Row>
            <Field label={t("security.password")}>
              <PasswordInput value={c.password} onValue={(v) => set({ password: v })} autoComplete="new-password" maxLength={64} />
            </Field>
            <Field label={t("security.confirm")}>
              <PasswordInput value={c.confirm} onValue={(v) => set({ confirm: v })} autoComplete="new-password" maxLength={64} />
            </Field>
          </Row>
          <p class="mt-1.5 text-xs text-slate-500 dark:text-slate-400">{t("security.hint")}</p>
          <div class="mt-5 flex flex-wrap gap-2">
            <Button busy={busy} disabled={!c.password} onClick={() => save(c.password)}>{t("common.save")}</Button>
            {c.passwordSet && <Button variant="ghost" busy={busy} disabled={!c.current} onClick={() => save("")}>{t("security.remove")}</Button>}
          </div>
        </>
      )}
    </Card>
  );
}

// Guest page: the devices a guest can open / stop / close, without the web password,
// only from the home network (the board checks it).
function GuestCard() {
  const { t } = useI18n();
  const { act, devices, info } = useApp();
  const [busy, setBusy] = useState(false);
  const [c, set] = useConfig("/api/guest", (d) => ({ enabled: !!d.enabled, devices: Array.isArray(d.devices) ? d.devices : [] }));
  const link = location.origin + "/guest.html";
  const paired = devices.filter((d) => d.paired);
  const toggleDevice = (id, on) => set({ devices: on ? [...c.devices, id] : c.devices.filter((x) => x !== id) });
  const save = async () => {
    setBusy(true);
    const r = await act(() => api.post("/api/guest", { enabled: c.enabled, devices: c.devices }), t("common.saved"));
    if (r) set({ enabled: !!r.enabled, devices: r.devices || [] });
    setBusy(false);
  };
  return (
    <Card title={t("guestAccess.title")} icon={DoorOpen}>
      {!c ? <Loading /> : (
        <>
          <p class="text-sm text-slate-600 dark:text-slate-400">{t("guestAccess.intro")}</p>
          {c.enabled && info.webPasswordSet === false && <Notice tone="warn">{t("guestAccess.noPassword")}</Notice>}
          <Toggle label={t("guestAccess.enable")} checked={c.enabled} onChange={(v) => set({ enabled: v })} />
          <span class="label mt-3">{t("guestAccess.devices")}</span>
          {paired.length === 0 ? <Notice>{t("guestAccess.none")}</Notice> : (
            <div class="divide-y divide-slate-200 dark:divide-slate-800">
              {paired.map((d) => (
                <Toggle key={d.id} label={d.area ? d.name + " · " + d.area : d.name} checked={c.devices.includes(d.id)}
                  disabled={!c.enabled} onChange={(on) => toggleDevice(d.id, on)} />
              ))}
            </div>
          )}
          <span class="label mt-4">{t("guestAccess.link")}</span>
          <div class="flex items-center gap-2">
            <input class="input mono" readOnly value={link} onFocus={(e) => e.currentTarget.select()} aria-label={t("guestAccess.link")} />
            <a href={link} target="_blank" rel="noopener" class="icon-btn shrink-0" title={t("guestAccess.open")} aria-label={t("guestAccess.open")}><ExternalLink size={17} /></a>
          </div>
          <p class="mt-1.5 text-xs text-slate-500 dark:text-slate-400">{t("guestAccess.linkHint")}</p>
          <div class="mt-5"><Button busy={busy} onClick={save}>{t("common.save")}</Button></div>
        </>
      )}
    </Card>
  );
}

// Latest release, from the board or (boards without OTA) asked to GitHub by the page itself.
function LatestVersion({ info }) {
  const { t } = useI18n();
  const [latest, setLatest] = useState({ state: "checking" });
  const { version, versionCheckBy, releaseRepo, latest_version, release_url, version_check_ok, version_check_completed } = info;
  useEffect(() => {
    if (!version) return undefined;
    let live = true;
    latestFromBoardOrGitHub({ versionCheckBy, releaseRepo, latest_version, release_url, version_check_ok, version_check_completed })
      .then((result) => { if (live) setLatest(result); })
      .catch(() => { if (live) setLatest({ state: "failed" }); });
    return () => { live = false; };
  }, [version, versionCheckBy, releaseRepo, latest_version, release_url, version_check_ok, version_check_completed]);

  if (latest.state === "checking") return <p class="mt-1 text-sm text-slate-500 dark:text-slate-400">{t("update.checking")}</p>;
  if (latest.state === "failed") return <p class="mt-1 text-sm text-slate-500 dark:text-slate-400">{t("update.checkFailed")}</p>;
  if (latest.state === "none") return <p class="mt-1 text-sm text-slate-500 dark:text-slate-400">{t("update.noRelease")}</p>;
  const newer = isNewerVersion(latest.latest, version);
  return (
    <Notice tone={newer ? "warn" : "ok"}>
      {newer ? t("update.available", { version: latest.latest }) : t("update.upToDate", { version: latest.latest })}
      {latest.url && (
        <a href={latest.url} target="_blank" rel="noopener noreferrer" class="ml-1.5 inline-flex items-center gap-1 font-semibold underline">
          {t("update.releaseNotes")} <ExternalLink size={14} />
        </a>
      )}
    </Notice>
  );
}

// Bytes to kilobytes, for the memory line of the Board card.
const kb = (bytes) => Math.round((bytes || 0) / 1024);

function SystemTab() {
  const { t } = useI18n();
  const { info, act, openModal, refreshDevices, refreshRemotes, toast } = useApp();
  const noOta = info.otaAvailable === false;

  const download = (url, name) => act(() => api.download(url, name));
  const reboot = () => openModal(<ConfirmModal label={t("system.reboot")} text={t("system.rebootConfirm")} danger onYes={async () => {
    const r = await act(() => api.post("/api/reboot", {}));
    if (r) { toast(t("system.rebooting"), false, 15000); setTimeout(() => location.reload(), 15000); }
  }} />);
  const clearCache = async () => {
    try {
      if ("caches" in window) await Promise.all((await caches.keys()).map((n) => caches.delete(n)));
      if ("serviceWorker" in navigator) await Promise.all((await navigator.serviceWorker.getRegistrations()).map((r) => r.unregister()));
    } catch { /* nothing to clear */ }
    const url = new URL(location.href);
    url.searchParams.set("refresh", Date.now());
    location.replace(url.toString());
  };

  return (
    <div class="grid gap-4 lg:grid-cols-2">
      <Card title={t("system.title")} icon={Cpu}>
        <dl class="grid grid-cols-[auto_1fr] items-baseline gap-x-4 gap-y-2 text-sm">
          <dt class="label m-0">{t("system.version")}</dt><dd class="mono font-semibold">{info.version || "—"}</dd>
          <dt class="label m-0">{t("system.build")}</dt><dd class="mono">{info.buildTime || "—"}</dd>
          <dt class="label m-0">{t("system.uptime")}</dt><dd class="mono">{typeof info.uptimeSeconds === "number" ? formatUptime(info.uptimeSeconds, t("time.day")) : "—"}</dd>
          {typeof info.heapFree === "number" && (
            <>
              <dt class="label m-0">{t("system.memory")}</dt>
              <dd class="mono" title={t("system.memoryHint")}>
                {t("system.memoryValue", { free: kb(info.heapFree), min: kb(info.heapMinFree), block: kb(info.heapLargestBlock) })}
              </dd>
            </>
          )}
        </dl>
        <div class="mt-5 flex flex-wrap gap-2">
          <Button variant="danger" icon={Power} onClick={reboot}>{t("system.reboot")}</Button>
          <Button variant="ghost" icon={RefreshCw} onClick={clearCache}>{t("system.clearCache")}</Button>
        </div>
        <a href="/openapi.json" target="_blank" rel="noopener" class="mt-4 inline-flex items-center gap-1.5 text-sm font-semibold text-sky-600 hover:underline dark:text-sky-400">
          <FileJson size={16} /> {t("system.openapi")}
        </a>
      </Card>

      <Card title={t("update.title")} icon={HardDriveDownload}>
        <LatestVersion info={info} />
        {/* No OTA (LilyGo boards): the firmware row is hidden; the filesystem can still be sent over Wi-Fi. */}
        {noOta && <Notice>{t("update.otaUnavailable")}</Notice>}
        {!noOta && <UploadRow label={t("update.firmware")} url="/api/firmware" accept=".bin" />}
        <UploadRow label={t("update.filesystem")} url="/api/filesystem" accept=".bin" />
      </Card>

      <SecurityCard />

      <Card title={t("backup.title")} icon={ShieldCheck}>
        <Notice>{t("backup.hint")}</Notice>
        <div class="grid gap-x-6 2xl:grid-cols-2">
          {[["devices", "1W.json", t("backup.devices"), async () => { await refreshDevices(); await refreshRemotes(); }],
            ["remotes", "RemoteMap.json", t("backup.remotes"), refreshRemotes]].map(([kind, file, label, after]) => (
            <div key={kind} class="mt-2">
              <UploadRow label={label + " — " + t("backup.restore")} url={"/api/upload/" + kind} accept=".json" after={after} />
              <Button variant="ghost" class="mt-2" icon={Download} onClick={() => download("/api/download/" + kind, file)}>{t("backup.download")} {file}</Button>
            </div>
          ))}
        </div>
      </Card>
    </div>
  );
}

const TABS = ["integration", "network", "system", "guests"];

export function SettingsPage() {
  const { t } = useI18n();
  // The tab is in the shared state: the frame hides its password reminder on the System tab.
  const { settingsTab, setSettingsTab: choose } = useApp();
  const tab = TABS.includes(settingsTab) ? settingsTab : "integration";
  return (
    <div>
      <div class="glass mb-4 inline-flex rounded-2xl p-1" role="tablist">
        {TABS.map((name) => (
          <button key={name} type="button" role="tab" aria-selected={tab === name} onClick={() => choose(name)}
            class={"rounded-xl px-4 py-2 text-sm font-bold transition " + (tab === name
              ? "bg-brand text-white shadow dark:bg-sky-500 dark:text-slate-950"
              : "text-slate-600 hover:text-brand dark:text-slate-300 dark:hover:text-sky-accent")}>
            {t("settings." + name)}
          </button>
        ))}
      </div>
      {tab === "integration" && (
        <div class="grid gap-4 lg:grid-cols-2">
          <div class="space-y-4"><MqttCard /><BatteryCard /></div>
          <div class="space-y-4"><DisplayCard /><SyslogCard /></div>
        </div>
      )}
      {tab === "network" && (
        <div class="grid gap-4 lg:grid-cols-2">
          <div class="space-y-4"><WifiCard /><FallbackCard /></div>
          <NetworkCard />
        </div>
      )}
      {tab === "system" && <SystemTab />}
      {tab === "guests" && (
        <div class="grid gap-4 lg:grid-cols-2">
          <GuestCard />
        </div>
      )}
    </div>
  );
}
