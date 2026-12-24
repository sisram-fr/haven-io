// haven-io : état partagé de l'interface (volets, télécommandes, journal, WebSocket, messages, fenêtres).
import { createContext } from "preact";
import { useCallback, useContext, useEffect, useMemo, useRef, useState } from "preact/hooks";
import { api } from "./api.js";
import { useI18n } from "./i18n/index.js";

const AppContext = createContext(null);
export const useApp = () => useContext(AppContext);

let nextId = 1;

function levelOf(text, isError) {
  if (isError || /error|fail|échec|erreur|fehler|fout/i.test(text)) return "error";
  if (/warn|avert/i.test(text)) return "warning";
  return "info";
}

export function formatUptime(seconds, day = "j") {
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

  const errText = useCallback((e) => (e && e.message === "unreachable" ? t("err.unreachable") : (e && e.message) || "?"), [t]);

  // Certaines actions arrivent deux fois (réponse de l'API + WebSocket) : on ignore la répétition dans les 2 s.
  const log = useCallback((text, isError = false) => {
    if (!text) return;
    const now = Date.now();
    if (text === lastLog.current.text && now - lastLog.current.at < 2000) return;
    lastLog.current = { text, at: now };
    setLogs((list) => [...list.slice(-299), { id: nextId++, time: new Date(now), text, level: levelOf(text, isError) }]);
  }, []);

  const toast = useCallback((text, isError = false, ms = 6000) => {
    const id = nextId++;
    setToasts((list) => [...list.slice(-2), { id, text, isError }]);
    setTimeout(() => setToasts((list) => list.filter((x) => x.id !== id)), ms);
  }, []);

  // Lance une action : en cas d'erreur, message rouge + ligne dans le journal.
  const act = useCallback(async (fn, okText) => {
    try {
      const result = await fn();
      const text = (result && result.message) || okText;
      if (text) { log(text); toast(text); }
      return result || {};
    } catch (e) {
      const text = t("common.error", { message: errText(e) });
      log(text, true);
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
      log(t("common.error", { message: errText(e) }), true);
      return null;
    }
  }, [log, t, errText]);

  const refreshRemotes = useCallback(async () => {
    try {
      const list = await api.get("/api/remotes");
      setRemotes(Array.isArray(list) ? list : []);
    } catch (e) {
      log(t("common.error", { message: errText(e) }), true);
    }
  }, [log, t, errText]);

  const refreshInfo = useCallback(() => api.get("/api/info").then(setInfo).catch(() => {}), []);

  // Messages en direct de la carte (/ws) : journal, position des volets, dernière adresse.
  const onMessage = useRef();
  onMessage.current = (m) => {
    if (m.type === "log") log(m.message);
    else if (m.type === "position") setDevices((ds) => ds.map((d) => (d.id === m.id ? { ...d, position: m.position } : d)));
    else if (m.type === "init") refreshDevices();
    else if (m.type === "lastaddr") setLastAddr(m.address || "");
  };

  useEffect(() => {
    let ws = null;
    let timer = null;
    let alive = true;
    const connect = () => {
      if (!alive) return;
      const socket = new WebSocket((location.protocol === "https:" ? "wss://" : "ws://") + location.host + "/ws");
      ws = socket;
      socket.onopen = () => ws === socket && setWsOk(true);
      socket.onmessage = (ev) => {
        if (ws !== socket) return;
        let m;
        try { m = JSON.parse(ev.data); } catch { return; } // message abîmé : ignoré
        onMessage.current(m);
      };
      socket.onclose = () => {
        if (ws !== socket) return;
        setWsOk(false);
        ws = null;
        if (alive) timer = setTimeout(connect, 2000);
      };
    };
    const stop = () => {
      alive = false;
      clearTimeout(timer);
      if (ws) { const s = ws; ws = null; try { s.close(1000, "page reload"); } catch { /* ignore */ } }
    };
    connect();
    addEventListener("pagehide", stop);
    return () => { removeEventListener("pagehide", stop); stop(); };
  }, []);

  useEffect(() => {
    log(t("log.started"));
    refreshDevices();
    refreshRemotes();
    refreshInfo();
    api.get("/api/lastaddr").then((d) => setLastAddr(d.address || "")).catch(() => {});
    const timer = setInterval(refreshInfo, 60000);
    return () => clearInterval(timer);
  }, []);

  const openModal = useCallback((node) => setModal(node), []);
  const closeModal = useCallback(() => setModal(null), []);

  const value = useMemo(() => ({
    devices, remotes, logs, lastAddr, info, wsOk,
    refreshDevices, refreshRemotes, refreshInfo,
    log, clearLogs: () => setLogs([]), toast, act, errText,
    openModal, closeModal,
  }), [devices, remotes, logs, lastAddr, info, wsOk, refreshDevices, refreshRemotes, refreshInfo, log, toast, act, errText, openModal, closeModal]);

  return (
    <AppContext.Provider value={value}>
      {children}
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

// Retrouve les volets liés à une télécommande (la carte peut donner l'ID, le nom ou la description).
export function linkedDevices(remote, devices) {
  return (remote.devices || []).map((ref) => {
    const d = devices.find((c) => c.id === ref || c.name === ref || c.description === ref);
    return { ref, id: d ? d.id : ref, name: d ? d.name : ref };
  });
}
