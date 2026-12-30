// haven-io: small interface elements reused everywhere (card, field, switch, dialog, blind drawing).
import { useEffect, useState } from "preact/hooks";
import { X, Eye, EyeOff, Upload } from "lucide-preact";
import { useI18n } from "../i18n/index.js";

export const clampPos = (p) => Math.round(Math.min(100, Math.max(0, Number(p) || 0)));

// Position in words: "Closed", "Open", or how much it is open ("45 % open"). Before, a closed
// blind showed "0 % open", which is right but harder to read.
export const positionLabel = (t, pos) => {
  if (pos <= 0) return t("devices.isClosed");
  if (pos >= 100) return t("devices.isOpen");
  return t("devices.position", { value: pos });
};

// Small blind drawing: the striped part is closed.
export function ShutterGauge({ pos }) {
  return (
    <div class="relative h-14 w-11 shrink-0 overflow-hidden rounded-lg border-2 border-slate-300 bg-sky-100 dark:border-slate-600 dark:bg-sky-950/60" aria-hidden="true">
      <div class="absolute inset-x-0 bottom-0 h-1/3 bg-gradient-to-t from-sky-200 dark:from-sky-900/60" />
      <div class="absolute inset-x-0 top-0 transition-[height] duration-700"
        style={{ height: 100 - pos + "%", background: "repeating-linear-gradient(to bottom, #64748b 0 4px, #94a3b8 4px 6px)" }} />
    </div>
  );
}

export function Card({ title, icon: Icon, actions, children, class: cls = "" }) {
  return (
    <section class={"card " + cls}>
      {(title || actions) && (
        <div class="mb-4 flex items-center justify-between gap-3">
          <h2 class="flex min-w-0 items-center gap-2.5 text-base font-bold tracking-tight">
            {Icon && (
              <span class="flex size-8 shrink-0 items-center justify-center rounded-xl bg-sky-500/10 text-brand dark:text-sky-accent">
                <Icon size={18} />
              </span>
            )}
            <span class="truncate">{title}</span>
          </h2>
          {actions && <div class="flex shrink-0 items-center gap-1">{actions}</div>}
        </div>
      )}
      {children}
    </section>
  );
}

export function Field({ label, hint, children }) {
  return (
    <label class="block">
      <span class="label">{label}</span>
      {children}
      {hint && <span class="mt-1.5 block text-xs text-slate-500 dark:text-slate-400">{hint}</span>}
    </label>
  );
}

export function TextInput({ value, onValue, type = "text", ...rest }) {
  return <input class="input" type={type} value={value ?? ""} onInput={(e) => onValue(e.currentTarget.value)} {...rest} />;
}

export function PasswordInput({ value, onValue, ...rest }) {
  const { t } = useI18n();
  const [show, setShow] = useState(false);
  return (
    <div class="relative">
      <input class="input pr-11" type={show ? "text" : "password"} value={value ?? ""} onInput={(e) => onValue(e.currentTarget.value)} {...rest} />
      <button type="button" class="icon-btn absolute right-1 top-1/2 size-8 -translate-y-1/2" title={t("wifi.show")} aria-label={t("wifi.show")} onClick={() => setShow(!show)}>
        {show ? <EyeOff size={16} /> : <Eye size={16} />}
      </button>
    </div>
  );
}

export function Toggle({ checked, onChange, label, disabled }) {
  return (
    <label class={"flex items-center justify-between gap-4 py-2.5 " + (disabled ? "opacity-50" : "cursor-pointer")}>
      <span class="text-sm font-medium text-slate-700 dark:text-slate-200">{label}</span>
      <span class="relative inline-flex shrink-0">
        <input type="checkbox" class="peer sr-only" checked={!!checked} disabled={disabled} onChange={(e) => onChange(e.currentTarget.checked)} />
        <span class="h-6 w-11 rounded-full bg-slate-300 transition peer-checked:bg-brand peer-focus-visible:ring-2 peer-focus-visible:ring-sky-accent dark:bg-slate-700 dark:peer-checked:bg-sky-500" />
        <span class="pointer-events-none absolute left-0.5 top-0.5 size-5 rounded-full bg-white shadow transition peer-checked:translate-x-5" />
      </span>
    </label>
  );
}

