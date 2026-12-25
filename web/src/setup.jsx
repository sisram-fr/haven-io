// haven-io: Wi-Fi setup portal page ("haven-io-setup" network).
// Only /api/wifi, /api/wifi-scan, /api/network and /api/info are allowed in this mode (see setupPortalGuard).
// It also sets the interface password, required while the board has none; never replaces one.
import { render } from "preact";
import { useEffect, useState } from "preact/hooks";
import { CircleCheck, Lock, RefreshCw, Wifi } from "lucide-preact";
import "./styles.css";
import { api } from "./api.js";
import { useI18n } from "./i18n/index.js";
import { Brand } from "./components/Logo.jsx";
import { Button, Field, Notice, PasswordInput, Spinner, TextInput } from "./components/ui.jsx";
import { Footer, I18nRoot, LanguageSelect, ThemeButton } from "./App.jsx";
import { NetworkList, cleanNetworks } from "./pages/Settings.jsx";

function Setup() {
  const { t } = useI18n();
  const [networks, setNetworks] = useState(null);
  const [ssid, setSsid] = useState("");
  const [password, setPassword] = useState("");
  const [saved, setSaved] = useState("");
  const [host, setHost] = useState("haven-io");
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);
  // Interface password: required while the board has none (first installation).
  const [webPassword, setWebPassword] = useState("");
  const [webConfirm, setWebConfirm] = useState("");
  const [webPasswordSet, setWebPasswordSet] = useState(false);

  const errText = (e) => (e && e.message === "unreachable" ? t("err.unreachable") : (e && e.message) || "?");
  const scan = () => {
    setNetworks(null);
    api.get("/api/wifi-scan").then((r) => setNetworks(cleanNetworks(r))).catch((e) => { setError(errText(e)); setNetworks([]); });
  };

  useEffect(() => {
    scan();
    api.get("/api/wifi").then((d) => {
      setSaved(d.ssid || "");
      setSsid((s) => s || d.ssid || "");
      setWebPasswordSet(!!d.webPasswordSet);
    }).catch(() => {});
    api.get("/api/network").then((d) => d.hostname && setHost(d.hostname)).catch(() => {});
  }, []);

  const [done, setDone] = useState(false);
  const submit = async (e) => {
    e.preventDefault();
    setError("");
    if (!ssid.trim()) return setError(t("wifi.needSsid"));
    if (!webPasswordSet && !webPassword) return setError(t("setup.webNeeded"));
    if (webPassword && webPassword.length < 8) return setError(t("security.tooShort"));
    if (webPassword !== webConfirm) return setError(t("security.mismatch"));
    setBusy(true);
    try {
      await api.post("/api/wifi", { ssid: ssid.trim(), password, webPassword });
      setDone(true);
    } catch (err) {
      setError(errText(err));
    }
    setBusy(false);
  };

  return (
    <div class="min-h-screen bg-[radial-gradient(ellipse_at_top,rgba(56,189,248,0.12),transparent_60%)] px-4 pt-6">
      <div class="mx-auto max-w-md">
        <div class="mb-6 flex items-center justify-between">
          <Brand />
          <div class="flex items-center gap-1.5"><LanguageSelect /><ThemeButton /></div>
        </div>
        <section class="card">
          <h1 class="flex items-center gap-2.5 text-lg font-extrabold tracking-tight">
            <span class="flex size-8 items-center justify-center rounded-xl bg-sky-500/10 text-brand dark:text-sky-accent"><Wifi size={18} /></span>
            {t("setup.subtitle")}
          </h1>
          {done ? (
            <div class="mt-4 text-center">
              <CircleCheck size={48} class="mx-auto text-emerald-500" />
              <p class="mt-3 text-sm font-semibold">{t("setup.done", { ssid: ssid.trim(), host })}</p>
              <p class="mt-2 text-xs text-slate-500">{t("setup.doneHint")}</p>
              {webPassword && <p class="mt-2 text-xs text-slate-500">{t("setup.webDone")}</p>}
            </div>
          ) : (
            <form onSubmit={submit}>
              <p class="mt-2 text-sm text-slate-600 dark:text-slate-400">{t("setup.intro")}</p>
              {saved && <p class="mt-1 text-xs text-slate-500">{t("setup.current", { ssid: saved })}</p>}
              <div class="mb-2 mt-4 flex items-center justify-between">
                <span class="label m-0">{t("wifi.networks")}</span>
                <button type="button" class="icon-btn size-8" title={t("wifi.scan")} aria-label={t("wifi.scan")} onClick={scan}><RefreshCw size={16} /></button>
              </div>
              {!networks ? (
                <div class="flex items-center justify-center gap-3 py-6 text-sm text-slate-500"><Spinner size={18} />{t("wifi.scanning")}</div>
              ) : networks.length === 0 ? (
                <Notice tone="warn">{t("wifi.noNetworks")}</Notice>
              ) : (
                <NetworkList networks={networks} selected={ssid} onPick={setSsid} />
              )}
              <Field label={t("wifi.ssid")}><TextInput value={ssid} onValue={setSsid} autoCapitalize="off" maxLength={32} /></Field>
              <Field label={t("wifi.password")}><PasswordInput value={password} onValue={setPassword} autoComplete="new-password" maxLength={64} /></Field>
              <div class="mt-6 border-t border-slate-200 pt-4 dark:border-slate-800">
                <span class="label m-0 flex items-center gap-1.5"><Lock size={14} />{t("security.title")}</span>
                <p class="mt-1 text-xs text-slate-500">{webPasswordSet ? t("setup.webKeep") : t("setup.webIntro")}</p>
                {!webPasswordSet && (
                  <>
                    <Field label={t("security.password")}><PasswordInput value={webPassword} onValue={setWebPassword} autoComplete="new-password" maxLength={64} /></Field>
                    <Field label={t("security.confirm")}><PasswordInput value={webConfirm} onValue={setWebConfirm} autoComplete="new-password" maxLength={64} /></Field>
                  </>
                )}
              </div>
              {error && <Notice tone="error">{error}</Notice>}
              <Button type="submit" class="mt-5 w-full py-3" busy={busy} onClick={submit}>{t("common.saveReboot")}</Button>
            </form>
          )}
        </section>
      </div>
      <Footer />
    </div>
  );
}

render(<I18nRoot><Setup /></I18nRoot>, document.getElementById("app"));
