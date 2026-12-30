// haven-io: "Devices" screen: blinds (open / stop / close, settings) and linked remotes.
import { useEffect, useState } from "preact/hooks";
import { Blinds, ChevronDown, ChevronUp, CircleHelp, Link, Pencil, Plus, Radio, Square, Trash2, Unlink } from "lucide-preact";
import { api } from "../api.js";
import { useI18n } from "../i18n/index.js";
import { linkedDevices, useApp } from "../store.jsx";
import { Button, Card, Field, InfoList, Modal, Notice, TextInput, Toggle } from "../components/ui.jsx";

const clampPos = (p) => Math.round(Math.min(100, Math.max(0, Number(p) || 0)));

// Small blind drawing: the striped part is closed.
function ShutterGauge({ pos }) {
  return (
    <div class="relative h-14 w-11 shrink-0 overflow-hidden rounded-lg border-2 border-slate-300 bg-sky-100 dark:border-slate-600 dark:bg-sky-950/60" aria-hidden="true">
      <div class="absolute inset-x-0 bottom-0 h-1/3 bg-gradient-to-t from-sky-200 dark:from-sky-900/60" />
      <div class="absolute inset-x-0 top-0 transition-[height] duration-700"
        style={{ height: 100 - pos + "%", background: "repeating-linear-gradient(to bottom, #64748b 0 4px, #94a3b8 4px 6px)" }} />
    </div>
  );
}

function DeviceTile({ device }) {
  const { t } = useI18n();
  const { act, openModal } = useApp();
  const [busy, setBusy] = useState(null);
  const pos = clampPos(device.position);

  const move = async (action, label) => {
    setBusy(action);
    await act(() => api.post("/api/action", { deviceId: device.id, action }), t("devices.sent", { action: label, name: device.name }));
    setBusy(null);
  };
  const buttons = [
    ["open", t("devices.open"), ChevronUp],
    ["stop", t("devices.stop"), Square],
    ["close", t("devices.close"), ChevronDown],
  ];

  return (
    <div class="rounded-2xl border border-slate-200 bg-white p-4 transition hover:border-sky-accent/40 dark:border-slate-800 dark:bg-slate-900">
      <div class="flex items-start gap-3">
        <ShutterGauge pos={pos} />
        <div class="min-w-0 flex-1">
          <div class="truncate font-bold">{device.name}</div>
          {device.description && <div class="truncate text-xs text-slate-500">{device.description}</div>}
          <div class="mt-1.5 flex flex-wrap gap-1.5">
            <span class="chip">{t("devices.position", { value: pos })}</span>
            {!device.paired && <span class="chip border-amber-500/30 bg-amber-500/10 text-amber-700 dark:text-amber-300">{t("devices.notPaired")}</span>}
          </div>
        </div>
        <button type="button" class="icon-btn" title={t("common.edit")} aria-label={t("common.edit") + " " + device.name}
          onClick={() => openModal(<DeviceEditModal device={device} />)}>
          <Pencil size={17} />
        </button>
      </div>
      <div class="mt-4 grid grid-cols-3 gap-2">
        {buttons.map(([action, label, Icon]) => (
          <button key={action} type="button" title={label} aria-label={label + " " + device.name} disabled={busy === action}
            class="btn border border-slate-200 bg-slate-50 py-3 text-slate-700 hover:border-sky-accent hover:bg-sky-500/10 hover:text-brand dark:border-slate-700 dark:bg-slate-800/60 dark:text-slate-200 dark:hover:text-sky-accent"
            onClick={() => move(action, label)}>
            <Icon size={action === "stop" ? 15 : 20} fill={action === "stop" ? "currentColor" : "none"} />
          </button>
        ))}
      </div>
    </div>
  );
}

