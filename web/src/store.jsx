// haven-io: shared interface state (blinds, remotes, log, WebSocket, messages, dialogs).
import { createContext } from "preact";
import { useCallback, useContext, useEffect, useMemo, useRef, useState } from "preact/hooks";
import { api } from "./api.js";
import { useI18n } from "./i18n/index.js";

const AppContext = createContext(null);
export const useApp = () => useContext(AppContext);
// The log list has its own context: a new line only re-renders the screens that show it
// (before, every line from the board re-rendered the whole interface).
const LogContext = createContext(null);
export const useLogs = () => useContext(LogContext);

let nextId = 1;
// Waits before reconnecting the WebSocket, after 1, 2, 3 and more failures (milliseconds).
const WS_RETRY_MS = [1000, 2000, 5000, 10000];

// Every message has a level: the board sends it (m.level), the interface gives it (log(text, "error")).
const LEVELS = ["info", "warning", "error"];

// day: the translated unit, t("time.day").
export function formatUptime(seconds, day) {
  const s = Math.max(0, Math.floor(seconds || 0));
  const d = Math.floor(s / 86400);
  const h = Math.floor((s % 86400) / 3600);
  const m = Math.floor((s % 3600) / 60);
  return (d ? d + " " + day + " " : "") + h + " h " + String(m).padStart(2, "0") + " min";
}