export function Spinner({ size = 16 }) {
  return <span class="inline-block animate-spin rounded-full border-2 border-current border-t-transparent" style={{ width: size, height: size }} />;
}

// Class names written in full: Tailwind only keeps the classes it sees in the code.
const VARIANTS = { primary: "btn-primary", ghost: "btn-ghost", danger: "btn-danger" };

// Button that shows a spinner during an action.
export function Button({ variant = "primary", busy, icon: Icon, children, class: cls = "", ...rest }) {
  return (
    <button type="button" class={`${VARIANTS[variant]} ${cls}`} disabled={busy || rest.disabled} {...rest}>
      {busy ? <Spinner /> : Icon && <Icon size={16} />}
      {children}
    </button>
  );
}

export function Notice({ tone = "info", children }) {
  const tones = {
    info: "border-sky-500/20 bg-sky-500/10 text-sky-800 dark:text-sky-200",
    warn: "border-amber-500/25 bg-amber-500/10 text-amber-800 dark:text-amber-200",
    error: "border-rose-500/25 bg-rose-500/10 text-rose-700 dark:text-rose-200",
    ok: "border-emerald-500/25 bg-emerald-500/10 text-emerald-800 dark:text-emerald-200",
  };
  return <p class={`mt-3 rounded-xl border px-3.5 py-2.5 text-sm ${tones[tone]}`}>{children}</p>;
}

// File picker, with a styled button instead of the browser field.
export function FilePicker({ file, onFile, accept }) {
  const { t } = useI18n();
  return (
    <label class="flex min-w-0 flex-1 cursor-pointer items-center gap-2 rounded-xl border border-dashed border-slate-300 px-3 py-2.5 text-sm transition hover:border-sky-accent dark:border-slate-700">
      <Upload size={16} class="shrink-0 text-slate-400" />
      <span class={"truncate " + (file ? "font-semibold" : "text-slate-500")}>{file ? file.name : t("update.choose")}</span>
      <input type="file" class="sr-only" accept={accept} onChange={(e) => onFile(e.currentTarget.files[0] || null)} />
    </label>
  );
}

// wide: for a dialog with many settings (two columns on a large screen).
export function Modal({ title, onClose, children, footer, wide = false }) {
  const { t } = useI18n();
  useEffect(() => {
    const onKey = (e) => e.key === "Escape" && onClose();
    addEventListener("keydown", onKey);
    return () => removeEventListener("keydown", onKey);
  }, [onClose]);
  return (
    // Click on the dark background closes the window; the keyboard has Escape and the close button.
    <div /* NOSONAR: S6848, mouse shortcut only */ class="fixed inset-0 z-50 flex items-end justify-center bg-slate-950/70 backdrop-blur-sm sm:items-center sm:p-4" onClick={(e) => e.target === e.currentTarget && onClose()}>
      <div role="dialog" aria-modal="true" class={"glass max-h-[92vh] w-full overflow-y-auto rounded-t-3xl bg-white p-5 shadow-2xl sm:rounded-3xl dark:bg-slate-900/95 " + (wide ? "sm:max-w-3xl sm:p-6" : "sm:max-w-lg")}>
        <div class="mb-2 flex items-center justify-between gap-3">
          <h2 class="text-lg font-extrabold tracking-tight">{title}</h2>
          <button type="button" class="icon-btn" onClick={onClose} aria-label={t("common.close")}><X size={18} /></button>
        </div>
        {children}
        {footer && <div class="mt-6 flex flex-wrap justify-end gap-2">{footer}</div>}
      </div>
    </div>
  );
}

export function InfoList({ items }) {
  return (
    <dl class="mt-2 grid grid-cols-[auto_1fr] gap-x-4 gap-y-1.5 rounded-2xl border border-slate-200 bg-slate-50 p-3.5 text-sm dark:border-slate-800 dark:bg-slate-950/60">
      {items.filter(Boolean).map(([k, v]) => [
        <dt key={k + "k"} class="text-xs font-semibold uppercase tracking-widest text-slate-500">{k}</dt>,
        <dd key={k + "v"} class="min-w-0 break-all">{v}</dd>,
      ])}
    </dl>
  );
}
