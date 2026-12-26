// haven-io: web interface build.
// - Preact + Tailwind, everything is bundled (no Internet call: the board must work offline).
// - The output goes to ../firmware/data/web_interface_data (the board's LittleFS filesystem).
// - Each file (the font too) is compressed to .gz and the original deleted: the board's server
//   sends the .gz as is (Content-Encoding: gzip header).
import { defineConfig } from "vite";
import preact from "@preact/preset-vite";
import tailwindcss from "@tailwindcss/vite";
import { gzipSync } from "node:zlib";
import { readdirSync, readFileSync, writeFileSync, unlinkSync, statSync } from "node:fs";
import { join, resolve } from "node:path";

const OUT_DIR = resolve(import.meta.dirname, "../firmware/data/web_interface_data");

function gzipOutput() {
  return {
    name: "haven-gzip",
    apply: "build",
    closeBundle() {
      const walk = (dir) => readdirSync(dir).forEach((name) => {
        const file = join(dir, name);
        if (statSync(file).isDirectory()) return walk(file);
        if (!/\.(html|js|css|svg|json|woff2)$/.test(name)) return; // .woff2 too: the server only looks for .gz
        writeFileSync(file + ".gz", gzipSync(readFileSync(file), { level: 9 }));
        unlinkSync(file);
      });
      walk(OUT_DIR);
    },
  };
}

export default defineConfig({
  plugins: [preact(), tailwindcss(), gzipOutput()],
  build: {
    outDir: OUT_DIR,
    emptyOutDir: true,
    target: "es2019",
    assetsDir: "a",
    modulePreload: { polyfill: false },
    reportCompressedSize: true,
    rollupOptions: {
      input: { index: resolve(import.meta.dirname, "index.html"), setup: resolve(import.meta.dirname, "setup.html") },
      // Short names: the board limits the length of file paths.
      output: {
        entryFileNames: "a/[hash:8].js",
        chunkFileNames: "a/[hash:8].js",
        assetFileNames: "a/[hash:8][extname]",
      },
    },
  },
  server: {
    // "npm run dev": the API is requested from a board (or the demo server).
    proxy: {
      "/api": process.env.HAVEN_DEVICE || "http://localhost:8080",
      "/ws": { target: (process.env.HAVEN_DEVICE || "http://localhost:8080").replace(/^http/, "ws"), ws: true },
    },
  },
});