function HelpModal({ titleKey, textKey }) {
  const { t } = useI18n();
  const { closeModal } = useApp();
  const steps = t(textKey).split("\n\n").map((block) => block.split("\n"));
  return (
    <Modal title={t(titleKey)} onClose={closeModal} footer={<Button onClick={closeModal}>{t("common.close")}</Button>}>
      <ol class="mt-3 space-y-4">
        {steps.map(([head, ...rest], i) => (
          <li key={i} class="flex gap-3">
            <span class="flex size-7 shrink-0 items-center justify-center rounded-full bg-brand text-sm font-bold text-white dark:bg-sky-500 dark:text-slate-950">{i + 1}</span>
            <div class="pt-0.5 text-sm">
              <div class="font-bold">{head}</div>
              {rest.map((line, j) => <p key={j} class="mt-0.5 text-slate-600 dark:text-slate-400">{line}</p>)}
            </div>
          </li>
        ))}
      </ol>
    </Modal>
  );
}

function DeviceAddModal() {
  const { t } = useI18n();
  const { act, closeModal, refreshDevices } = useApp();
  const [name, setName] = useState("");
  const [busy, setBusy] = useState(false);
  const save = async (e) => {
    e && e.preventDefault();
    if (!name.trim()) return;
    setBusy(true);
    const ok = await act(() => api.command("new1W " + name.trim()));
    setBusy(false);
    if (ok) { await refreshDevices(); closeModal(); }
  };
  return (
    <Modal title={t("deviceAdd.title")} onClose={closeModal}
      footer={[<Button key="c" variant="ghost" onClick={closeModal}>{t("common.cancel")}</Button>,
        <Button key="s" icon={Plus} busy={busy} disabled={!name.trim()} onClick={save}>{t("common.add")}</Button>]}>
      <form onSubmit={save}>
        <Field label={t("deviceAdd.name")}>
          <TextInput value={name} onValue={setName} placeholder={t("deviceAdd.placeholder")} autoFocus maxLength={40} />
        </Field>
      </form>
    </Modal>
  );
}

// Home Assistant cover types (device_class), in the same order as the firmware list.
const COVER_TYPES = ["shutter", "blind", "shade", "awning", "curtain", "window", "garage", "gate", "door", "damper"];

