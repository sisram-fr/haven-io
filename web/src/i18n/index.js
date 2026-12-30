// haven-io: translations. English is always bundled (reference and default language);
// the other languages are loaded only when chosen (separate files).
import { createContext } from "preact";
import { useContext } from "preact/hooks";
import en from "./en.js";

export const LANGUAGES = ["en", "fr", "de", "nl", "it", "es", "pt"];

const loaders = {
  en: () => Promise.resolve(en),
  fr: () => import("./fr.js").then((m) => m.default),
  de: () => import("./de.js").then((m) => m.default),
  nl: () => import("./nl.js").then((m) => m.default),
  it: () => import("./it.js").then((m) => m.default),
  es: () => import("./es.js").then((m) => m.default),
  pt: () => import("./pt.js").then((m) => m.default),
};

export function initialLanguage() {
  let saved = null;
  try { saved = localStorage.getItem("lang"); } catch { /* private browsing */ }
  const auto = (navigator.language || "en").slice(0, 2).toLowerCase();
  const lang = saved || auto;
  return LANGUAGES.includes(lang) ? lang : "en";
}

export async function loadLanguage(lang) {
  const texts = await (loaders[lang] || loaders.en)();
  try { localStorage.setItem("lang", lang); } catch { /* ignore */ }
  document.documentElement.lang = lang;
  return texts;
}

export function makeTranslator(texts) {
  return (key, params) => {
    let text = texts[key] ?? en[key] ?? key;
    if (params) text = text.replace(/\{(\w+)\}/g, (all, name) => (name in params ? params[name] : all));
    return text;
  };
}

export const I18nContext = createContext({ t: makeTranslator(en), lang: "en", setLang: () => {} });
export const useI18n = () => useContext(I18nContext);
