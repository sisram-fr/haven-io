// haven-io: guest page (/guest.html): only the devices chosen in Settings > Guests,
// with open / stop / close. No password, but the board answers only from the home network.
// It reads /api/guest/devices again every few seconds (the live stream /ws is not open to guests).
import { render } from "preact";
import { useCallback, useEffect, useState } from "preact/hooks";
import { ChevronDown, ChevronUp, DoorOpen, Square } from "lucide-preact";
import "./styles.css";
import { api } from "./api.js";
import { useI18n } from "./i18n/index.js";
import { Brand } from "./components/Logo.jsx";
import { Notice, ShutterGauge, Spinner, clampPos } from "./components/ui.jsx";
import { Footer, I18nRoot, LanguageSelect, ThemeButton } from "./App.jsx";

const REFRESH_MS = 3000;

function GuestTile({ device, onSent }) {
  const { t } = useI18n();
  const [busy, setBusy] = useState(null);
  const pos = clampPos(device.position);
  const move = async (action) => {
    setBusy(action);
    try {
      await api.post("/api/guest/action", { deviceId: device.id, action });
      onSent(null);
    } catch (e) {
      onSent(e);
    }
    setBusy(null);
  };
  const buttons = [["open", t("devices.open"), ChevronUp], ["stop", t("devices.stop"), Square], ["close", t("devices.close"), ChevronDown]];
  return (
    <div class="flex flex-col rounded-2xl border border-slate-200 bg-white p-4 dark:border-slate-800 dark:bg-slate-900">
      <div class="flex items-center gap-3">
        <ShutterGauge pos={pos} />
        <div class="min-w-0 flex-1">
          <div class="truncate font-bold">{device.name}</div>
          <span class="chip mt-1.5">{t("devices.position", { value: pos })}</span>
        </div>
      </div>
      <div class="mt-auto grid grid-cols-3 gap-2 pt-4">
        {buttons.map(([action, label, Icon]) => (
          <button key={action} type="button" title={label} aria-label={label + " " + device.name} disabled={busy === action}
            class="btn border border-slate-200 bg-slate-50 py-4 text-slate-700 hover:border-sky-accent hover:bg-sky-500/10 hover:text-brand dark:border-slate-700 dark:bg-slate-800/60 dark:text-slate-200 dark:hover:text-sky-accent"
            onClick={() => move(action)}>
            {busy === action ? <Spinner /> : <Icon size={action === "stop" ? 16 : 22} fill={action === "stop" ? "currentColor" : "none"} />}
          </button>
        ))}
      </div>
    </div>
  );
}

// Devices grouped by room (in their order); the ones without a room come last.
function byRoom(devices) {
  const groups = new Map();
  for (const d of devices) {
    const room = (d.area || "").trim();
    if (!groups.has(room)) groups.set(room, []);
    groups.get(room).push(d);
  }
  return [...groups.entries()].sort(([a], [b]) => (a === "") - (b === ""));
}

function Guest() {
  const { t } = useI18n();
  const [devices, setDevices] = useState(null);
  const [error, setError] = useState("");

  const errText = useCallback((e) => (e && e.message === "unreachable" ? t("err.unreachable") : t("guest.off")), [t]);
  const refresh = useCallback(() => api.get("/api/guest/devices")
    .then((list) => { setDevices(Array.isArray(list) ? list : []); setError(""); })
    .catch((e) => setError(errText(e))), [errText]);

  useEffect(() => {
    document.title = "Haven-io — " + t("guest.title");
    void refresh();  // errors are shown by refresh itself
    const timer = setInterval(() => { if (!document.hidden) void refresh(); }, REFRESH_MS);
    return () => clearInterval(timer);
  }, [refresh, t]);

  const onSent = (e) => (e ? setError(errText(e)) : refresh());
  const groups = devices ? byRoom(devices) : [];

  return (
    <div class="min-h-screen bg-[radial-gradient(ellipse_at_top,rgba(56,189,248,0.12),transparent_60%)] px-4 pt-6 sm:px-6 lg:px-8">
      <div class="mb-6 flex items-center justify-between">
        <Brand />
        <div class="flex items-center gap-1.5"><LanguageSelect /><ThemeButton /></div>
      </div>
      <h1 class="flex items-center gap-2.5 text-xl font-extrabold tracking-tight">
        <span class="flex size-9 items-center justify-center rounded-xl bg-sky-500/10 text-brand dark:text-sky-accent"><DoorOpen size={20} /></span>
        {t("guest.title")}
      </h1>
      <p class="mt-1 text-sm text-slate-600 dark:text-slate-400">{t("guest.subtitle")}</p>
      {error && <Notice tone="warn">{error}</Notice>}
      {!devices && !error && <div class="flex justify-center py-10 text-slate-400"><Spinner size={22} /></div>}
      {devices && devices.length === 0 && !error && <Notice>{t("guest.empty")}</Notice>}
      {groups.map(([room, list]) => (
        <section key={room} class="mt-6">
          {room && <h2 class="label mb-2">{room}</h2>}
          <div class="grid grid-cols-[repeat(auto-fit,minmax(17rem,1fr))] gap-3">
            {list.map((d) => <GuestTile key={d.id} device={d} onSent={onSent} />)}
          </div>
        </section>
      ))}
      <Footer />
    </div>
  );
}

render(<I18nRoot><Guest /></I18nRoot>, document.getElementById("app"));