function DeviceEditModal({ device: initial }) {
  const { t } = useI18n();
  const { act, closeModal, refreshDevices } = useApp();
  const [device, setDevice] = useState(initial);
  const [name, setName] = useState(initial.name || "");
  const [travel, setTravel] = useState(String(initial.travel_time ?? ""));
  const [travelDown, setTravelDown] = useState(String(initial.travel_time_down ?? initial.travel_time ?? ""));
  const [repeat, setRepeat] = useState(!!initial.repeatOnNoResponse);
  const [type, setType] = useState(initial.device_class || "shutter");
  const [room, setRoom] = useState(initial.area || "");
  const [locked, setLocked] = useState(!!initial.active);
  const [confirmDelete, setConfirmDelete] = useState(false);
  const [busy, setBusy] = useState(null);

  // Re-read the blind: the displayed list may be a bit old.
  useEffect(() => {
    api.get("/api/devices").then((list) => {
      const d = (list || []).find((x) => x.id === initial.id);
      if (d) {
        setDevice(d);
        setType(d.device_class || "shutter");
        setRoom(d.area || "");
      }
    }).catch(() => {});
  }, []);

  const run = (command) => api.command(command, { deviceId: device.id });

  const save = async () => {
    setBusy("save");
    let ok = true;
    if (name.trim() && name.trim() !== device.name) ok = !!(await act(() => run("edit1W " + name.trim()))) && ok;
    const up = parseInt(travel, 10);
    const down = parseInt(travelDown, 10);
    if (ok && up > 0 && down > 0 && (up !== device.travel_time || down !== (device.travel_time_down ?? device.travel_time)))
      ok = !!(await act(() => run("time1W " + up + " " + down))) && ok;
    if (ok && repeat !== !!device.repeatOnNoResponse) ok = !!(await act(() => run("repeat1W " + (repeat ? "1" : "0")))) && ok;
    if (ok && type !== (device.device_class || "shutter")) ok = !!(await act(() => run("type1W " + type))) && ok;
    if (ok && room.trim() !== (device.area || "")) ok = !!(await act(() => run(("room1W " + room.trim()).trim()))) && ok;
    setBusy(null);
    await refreshDevices();
    if (ok) closeModal();
  };

  const simple = async (key, command, close) => {
    setBusy(key);
    const ok = await act(() => run(command));
    setBusy(null);
    await refreshDevices();
    if (ok && close) closeModal();
  };

  return (
    <Modal title={t("deviceEdit.title", { name: device.name || device.description })} onClose={closeModal} wide
      footer={[<Button key="c" variant="ghost" onClick={closeModal}>{t("common.cancel")}</Button>,
        <Button key="s" busy={busy === "save"} onClick={save}>{t("common.save")}</Button>]}>
      <div class="grid gap-x-6 md:grid-cols-2">
        <div>
          <InfoList items={[
            [t("info.id"), <span key="id" class="mono">{device.id}</span>],
            device.description && [t("info.description"), device.description],
            [t("info.position"), clampPos(device.position) + " %"],
            [t("info.paired"), device.paired ? t("common.yes") : t("common.no")],
          ]} />
          <Field label={t("deviceEdit.name")}><TextInput value={name} onValue={setName} maxLength={40} /></Field>
        </div>
        <div>
          <Field label={t("deviceEdit.type")} hint={t("deviceEdit.typeHint")}>
            <select class="input" value={type} onChange={(e) => setType(e.currentTarget.value)}>
              {COVER_TYPES.map((c) => <option key={c} value={c}>{t("coverType." + c)}</option>)}
            </select>
          </Field>
          <Field label={t("deviceEdit.room")} hint={t("deviceEdit.roomHint")}>
            <TextInput value={room} onValue={setRoom} maxLength={40} />
          </Field>
        </div>
        <Field label={t("deviceEdit.travel")} hint={t("deviceEdit.travelHint")}>
          <TextInput type="number" min="1" max="300" inputMode="numeric" value={travel} onValue={setTravel} />
        </Field>
        <Field label={t("deviceEdit.travelDown")} hint={t("deviceEdit.travelDownHint")}>
          <TextInput type="number" min="1" max="300" inputMode="numeric" value={travelDown} onValue={setTravelDown} />
        </Field>
      </div>
      <div class="mt-2"><Toggle label={t("deviceEdit.repeat")} checked={repeat} onChange={setRepeat} /></div>

      <div class="mt-4 grid gap-4 md:grid-cols-2">
      <div class="rounded-2xl border border-slate-200 p-4 dark:border-slate-800">
        <div class="text-sm font-bold">{t("deviceEdit.pairing")}</div>
        <p class="mt-1 text-xs text-slate-500 dark:text-slate-400">{t("deviceEdit.pairingHint")}</p>
        <div class="mt-3 flex flex-wrap gap-2">
          <Button icon={Link} busy={busy === "pair"} onClick={() => simple("pair", "add")}>{t("deviceEdit.pair")}</Button>
          <Button variant="ghost" icon={Unlink} busy={busy === "unpair"} disabled={locked} title={locked ? t("deviceEdit.locked") : ""}
            onClick={() => simple("unpair", "remove")}>{t("deviceEdit.unpair")}</Button>
        </div>
        <div class="mt-2"><Toggle label={t("deviceEdit.lock")} checked={locked} onChange={setLocked} /></div>
        {locked && <p class="text-xs text-slate-500 dark:text-slate-400">{t("deviceEdit.locked")}</p>}
      </div>

      <div class="rounded-2xl border border-rose-500/20 p-4">
        {!confirmDelete ? (
          <div class="flex flex-wrap items-center justify-between gap-3">
            <p class="text-xs text-slate-500 dark:text-slate-400">{t("deviceEdit.deleteHint")}</p>
            <Button variant="danger" icon={Trash2} disabled={locked} onClick={() => setConfirmDelete(true)}>{t("common.delete")}</Button>
          </div>
        ) : (
          <div>
            <p class="text-sm font-semibold text-rose-600 dark:text-rose-300">{t("deviceEdit.confirmDelete", { name: device.name })}</p>
            <div class="mt-3 flex gap-2">
              <Button variant="danger" icon={Trash2} busy={busy === "delete"} onClick={() => simple("delete", "del1W", true)}>{t("common.confirm")}</Button>
              <Button variant="ghost" onClick={() => setConfirmDelete(false)}>{t("common.cancel")}</Button>
            </div>
          </div>
        )}
      </div>
      </div>
    </Modal>
  );
}

