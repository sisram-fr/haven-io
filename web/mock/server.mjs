// haven-io: fake board server, to test the interface without hardware.
// Run: "npm run build" then "npm run mock" -> http://localhost:8080
// It serves the built interface (firmware/data/web_interface_data, .gz files like the board)
// and answers /api/* with made-up data (no key, no real device).
import http from "node:http";
import fs from "node:fs";
import path from "node:path";

const ROOT = path.resolve(import.meta.dirname, "../../firmware/data/web_interface_data");
const PORT = Number(process.env.PORT || 8080);

const devices = [
  { id: "a1b2c3", name: "Velux chambre", description: "VELUX_1", travel_time: 25, travel_time_down: 20, paired: true, active: true, repeatOnNoResponse: false, device_class: "blind", area: "", position: 0 },
  { id: "d4e5f6", name: "Volet salon", description: "SALON", travel_time: 30, travel_time_down: 24, paired: true, active: true, repeatOnNoResponse: true, device_class: "shutter", area: "Salon", position: 35 },
  { id: "0a1b2c", name: "Volet cuisine", description: "CUISINE", travel_time: 20, travel_time_down: 20, paired: false, active: false, repeatOnNoResponse: false, device_class: "shutter", area: "", position: 100 },
];
const remotes = [
  { id: "fd316f", name: "Living room remote", devices: ["d4e5f6"] },
  { id: "b4f36c", name: "Bedroom remote", devices: ["a1b2c3", "0a1b2c"] },
];

// Guest page: on, with one blind.
const guest = { enabled: true, devices: ["d4e5f6"] };
// Battery: on battery, power saving on (LilyGo board).
const power = { available: true, enabled: true, active: true, batteryPresent: true, onBattery: true, percent: 76, millivolts: 3920, low: false };
let wifiScanCalls = 0;  // the Wi-Fi scan answers "scanning" every other call
// Screen pages (like the board: one every 5 s, unless held).
const SCREEN_PAGES = ["Blinds", "Status", "Board", "Velux chambre", "Volet salon"];
const screen = { held: false, index: 0, since: Date.now() };
const screenPosition = () => screen.held ? screen.index : screen.index + Math.floor((Date.now() - screen.since) / 5000);
const displayPage = () => {
  const index = ((screenPosition() % SCREEN_PAGES.length) + SCREEN_PAGES.length) % SCREEN_PAGES.length;
  return { index, count: SCREEN_PAGES.length, held: screen.held, title: SCREEN_PAGES[index] };
};
const guestDevices = () => devices.filter((d) => d.paired && guest.devices.includes(d.id))
  .map(({ id, name, position, device_class, area }) => ({ id, name, position, device_class, area }));

const gets = {
  "/api/guest": () => guest,
  "/api/guest/devices": () => (guest.enabled ? guestDevices() : null),
  "/api/devices": () => devices,
  "/api/remotes": () => remotes,
  "/api/info": () => ({ version: "mock", uptimeSeconds: 93780, buildTime: "Dec 24 2026 10:00:00", otaAvailable: false, versionCheckBy: "browser", releaseRepo: "sisram-fr/haven-io", webPasswordSet: false, heapFree: 187392, heapMinFree: 151552, heapLargestBlock: 110580 }),
  "/api/lastaddr": () => ({ address: "B60D1A" }),
  "/api/mqtt": () => ({ server: "192.168.1.10",  // NOSONAR: S1313, invented demo data
    port: 1883, user: "mqtt", passwordSet: true, discovery: "homeassistant" }),
  "/api/wifi": () => ({ ssid: "MonWiFi", currentSsid: "MonWiFi", connected: true, webPasswordSet: false }),
  "/api/network": () => ({ dhcp: true, ip: "192.168.1.50", mask: "255.255.255.0", gateway: "192.168.1.1", dns1: "192.168.1.1",  // NOSONAR: S1313, invented demo data
    dns2: "", hostname: "haven-io", sntp: "pool.ntp.org" }),
  // Like the board: "scanning" on the first call, then the list.
  "/api/wifi-scan": () => (wifiScanCalls++ % 2 === 0 ? { scanning: true } : { scanning: false, networks: [
    { ssid: "MonWiFi", rssi: -48, secure: true }, { ssid: "Livebox-1234", rssi: -67, secure: true },
    { ssid: "MonWiFi", rssi: -80, secure: true }, { ssid: "Voisin_5G", rssi: -82, secure: true }, { ssid: "FreeWifi", rssi: -88, secure: false },
  ] }),
  "/api/fallback": () => ({ enabled: true, retriesBoot: 3, retriesRunning: 5, timeout: 600 }),
  "/api/display": () => ({ enabled: true, page: displayPage() }),
  "/api/power": () => ({ ...power, active: power.enabled && power.onBattery }),
  "/api/security": () => ({ user: "admin", passwordSet: false }),
  "/api/syslog": () => ({ enabled: false, server: "", port: 514, tag: "haven-io" }),
};

