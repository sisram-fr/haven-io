// haven-io: interface frame: header, menu (top on desktop, bottom on phone), footer.
// Reminder to set a web password while the board has none.
import { useEffect, useMemo, useState } from "preact/hooks";
import { Blinds, Heart, Lock, Moon, ScrollText, Settings, Sun } from "lucide-preact";
import { I18nContext, LANGUAGES, initialLanguage, loadLanguage, makeTranslator, useI18n } from "./i18n/index.js";
import { AppProvider, formatUptime, useApp } from "./store.jsx";
import { Brand, LogoMark, Wordmark } from "./components/Logo.jsx";
import { Notice } from "./components/ui.jsx";
import { DevicesPage } from "./pages/Devices.jsx";
import { LogPage } from "./pages/Log.jsx";
import { SettingsPage } from "./pages/Settings.jsx";

const PAGES = { devices: [DevicesPage, Blinds], log: [LogPage, ScrollText], settings: [SettingsPage, Settings] };
const pageFromHash = () => (location.hash.slice(1) in PAGES ? location.hash.slice(1) : "devices");

// Language + theme, shared with the Wi-Fi portal page.
export function I18nRoot({ children }) {
  const [lang, setLang] = useState(initialLanguage);
  const [texts, setTexts] = useState(null);
  useEffect(() => { loadLanguage(lang).then(setTexts); }, [lang]);
  const value = useMemo(() => ({ t: makeTranslator(texts || {}), lang, setLang }), [texts, lang]);
  if (!texts) return null;
  return <I18nContext.Provider value={value}>{children}</I18nContext.Provider>;
}

export function ThemeButton() {
  const { t } = useI18n();
  const [dark, setDark] = useState(() => document.documentElement.classList.contains("dark"));
  const toggle = () => {
    const next = !dark;
    document.documentElement.classList.toggle("dark", next);
    try { localStorage.setItem("theme", next ? "dark" : "light"); } catch { /* ignore */ }
    setDark(next);
  };
  return (
    <button type="button" class="icon-btn" title={t("theme.toggle")} aria-label={t("theme.toggle")} onClick={toggle}>
      {dark ? <Sun size={18} /> : <Moon size={18} />}
    </button>
  );
}

export function LanguageSelect() {
  const { t, lang, setLang } = useI18n();
  return (
    <select aria-label={t("lang.label")} value={lang} onChange={(e) => setLang(e.currentTarget.value)}
      class="h-9 rounded-xl border border-slate-200 bg-transparent px-2 text-xs font-bold uppercase tracking-widest text-slate-600 outline-none focus:border-sky-accent dark:border-slate-700 dark:text-slate-300">
      {LANGUAGES.map((l) => <option key={l} value={l} class="text-slate-900">{l.toUpperCase()}</option>)}
    </select>
  );
}

// Donation page of the project author.
const DONATE_URL = "https://ko-fi.com/saidlasram";

export function Footer({ children }) {
  const { t } = useI18n();
  return (
    <footer class="mx-auto max-w-6xl px-4 pb-28 pt-10 text-center text-xs text-slate-500 sm:pb-10">
      {children}
      <div class="mt-5 inline-flex items-center gap-2.5">
        <span class="text-[11px] uppercase tracking-widest">{t("footer.by")}</span>
        <span class="inline-flex items-center gap-1.5 rounded-full border border-slate-800 bg-slate-950 py-1 pl-1.5 pr-3">
          <LogoMark class="size-5" id="ft" />
          <Wordmark class="text-sm" onDark />
        </span>
      </div>
      <div class="mt-3">
        <a href={DONATE_URL} target="_blank" rel="noopener noreferrer"
          class="inline-flex items-center gap-1.5 rounded-full px-3 py-1 font-semibold text-rose-500 hover:bg-rose-500/10">
          <Heart size={14} /> {t("footer.donate")}
        </a>
      </div>
    </footer>
  );
}

function Shell() {
  const { t } = useI18n();
  const { info, wsOk } = useApp();
  const [page, setPage] = useState(pageFromHash);
  useEffect(() => {
    const onHash = () => setPage(pageFromHash());
    addEventListener("hashchange", onHash);
    return () => removeEventListener("hashchange", onHash);
  }, []);
  useEffect(() => { document.title = "Haven-io — " + t("nav." + page); }, [page, t]);
  const Page = PAGES[page][0];

  const navItem = (name, mobile) => {
    const Icon = PAGES[name][1];
    const active = page === name;
    return (
      <a key={name} href={"#" + name} aria-current={active ? "page" : undefined}
        class={mobile
          ? "flex flex-1 flex-col items-center gap-1 py-2 text-[11px] font-bold " + (active ? "text-brand dark:text-sky-accent" : "text-slate-500")
          : "flex items-center gap-2 rounded-xl px-3.5 py-2 text-sm font-bold transition " + (active
            ? "bg-sky-500/10 text-brand dark:text-sky-accent"
            : "text-slate-600 hover:text-brand dark:text-slate-300 dark:hover:text-sky-accent")}>
        <Icon size={mobile ? 22 : 17} />
        {t("nav." + name)}
      </a>
    );
  };

  const build = info.buildTime ? " · " + info.buildTime : "";
  const uptime = typeof info.uptimeSeconds === "number" ? " · " + t("system.uptime").toLowerCase() + " " + formatUptime(info.uptimeSeconds, t("time.day")) : "";

  return (
    <div class="min-h-screen bg-[radial-gradient(ellipse_at_top,rgba(56,189,248,0.10),transparent_60%)]">
      <header class="glass sticky top-0 z-40 border-x-0 border-t-0">
        <div class="mx-auto flex h-16 max-w-6xl items-center gap-4 px-4">
          <a href="#devices" aria-label="Haven-io"><Brand /></a>
          <nav class="ml-4 hidden gap-1 sm:flex">{Object.keys(PAGES).map((n) => navItem(n, false))}</nav>
          <div class="ml-auto flex items-center gap-1.5">
            <span class={"mr-1 size-2.5 rounded-full " + (wsOk ? "bg-emerald-400 shadow-[0_0_8px_#34d399]" : "bg-slate-400")}
              title={wsOk ? "live" : "offline"} />
            <LanguageSelect />
            <ThemeButton />
          </div>
        </div>
      </header>

      <main class="mx-auto max-w-6xl px-4 pt-6">
        {info.webPasswordSet === false && (
          <div class="mb-6">
            <Notice tone="warn">
              <Lock size={14} class="mr-1.5 inline -translate-y-px" />{t("security.reminder")}{" "}
              <a href="#settings" class="font-bold underline" onClick={() => { try { sessionStorage.setItem("tab", "system"); } catch { /* ignore */ } }}>
                {t("security.reminderLink")}
              </a>
            </Notice>
          </div>
        )}
        <Page />
      </main>

      <Footer>
        {info.version && <p class="mono mt-1">firmware {info.version}{build}{uptime}</p>}
      </Footer>

      <nav class="glass fixed inset-x-0 bottom-0 z-40 flex border-x-0 border-b-0 pb-[env(safe-area-inset-bottom)] sm:hidden">
        {Object.keys(PAGES).map((n) => navItem(n, true))}
      </nav>
    </div>
  );
}

export function App() {
  return (
    <I18nRoot>
      <AppProvider>
        <Shell />
      </AppProvider>
    </I18nRoot>
  );
}
