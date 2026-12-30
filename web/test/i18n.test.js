// haven-io: translations (src/i18n): every language has every English key, with the same
// {placeholders}.
import { describe, expect, it } from "vitest";
import en from "../src/i18n/en.js";
import { LANGUAGES, initialLanguage, loadLanguage, makeTranslator } from "../src/i18n/index.js";

const placeholders = (text) => (text.match(/\{\w+\}/g) || []).sort((a, b) => a.localeCompare(b)).join();

describe("translations", () => {
  it("offers 7 languages, English first", () => {
    expect(LANGUAGES).toEqual(["en", "fr", "de", "nl", "it", "es", "pt"]);
  });

  it.each(LANGUAGES)("%s has every key with the same placeholders", async (lang) => {
    const texts = await loadLanguage(lang);
    expect(document.documentElement.lang).toBe(lang);
    for (const key of Object.keys(en)) {
      expect(texts[key], key).toBeTypeOf("string");
      expect(placeholders(texts[key]), key).toBe(placeholders(en[key]));
    }
    expect(Object.keys(texts).filter((k) => !(k in en))).toEqual([]);
  });

  it("fills the placeholders and falls back to English, then to the key", () => {
    const t = makeTranslator({ "power.onUsb": "Branchée · batterie {percent} %" });
    expect(t("power.onUsb", { percent: 98 })).toBe("Branchée · batterie 98 %");
    expect(t("power.title")).toBe("Battery");
    expect(t("no.such.key")).toBe("no.such.key");
    expect(t("power.onUsb", {})).toBe("Branchée · batterie {percent} %");
  });

  it("starts with the saved language, else the browser one, else English", () => {
    localStorage.setItem("lang", "pt");
    expect(initialLanguage()).toBe("pt");
    localStorage.setItem("lang", "xx");
    expect(initialLanguage()).toBe("en");
    localStorage.removeItem("lang");
    expect(LANGUAGES).toContain(initialLanguage());
  });
});
