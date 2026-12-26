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

const gets = {
  "/api/devices": () => devices,
  "/api/remotes": () => remotes,
  "/api/info": () => ({ version: "mock", uptimeSeconds: 93780, buildTime: "Dec 24 2026 10:00:00", otaAvailable: false, webPasswordSet: false }),
  "/api/lastaddr": () => ({ address: "B60D1A" }),
  "/api/mqtt": () => ({ server: "192.168.1.10", port: 1883, user: "mqtt", passwordSet: true, discovery: "homeassistant" }),
  "/api/wifi": () => ({ ssid: "MonWiFi", currentSsid: "MonWiFi", connected: true, webPasswordSet: false }),
  "/api/network": () => ({ dhcp: true, ip: "192.168.1.50", mask: "255.255.255.0", gateway: "192.168.1.1", dns1: "192.168.1.1", dns2: "", hostname: "haven-io", sntp: "pool.ntp.org" }),
  "/api/wifi-scan": () => ({ networks: [
    { ssid: "MonWiFi", rssi: -48, secure: true }, { ssid: "Livebox-1234", rssi: -67, secure: true },
    { ssid: "MonWiFi", rssi: -80, secure: true }, { ssid: "Voisin_5G", rssi: -82, secure: true }, { ssid: "FreeWifi", rssi: -88, secure: false },
  ] }),
  "/api/fallback": () => ({ enabled: true, retriesBoot: 3, retriesRunning: 5, timeout: 600 }),
  "/api/display": () => ({ enabled: true }),
  "/api/security": () => ({ user: "admin", passwordSet: false }),
  "/api/syslog": () => ({ enabled: false, server: "", port: 514, tag: "haven-io" }),
};

const MIME = { ".html": "text/html; charset=utf-8", ".js": "text/javascript", ".css": "text/css", ".svg": "image/svg+xml", ".json": "application/json", ".woff2": "font/woff2" };

function post(url, body) {
  if (url === "/api/action") {
    const d = devices.find((x) => x.id === body.deviceId);
    if (d && body.action === "open") d.position = 100;
    if (d && body.action === "close") d.position = 0;
    return { success: true, message: `[mock] ${body.action} ${d ? d.name : body.deviceId}` };
  }
  return { success: true, message: `[mock] ${url} OK` };
}

http.createServer((req, res) => {
  const url = new URL(req.url, "http://x").pathname;
  if (url.startsWith("/api/")) {
    let raw = "";
    req.on("data", (c) => (raw += c));
    req.on("end", () => {
      let body = {};
      try { body = JSON.parse(raw || "{}"); } catch { /* file upload form */ }
      const data = req.method === "GET" ? (gets[url] ? gets[url]() : {}) : post(url, body);
      console.log(req.method, url, req.method === "GET" ? "" : raw.slice(0, 120));
      res.writeHead(200, { "Content-Type": "application/json" });
      res.end(JSON.stringify(data));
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
