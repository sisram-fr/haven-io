// haven-io : construction de l'interface web.
// - Preact + Tailwind, tout est embarqué (aucun appel à Internet : la carte doit marcher hors ligne).
// - Le résultat va dans ../firmware/data/web_interface_data (système de fichiers LittleFS de la carte).
// - Chaque fichier texte est compressé en .gz et l'original supprimé : le serveur de la carte
//   envoie le .gz tel quel (en-tête Content-Encoding: gzip).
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
        if (!/\.(html|js|css|svg|json)$/.test(name)) return; // .woff2 est déjà compressé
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
      // Noms courts : la carte limite la longueur des chemins de fichiers.
      output: {
        entryFileNames: "a/[hash:8].js",
        chunkFileNames: "a/[hash:8].js",
        assetFileNames: "a/[hash:8][extname]",
      },
    },
  },
  server: {
    // « npm run dev » : l'API est demandée à une carte (ou au serveur de démonstration).
    proxy: {
      "/api": process.env.HAVEN_DEVICE || "http://localhost:8080",
      "/ws": { target: (process.env.HAVEN_DEVICE || "http://localhost:8080").replace(/^http/, "ws"), ws: true },
    },
  },
});
