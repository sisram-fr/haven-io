// haven-io: checks docs/openapi.yaml against the firmware (run by the CI, docs job).
// - every route of firmware/src/network/web_server.cpp is described, and only those;
// - every non-GET operation requires the X-Haven-Request header;
// - every operation has a known tag, a summary, a unique operationId and responses;
// - every $ref points to something that exists, and no field name looks broken;
// - info.version equals firmware/VERSION.
// Usage (from the repository root): node .github/scripts/check_openapi.mjs
// js-yaml comes from docs/node_modules (npm ci in docs/).
import { readFileSync } from "node:fs";
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";
import path from "node:path";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..");
const require = createRequire(path.join(root, "docs", "package.json"));
const yaml = require("js-yaml");

const spec = yaml.load(readFileSync(path.join(root, "docs", "openapi.yaml"), "utf8"));
const server = readFileSync(path.join(root, "firmware", "src", "network", "web_server.cpp"), "utf8");
const firmwareVersion = readFileSync(path.join(root, "firmware", "VERSION"), "utf8").trim();

const errors = [];
const METHODS = ["get", "post", "put", "patch", "delete"];

// Routes of the firmware: server.on("/api/...", HTTP_GET, ...)
const firmwareRoutes = new Set();
for (const m of server.matchAll(/server\.on\("([^"]+)",\s*HTTP_([A-Z]+)/g)) {
  if (m[1] === "/") continue;  // web interface page, not part of the API
  firmwareRoutes.add(`${m[2].toLowerCase()} ${m[1]}`);
}

const specRoutes = new Set();
const operationIds = new Set();
const tags = new Set((spec.tags || []).map((t) => t.name));
for (const [route, item] of Object.entries(spec.paths || {})) {
  for (const method of METHODS) {
    const op = item[method];
    if (!op) continue;
    const name = `${method} ${route}`;
    specRoutes.add(name);
    if (!op.summary) errors.push(`${name}: no summary`);
    if (!op.responses || !Object.keys(op.responses).length) errors.push(`${name}: no responses`);
    if (!op.operationId) errors.push(`${name}: no operationId`);
    else if (operationIds.has(op.operationId)) errors.push(`${name}: operationId ${op.operationId} used twice`);
    else operationIds.add(op.operationId);
    if (!op.tags || !op.tags.length || op.tags.some((t) => !tags.has(t))) errors.push(`${name}: missing or unknown tag`);
    const header = (op.parameters || []).some((p) => p.$ref === "#/components/parameters/HavenRequest");
    if (method !== "get" && !header) errors.push(`${name}: X-Haven-Request header not required`);
  }
}

for (const r of firmwareRoutes) if (!specRoutes.has(r)) errors.push(`${r}: in the firmware, not in openapi.yaml`);
for (const r of specRoutes) if (!firmwareRoutes.has(r)) errors.push(`${r}: in openapi.yaml, not in the firmware`);

// Every $ref must resolve.
const resolve = (ref) => ref.replace(/^#\//, "").split("/").reduce((node, key) => (node == null ? node : node[key]), spec);
(function walk(node, where) {
  if (Array.isArray(node)) return node.forEach((n, i) => walk(n, `${where}[${i}]`));
  if (!node || typeof node !== "object") return;
  if (typeof node.$ref === "string" && resolve(node.$ref) === undefined) errors.push(`${where}: unknown $ref ${node.$ref}`);
  // A comma in an unquoted text inside { } silently becomes a new key: catch it.
  for (const key of Object.keys(node.properties || {})) {
    if (!/^[A-Za-z_][A-Za-z0-9_]*$/.test(key)) errors.push(`${where}.properties: odd field name "${key}" (unquoted comma?)`);
  }
  for (const [k, v] of Object.entries(node)) {
    if (v === null && !/^\d{3}$/.test(k)) errors.push(`${where}.${k}: empty value (unquoted comma?)`);
  }
  for (const [k, v] of Object.entries(node)) walk(v, `${where}.${k}`);
})(spec, "spec");

if (!/^3\.1\./.test(String(spec.openapi))) errors.push(`openapi: ${spec.openapi}, 3.1.x expected`);
if (spec.info?.version !== firmwareVersion) errors.push(`info.version ${spec.info?.version} differs from firmware/VERSION ${firmwareVersion}`);

if (errors.length) {
  for (const e of errors) console.error(`::error file=docs/openapi.yaml::${e}`);
  process.exit(1);
}
console.log(`openapi.yaml OK: ${specRoutes.size} operations, same routes as the firmware, version ${firmwareVersion}`);
