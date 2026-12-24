// haven-io : accès à l'API de la carte (/api/*). Même format que l'ancienne interface.

async function readJson(response) {
  try {
    return await response.json();
  } catch {
    return {};
  }
}

async function request(url, options = {}) {
  const method = (options.method || "GET").toUpperCase();
  const finalUrl = method === "GET" ? url + (url.includes("?") ? "&" : "?") + "_=" + Date.now() : url;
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
    const response = await fetch(url);
    if (!response.ok) throw new Error("HTTP " + response.status);
    const link = document.createElement("a");
    link.href = URL.createObjectURL(await response.blob());
    link.download = filename;
    link.click();
    URL.revokeObjectURL(link.href);
  },
  // Commande de la console (/api/command), utilisée pour la plupart des réglages des volets.
  command: (command, extra = {}) => request("/api/command", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ command, ...extra }),
  }),
};