export function AppProvider({ children }) {
  const { t } = useI18n();
  const [devices, setDevices] = useState([]);
  const [remotes, setRemotes] = useState([]);
  const [logs, setLogs] = useState([]);
  const [lastAddr, setLastAddr] = useState("");
  const [info, setInfo] = useState({});
  const [wsOk, setWsOk] = useState(false);
  const [toasts, setToasts] = useState([]);
  const [modal, setModal] = useState(null);
  const lastLog = useRef({ text: null, at: 0 });
  // Open tab of the Settings page, kept for the browser tab (sessionStorage).
  const [settingsTab, setSettingsTabState] = useState(() => {
    try { return sessionStorage.getItem("tab") || "integration"; } catch { return "integration"; }
  });
  const setSettingsTab = useCallback((name) => {
    setSettingsTabState(name);
    try { sessionStorage.setItem("tab", name); } catch { /* ignore */ }
  }, []);

  const errText = useCallback((e) => (e && e.message === "unreachable" ? t("err.unreachable") : (e && e.message) || "?"), [t]);

  // Some actions arrive twice (API answer + WebSocket): the repeat within 2 s is ignored.
  // boardTime: when the board wrote it (Unix seconds, NTP clock); without it, the time it arrives.
  const log = useCallback((text, level = "info", boardTime) => {
    if (!text) return;
    const now = Date.now();
    const at = boardTime ? boardTime * 1000 : now;
    if (text === lastLog.current.text && Math.abs(at - lastLog.current.at) < 2000) return;
    lastLog.current = { text, at };
    setLogs((list) => [...list.slice(-299), { id: nextId++, time: new Date(at), text, level }]);
  }, []);

  const toast = useCallback((text, isError = false, ms = 6000) => {
    const id = nextId++;
    setToasts((list) => [...list.slice(-2), { id, text, isError }]);
    setTimeout(() => setToasts((list) => list.filter((x) => x.id !== id)), ms);
  }, []);

  // Runs an action: on error, red message + line in the log.
  const act = useCallback(async (fn, okText) => {
    try {
      const result = await fn();
      const text = (result && result.message) || okText;
      if (text) { log(text); toast(text); }
      return result || {};
    } catch (e) {
      const text = t("common.error", { message: errText(e) });
      log(text, "error");
      toast(text, true);
      return null;
    }
  }, [log, toast, t, errText]);

  const refreshDevices = useCallback(async () => {
    try {
      const list = await api.get("/api/devices");
      setDevices(Array.isArray(list) ? list : []);
      return list;
    } catch (e) {
      log(t("common.error", { message: errText(e) }), "error");
      return null;
    }
  }, [log, t, errText]);

  const refreshRemotes = useCallback(async () => {
    try {
      const list = await api.get("/api/remotes");
      setRemotes(Array.isArray(list) ? list : []);
    } catch (e) {
      log(t("common.error", { message: errText(e) }), "error");
    }
  }, [log, t, errText]);

  const refreshInfo = useCallback(() => api.get("/api/info").then(setInfo).catch(() => {}), []);

  // Live messages from the board (/ws): log, blind positions, last address.
  const boardLog = useCallback((m) => log(m.message, LEVELS.includes(m.level) ? m.level : "info", m.time), [log]);
  // The latest lines of the board's log, asked once the WebSocket is open (message "init").
  const loadBoardLog = useCallback(() => api.get("/api/logs")
    .then((lines) => { if (Array.isArray(lines)) lines.forEach(boardLog); })
    .catch(() => {}), [boardLog]);
  const onMessage = useRef();
  onMessage.current = (m) => {
    if (m.type === "log") boardLog(m);
    else if (m.type === "position") setDevices((ds) => ds.map((d) => (d.id === m.id ? { ...d, position: m.position } : d)));
    else if (m.type === "init") { void refreshDevices(); void loadBoardLog(); }
    else if (m.type === "lastaddr") setLastAddr(m.address || "");
  };

  // Reconnection waits longer after each failure (1, 2, 5 then 10 s), back to 1 s once
  // connected; coming back to the tab tries again at once.
  useEffect(() => {
    let ws = null;
    let timer = null;
    let alive = true;
    let failures = 0;
    const connect = () => {
      if (!alive || ws) return;
      clearTimeout(timer);
      timer = null;
      const socket = new WebSocket((location.protocol === "https:" ? "wss://" : "ws://") + location.host + "/ws");
      ws = socket;
      socket.onopen = () => {
        if (ws !== socket) return;
        failures = 0;
        setWsOk(true);
      };
      socket.onmessage = (ev) => {
        if (ws !== socket) return;
        let m;
        try { m = JSON.parse(ev.data); } catch { return; } // damaged message: ignored
        onMessage.current(m);
      };
      socket.onclose = () => {
        if (ws !== socket) return;
        setWsOk(false);
        ws = null;
        if (alive) timer = setTimeout(connect, WS_RETRY_MS[Math.min(failures++, WS_RETRY_MS.length - 1)]);
      };
    };
    const retryNow = () => { if (document.visibilityState === "visible" && !ws) connect(); };
    const stop = () => {
      alive = false;
      clearTimeout(timer);
      if (ws) { const s = ws; ws = null; try { s.close(1000, "page reload"); } catch { /* ignore */ } }
    };
    connect();
    addEventListener("pagehide", stop);
    document.addEventListener("visibilitychange", retryNow);
    return () => { removeEventListener("pagehide", stop); document.removeEventListener("visibilitychange", retryNow); stop(); };
  }, []);

  useEffect(() => {
    log(t("log.started"));
    void refreshDevices();
    void refreshRemotes();
    void refreshInfo();
    api.get("/api/lastaddr").then((d) => setLastAddr(d.address || "")).catch(() => {});
    const timer = setInterval(refreshInfo, 60000);
    return () => clearInterval(timer);
  }, []);

  const clearLogs = useCallback(() => setLogs([]), []);
  const logValue = useMemo(() => ({ logs, clearLogs }), [logs, clearLogs]);

  const openModal = useCallback((node) => setModal(node), []);
  const closeModal = useCallback(() => setModal(null), []);

  const value = useMemo(() => ({
    devices, remotes, lastAddr, info, wsOk,
    refreshDevices, refreshRemotes, refreshInfo,
    log, toast, act, errText,
    openModal, closeModal, settingsTab, setSettingsTab,
  }), [devices, remotes, lastAddr, info, wsOk, refreshDevices, refreshRemotes, refreshInfo, log, toast, act, errText, openModal, closeModal, settingsTab, setSettingsTab]);

  return (
    <AppContext.Provider value={value}>
      <LogContext.Provider value={logValue}>{children}</LogContext.Provider>
      {modal}
      <div class="pointer-events-none fixed inset-x-0 bottom-20 z-[60] flex flex-col items-center gap-2 px-4 sm:bottom-6 sm:items-end">
        {toasts.map((x) => (
          <div key={x.id} role="status" class={"pointer-events-auto max-w-sm rounded-2xl border px-4 py-3 text-sm font-semibold shadow-xl backdrop-blur-xl " +
            (x.isError ? "border-rose-500/30 bg-rose-600/95 text-white" : "border-white/10 bg-slate-900/95 text-white")}>
            {x.text}
          </div>
        ))}
      </div>
    </AppContext.Provider>
  );
}

// Finds the blinds linked to a remote (the board may give the ID, the name or the description).
export function linkedDevices(remote, devices) {
  return (remote.devices || []).map((ref) => {
    const d = devices.find((c) => c.id === ref || c.name === ref || c.description === ref);
    return { ref, id: d ? d.id : ref, name: d ? d.name : ref };
  });
}