function RemoteAddModal() {
  const { t } = useI18n();
  const { act, closeModal, refreshRemotes, lastAddr } = useApp();
  const [id, setId] = useState(lastAddr || "");
  const [name, setName] = useState("");
  const [busy, setBusy] = useState(false);
  const ready = id.trim() && name.trim();
  const save = async (e) => {
    e && e.preventDefault();
    if (!ready) return;
    setBusy(true);
    const ok = await act(() => api.command("newRemote " + id.trim() + " " + name.trim()));
    setBusy(false);
    if (ok) { await refreshRemotes(); closeModal(); }
  };
  return (
    <Modal title={t("remoteAdd.title")} onClose={closeModal}
      footer={[<Button key="c" variant="ghost" onClick={closeModal}>{t("common.cancel")}</Button>,
        <Button key="s" icon={Plus} busy={busy} disabled={!ready} onClick={save}>{t("common.add")}</Button>]}>
      <form onSubmit={save}>
        <Field label={t("remoteAdd.id")} hint={t("remoteAdd.idHint")}>
          <TextInput class="input mono" value={id} onValue={setId} placeholder="a1b2c3" maxLength={6} />
        </Field>
        <Field label={t("remoteAdd.name")}>
          <TextInput value={name} onValue={setName} placeholder={t("remoteAdd.placeholder")} maxLength={40} autoFocus />
        </Field>
      </form>
    </Modal>
  );
}

function RemoteEditModal({ remote }) {
  const { t } = useI18n();
  const { act, closeModal, refreshRemotes, devices, remotes } = useApp();
  const current = remotes.find((r) => r.id === remote.id) || remote;
  const linked = linkedDevices(current, devices);
  const free = devices.filter((d) => !linked.some((l) => l.id === d.id));
  const [name, setName] = useState(remote.name || "");
  const [choice, setChoice] = useState("");
  const [busy, setBusy] = useState(null);
  const [confirmDelete, setConfirmDelete] = useState(false);
  const selected = choice || (free[0] && free[0].id) || "";

  const run = async (key, fn, close) => {
    setBusy(key);
    const ok = await act(fn);
    setBusy(null);
    await refreshRemotes();
    if (ok && close) closeModal();
  };
  const save = () => {
    if (!name.trim() || name.trim() === current.name) return closeModal();
    // The board reads "editRemote <address> <name>": the address comes first, in the command itself.
    run("save", () => api.command("editRemote " + current.id + " " + name.trim()), true);
  };

  return (
    <Modal title={t("remoteEdit.title")} onClose={closeModal}
      footer={[<Button key="c" variant="ghost" onClick={closeModal}>{t("common.cancel")}</Button>,
        <Button key="s" busy={busy === "save"} onClick={save}>{t("common.save")}</Button>]}>
      <InfoList items={[[t("remotes.id"), <span key="id" class="mono">{current.id}</span>]]} />
      <Field label={t("remoteAdd.name")}><TextInput value={name} onValue={setName} maxLength={40} /></Field>

      <div class="mt-4 rounded-2xl border border-slate-200 p-4 dark:border-slate-800">
        <div class="text-sm font-bold">{t("remoteEdit.links")}</div>
        {linked.length === 0 && <p class="mt-1 text-xs text-slate-500">{t("remotes.noneLinked")}</p>}
        <ul class="mt-2 space-y-1.5">
          {linked.map((l) => (
            <li key={l.ref} class="flex items-center justify-between gap-2 rounded-xl bg-slate-50 px-3 py-2 text-sm dark:bg-slate-950/60">
              <span class="truncate font-medium">{l.name}</span>
              <Button variant="ghost" class="px-3 py-1.5" icon={Unlink} busy={busy === "u" + l.ref}
                onClick={() => run("u" + l.ref, () => api.command("unlinkRemote " + current.id + " " + l.id))}>{t("remoteEdit.unlink")}</Button>
            </li>
          ))}
        </ul>
        {free.length > 0 && (
          <div class="mt-3 flex gap-2">
            <select class="input" value={selected} onChange={(e) => setChoice(e.currentTarget.value)} aria-label={t("remoteEdit.device")}>
              {free.map((d) => <option key={d.id} value={d.id}>{d.name}</option>)}
            </select>
            <Button icon={Link} busy={busy === "link"} onClick={() => run("link", () => api.command("linkRemote " + current.id + " " + selected))}>{t("remoteEdit.link")}</Button>
          </div>
        )}
      </div>

      <div class="mt-4 rounded-2xl border border-rose-500/20 p-4">
        {!confirmDelete ? (
          <div class="flex justify-end"><Button variant="danger" icon={Trash2} onClick={() => setConfirmDelete(true)}>{t("common.delete")}</Button></div>
        ) : (
          <div>
            <p class="text-sm font-semibold text-rose-600 dark:text-rose-300">{t("remoteEdit.confirmDelete", { name: current.name })}</p>
            <div class="mt-3 flex gap-2">
              <Button variant="danger" icon={Trash2} busy={busy === "del"} onClick={() => run("del", () => api.command("delRemote " + current.id), true)}>{t("common.confirm")}</Button>
              <Button variant="ghost" onClick={() => setConfirmDelete(false)}>{t("common.cancel")}</Button>
            </div>
          </div>
        )}
      </div>
    </Modal>
  );
}

