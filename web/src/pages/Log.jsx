// haven-io: "Log" screen (the old "Help" menu): live messages, last address, console.
import { useEffect, useRef, useState } from "preact/hooks";
import { Check, Copy, Eraser, ScrollText, Send, SquareTerminal } from "lucide-preact";
import { api } from "../api.js";
import { useI18n } from "../i18n/index.js";
import { useApp, useLogs } from "../store.jsx";
import { Button, Card, Field } from "../components/ui.jsx";

const SUGGESTIONS = ["ls", "add", "remove", "open", "close", "cat"];
const LEVEL_STYLE = {
  info: "text-slate-700 dark:text-slate-300",
  warning: "text-amber-600 dark:text-amber-300",
  error: "text-rose-600 dark:text-rose-400",
};

export function LogPage() {
  const { t } = useI18n();
  const { lastAddr, devices, log, errText } = useApp();
  const { logs, clearLogs } = useLogs();
  const [filter, setFilter] = useState("all");
  const [copied, setCopied] = useState(false);
  const [deviceId, setDeviceId] = useState("");
  const [command, setCommand] = useState("");
  const [busy, setBusy] = useState(false);
  const box = useRef(null);
  const shown = filter === "all" ? logs : logs.filter((l) => l.level === filter);

  // Stay at the bottom of the list when a message arrives.
  useEffect(() => { if (box.current) box.current.scrollTop = box.current.scrollHeight; }, [shown.length]);

  const copy = async () => {
    try {
      await navigator.clipboard.writeText(lastAddr);
      setCopied(true);
      setTimeout(() => setCopied(false), 1500);
    } catch { /* clipboard refused (page over http) */ }
  };

  const send = async (e) => {
    e.preventDefault();
    const cmd = command.trim();
    if (!cmd) return log(t("log.needCommand"), "error");
    setBusy(true);
    log(t("log.sending", { command: cmd }));
    try {
      const r = await api.command(cmd, deviceId ? { deviceId } : {});
      if (r.success === false) log(t("log.failed", { message: r.message || "?" }), "error");
      else log(t("log.ok", { message: r.message || cmd }));
    } catch (err) {
      log(t("common.error", { message: errText(err) }), "error");
    }
    setBusy(false);
  };

  const filters = ["all", "info", "warning", "error"];

  return (
    <div class="grid gap-6 lg:grid-cols-[1fr_340px]">
      <Card title={t("log.title")} icon={ScrollText}
        actions={<button type="button" class="icon-btn" title={t("log.clear")} aria-label={t("log.clear")} onClick={clearLogs}><Eraser size={18} /></button>}>
        <div class="mb-3 flex flex-wrap gap-1.5" role="group">
          {filters.map((f) => (
            <button key={f} type="button" aria-pressed={filter === f} onClick={() => setFilter(f)}
              class={"rounded-full px-3 py-1 text-xs font-bold transition " + (filter === f
                ? "bg-brand text-white dark:bg-sky-500 dark:text-slate-950"
                : "bg-slate-100 text-slate-600 hover:text-brand dark:bg-slate-800 dark:text-slate-300 dark:hover:text-sky-accent")}>
              {t("log.filter." + f)}
            </button>
          ))}
        </div>
        <div ref={box} class="mono h-[55vh] min-h-64 overflow-y-auto rounded-2xl border border-slate-200 bg-slate-50 p-3 text-xs leading-relaxed dark:border-slate-800 dark:bg-slate-950">
          {shown.length === 0 && <p class="text-slate-500">{t("log.empty")}</p>}
          {shown.map((l) => (
            <p key={l.id} class={"break-words " + LEVEL_STYLE[l.level]}>
              <span class="mr-2 select-none text-slate-400 dark:text-slate-600">{l.time.toLocaleTimeString()}</span>
              {l.text}
            </p>
          ))}
        </div>
      </Card>

      <div class="space-y-6">
        <Card>
          <span class="label mt-0">{t("log.lastAddress")}</span>
          <div class="flex items-center gap-2">
            <code class="mono flex-1 truncate rounded-xl border border-slate-200 bg-slate-50 px-3.5 py-2.5 text-lg font-bold tracking-wider text-brand dark:border-slate-800 dark:bg-slate-950 dark:text-sky-accent">
              {lastAddr || "——————"}
            </code>
            <button type="button" class="icon-btn size-11" disabled={!lastAddr} title={t("log.copy")} aria-label={t("log.copy")} onClick={copy}>
              {copied ? <Check size={18} class="text-emerald-500" /> : <Copy size={18} />}
            </button>
          </div>
        </Card>

        <Card title={t("log.console")} icon={SquareTerminal}>
          <form onSubmit={send}>
            <Field label={t("log.device")}>
              <select class="input" value={deviceId} onChange={(e) => setDeviceId(e.currentTarget.value)}>
                <option value="">—</option>
                {devices.map((d) => <option key={d.id} value={d.id}>{d.name}</option>)}
              </select>
            </Field>
            <Field label={t("log.command")}>
              <input class="input mono" list="cmd-suggestions" value={command} placeholder={t("log.commandPlaceholder")}
                autoCapitalize="off" autoCorrect="off" spellcheck={false} onInput={(e) => setCommand(e.currentTarget.value)} />
              <datalist id="cmd-suggestions">{SUGGESTIONS.map((s) => <option key={s} value={s} />)}</datalist>
            </Field>
            <div class="mt-2 flex flex-wrap gap-1.5">
              {SUGGESTIONS.map((s) => (
                <button key={s} type="button" class="chip mono hover:border-sky-accent hover:text-brand dark:hover:text-sky-accent"
                  onClick={() => setCommand((c) => (c && !c.endsWith(" ") ? c + " " : c) + s + " ")}>{s}</button>
              ))}
            </div>
            <Button class="mt-4 w-full" icon={Send} busy={busy} type="submit" onClick={send}>{t("log.send")}</Button>
          </form>
        </Card>
      </div>
    </div>
  );
}
