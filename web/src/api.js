// haven-io: access to the board API (/api/*). Same format as the old interface.
// Audit C1: every request carries X-Haven-Request; the board refuses changes without it
// (a page from another site cannot add this header, so it cannot drive the board).

async function readJson(response) {
  try {
    return await response.json();
  } catch {
    return {};
  }
}

const HAVEN_HEADER = { "X-Haven-Request": "1" };

async function request(url, options = {}) {
  const method = (options.method || "GET").toUpperCase();
  options = { ...options, headers: { ...HAVEN_HEADER, ...(options.headers || {}) } };
  const separator = url.includes("?") ? "&" : "?";
  const finalUrl = method === "GET" ? url + separator + "_=" + Date.now() : url;  // GET: never from the cache
  let response;
  try {
    response = await fetch(finalUrl, method === "GET" ? { ...options, cache: "no-store" } : options);
  } catch {
    throw new Error("unreachable");
  }
  const data = await readJson(response);
  if (!response.ok) throw new Error(data.message || "HTTP " + response.status);
  return data;
}

export const api = {
  get: (url) => request(url),
  post: (url, payload = {}) =>
    request(url, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(payload) }),
  upload(url, file) {
    const form = new FormData();
    form.append("file", file);
    return request(url, { method: "POST", body: form });
  },
  async download(url, filename) {
    const response = await fetch(url, { headers: HAVEN_HEADER });
    if (!response.ok) throw new Error("HTTP " + response.status);
    const link = document.createElement("a");
    link.href = URL.createObjectURL(await response.blob());
    link.download = filename;
    link.click();
    URL.revokeObjectURL(link.href);
  },
  // Wi-Fi scan: the board scans in the background and answers "scanning" until it is done.
  // Gives up after about 20 s with an empty list (shown as "no network found").
  async scanWifi() {
    for (let tries = 0; tries < 20; tries++) {
      const result = await request("/api/wifi-scan");
      if (!result.scanning) return result;
      await new Promise((resolve) => setTimeout(resolve, 1000));
    }
    return { networks: [] };
  },
  // Console command (/api/command), used for most blind settings.
  command: (command, extra = {}) => request("/api/command", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ command, ...extra }),
  }),
};