export function DevicesPage() {
  const { t } = useI18n();
  const { devices, remotes, openModal } = useApp();
  const help = (titleKey, textKey) => (
    <button type="button" class="icon-btn" title={t("common.help")} aria-label={t("common.help")} onClick={() => openModal(<HelpModal titleKey={titleKey} textKey={textKey} />)}>
      <CircleHelp size={18} />
    </button>
  );
  const add = (node, label) => (
    <button type="button" class="icon-btn bg-brand text-white hover:bg-brand-dark hover:text-white dark:bg-sky-500 dark:text-slate-950 dark:hover:bg-sky-accent dark:hover:text-slate-950"
      title={label} aria-label={label} onClick={() => openModal(node)}>
      <Plus size={18} />
    </button>
  );

  return (
    <div class="space-y-6">
      <Card title={t("devices.title")} icon={Blinds} actions={[help("help.device.title", "help.device"), add(<DeviceAddModal />, t("deviceAdd.title"))]}>
        {devices.length === 0 ? (
          <Notice>{t("devices.empty")}</Notice>
        ) : (
          <div class="grid gap-3 sm:grid-cols-2 xl:grid-cols-3">
            {devices.map((d) => <DeviceTile key={d.id} device={d} />)}
          </div>
        )}
      </Card>

      <Card title={t("remotes.title")} icon={Radio} actions={[help("help.remote.title", "help.remote"), add(<RemoteAddModal />, t("remoteAdd.title"))]}>
        {remotes.length === 0 ? (
          <Notice>{t("remotes.empty")}</Notice>
        ) : (
          <ul class="divide-y divide-slate-200 dark:divide-slate-800">
            {remotes.map((r) => {
              const linked = linkedDevices(r, devices);
              return (
                <li key={r.id} class="flex items-center gap-3 py-3">
                  <span class="chip mono shrink-0">{r.id}</span>
                  <div class="min-w-0 flex-1">
                    <div class="truncate font-semibold">{r.name}</div>
                    <div class="truncate text-xs text-slate-500">{linked.length ? linked.map((l) => l.name).join(", ") : t("remotes.noneLinked")}</div>
                  </div>
                  <button type="button" class="icon-btn" title={t("common.edit")} aria-label={t("common.edit") + " " + r.name}
                    onClick={() => openModal(<RemoteEditModal remote={r} />)}>
                    <Pencil size={17} />
                  </button>
                </li>
              );
            })}
          </ul>
        )}
      </Card>
    </div>
  );
}
