// haven-io : traductions. Le français est inclus d'office (langue de référence) ;
// les autres langues sont chargées seulement quand on les choisit (fichiers séparés).
import { createContext } from "preact";
import { useContext } from "preact/hooks";
import fr from "./fr.js";

export const LANGUAGES = ["fr", "en", "de", "nl", "it"];

const loaders = {
  fr: () => Promise.resolve(fr),
  en: () => import("./en.js").then((m) => m.default),
  de: () => import("./de.js").then((m) => m.default),
  nl: () => import("./nl.js").then((m) => m.default),
  it: () => import("./it.js").then((m) => m.default),
};

export function initialLanguage() {
  let saved = null;
  try { saved = localStorage.getItem("lang"); } catch { /* navigation privée */ }
  const auto = (navigator.language || "fr").slice(0, 2).toLowerCase();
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
    let text = texts[key] ?? fr[key] ?? key;
    if (params) text = text.replace(/\{(\w+)\}/g, (all, name) => (name in params ? params[name] : all));
    return text;
  };
}

export const I18nContext = createContext({ t: makeTranslator(fr), lang: "fr", setLang: () => {} });
export const useI18n = () => useContext(I18nContext);
