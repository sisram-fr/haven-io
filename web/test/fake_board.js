// haven-io: fake board for the interface tests: answers of the API (like web/mock/server.mjs)
// and a fake WebSocket. Nothing leaves the test: fetch and WebSocket are replaced.
import { vi } from "vitest";

export function boardAnswers() {
  return {
    "/api/info": { version: "0.2.0", uptimeSeconds: 93780, buildTime: "Dec 30 2026 10:00:00", otaAvailable: false,
      webPasswordSet: false, heapFree: 187392, heapMinFree: 151552, heapLargestBlock: 110580 },
    "/api/devices": [
      { id: "a1b2c3", name: "Velux chambre", description: "VELUX_1", position: 0, paired: true, area: "Chambre" },
      { id: "d4e5f6", name: "Volet salon", description: "SALON", position: 35, paired: true, area: "Salon" },
    ],
    "/api/remotes": [],
    "/api/lastaddr": { address: "B60D1A" },
    "/api/mqtt": { server: "192.168.1.10", port: 1883, user: "mqtt", passwordSet: true, discovery: "homeassistant" },
    "/api/wifi": { ssid: "MonWiFi", currentSsid: "MonWiFi", connected: true, webPasswordSet: false },
    "/api/network": { dhcp: true, ip: "192.168.1.50", mask: "255.255.255.0", gateway: "192.168.1.1", dns1: "", dns2: "", hostname: "haven-io", sntp: "pool.ntp.org" },
    "/api/wifi-scan": [{ scanning: true }, { scanning: false, networks: [{ ssid: "MonWiFi", rssi: -48, secure: true }, { ssid: "FreeWifi", rssi: -88, secure: false }] }],
    "/api/fallback": { enabled: true, retriesBoot: 3, retriesRunning: 5, timeout: 600 },
    "/api/display": { enabled: true, page: { index: 1, count: 5, held: false, title: "Status" } },
    "/api/display/page": ({ action }) => ({ success: true, enabled: true,
      page: { index: action === "previous" ? 0 : 2, count: 5, held: action === "hold", title: action === "previous" ? "Blinds" : "Board" } }),
    "/api/power": { available: true, enabled: true, active: true, batteryPresent: true, onBattery: true, percent: 76, millivolts: 3920, low: false },
    "/api/security": { user: "admin", passwordSet: false },
    "/api/syslog": { enabled: false, server: "", port: 514, tag: "haven-io" },
    "/api/guest": { enabled: true, devices: ["d4e5f6"] },
    "/api/guest/devices": [
      { id: "d4e5f6", name: "Volet salon", position: 35, device_class: "shutter", area: "Salon" },
      { id: "c0ffee", name: "Store", position: 100, device_class: "blind", area: "" },
    ],
  };
}

// Replaces fetch. An answer can be a value, a list (one per call, the last one repeated),
// a function (request body) => value, or an Error (refused with its message).
export function installFakeBoard(overrides = {}) {
  const answers = { ...boardAnswers(), ...overrides };
  const calls = {};
  const posts = [];
  globalThis.fetch = vi.fn(async (url, options = {}) => {
    const path = new URL(url, location.origin).pathname;
    const method = (options.method || "GET").toUpperCase();
    let body = {};
    if (typeof options.body === "string") body = JSON.parse(options.body);
    if (method !== "GET") posts.push({ path, body, headers: options.headers });
    calls[path] = (calls[path] || 0) + 1;
    let answer = answers[path];
    if (Array.isArray(answer) && path === "/api/wifi-scan") answer = answer[Math.min(calls[path], answer.length) - 1];
    if (typeof answer === "function") answer = answer(body);
    if (answer instanceof Error) {
      return { ok: false, status: 403, json: async () => ({ success: false, message: answer.message }) };
    }
    if (answer === undefined) answer = { success: true, message: method + " " + path };
    return { ok: true, status: 200, json: async () => answer };
  });
  return { calls, posts };
}

// Fake WebSocket: the tests open or close it by hand.
export class FakeSocket {
  static all = [];
  constructor(url) { this.url = url; FakeSocket.all.push(this); }
  open() { this.onopen && this.onopen(); }
  receive(message) { this.onmessage && this.onmessage({ data: JSON.stringify(message) }); }
  close() { this.onclose && this.onclose(); }
  static last() { return FakeSocket.all[FakeSocket.all.length - 1]; }
}

export function installFakeSocket() {
  FakeSocket.all = [];
  globalThis.WebSocket = FakeSocket;
}