const MIME = { ".html": "text/html; charset=utf-8", ".js": "text/javascript", ".css": "text/css", ".svg": "image/svg+xml", ".json": "application/json", ".woff2": "font/woff2" };

// A blind order (main interface or guest page): the mock moves it at once.
function moveBlind(body) {
  const d = devices.find((x) => x.id === body.deviceId);
  if (d && body.action === "open") d.position = 100;
  if (d && body.action === "close") d.position = 0;
  return { success: true, message: `[mock] ${body.action} ${d ? d.name : body.deviceId}` };
}

// POST answers by route; null: refused (403), like the board.
const posts = {
  "/api/guest": (body) => {
    if (typeof body.enabled === "boolean") guest.enabled = body.enabled;
    if (Array.isArray(body.devices)) guest.devices = body.devices.filter((id) => devices.some((d) => d.id === id));
    return { success: true, message: "[mock] guest page saved", ...guest };
  },
  "/api/display/page": (body) => {
    const step = { previous: -1, next: 1, hold: 0, loop: 0 }[body.action];
    if (step === undefined) return null;
    screen.index = screenPosition() + step;
    screen.since = Date.now();
    if (body.action === "hold") screen.held = true;
    if (body.action === "loop") screen.held = false;
    return { success: true, enabled: true, page: displayPage() };
  },
  "/api/power": (body) => {
    if (typeof body.enabled === "boolean") power.enabled = body.enabled;
    return { success: true, message: "[mock] power saving saved", enabled: power.enabled };
  },
  "/api/action": moveBlind,
  "/api/guest/action": (body) => (guest.enabled && guest.devices.includes(body.deviceId) ? moveBlind(body) : null),
};

function post(url, body) {
  return posts[url] ? posts[url](body) : { success: true, message: `[mock] ${url} OK` };
}

// GET answers by route ({} for the others).
function get(url) {
  return gets[url] ? gets[url]() : {};
}

http.createServer((req, res) => {
  const url = new URL(req.url, "http://x").pathname;  // NOSONAR: S5332, base only to read the path
  if (url.startsWith("/api/")) {
    let raw = "";
    req.on("data", (c) => (raw += c));
    req.on("end", () => {
      let body = {};
      try { body = JSON.parse(raw || "{}"); } catch { /* file upload form */ }
      const data = req.method === "GET" ? get(url) : post(url, body);
      console.log(req.method, url, req.method === "GET" ? "" : raw.slice(0, 120));
      // null: refused, like the board for the guest page when it is off.
      res.writeHead(data === null ? 403 : 200, { "Content-Type": "application/json" });
      res.end(JSON.stringify(data === null ? { success: false, message: "Guest page not available" } : data));
    });
    return;
  }
  const file = path.join(ROOT, url === "/" ? "index.html" : decodeURIComponent(url));
  if (!file.startsWith(ROOT)) { res.writeHead(403); return res.end(); }
  const type = MIME[path.extname(file)] || "application/octet-stream";
  // Like the board: if the file does not exist, send its .gz version.
  fs.readFile(file, (err, buf) => {
    if (!err) { res.writeHead(200, { "Content-Type": type, "Cache-Control": "no-store" }); return res.end(buf); }
    fs.readFile(file + ".gz", (err2, gz) => {
      if (err2) { res.writeHead(404); return res.end("not found"); }
      res.writeHead(200, { "Content-Type": type, "Content-Encoding": "gzip", "Cache-Control": "no-store" });
      res.end(gz);
    });
  });
}).listen(PORT, () => console.log(`Haven-io (demo): http://localhost:${PORT}`));
