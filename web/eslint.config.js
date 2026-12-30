// Modified by sqidram (2026): web interface code check (npm run lint).
import js from "@eslint/js";
import globals from "globals";
import react from "eslint-plugin-react";
import reactHooks from "eslint-plugin-react-hooks";

export default [
  { ignores: ["node_modules/**", "dist/**"] },
  js.configs.recommended,
  {
    files: ["src/**/*.{js,jsx}", "test/**/*.{js,jsx}"],  // tests: jsdom gives them the browser globals
    languageOptions: {
      ecmaVersion: "latest",
      sourceType: "module",
      globals: globals.browser,
      parserOptions: { ecmaFeatures: { jsx: true } },
    },
    plugins: { react, "react-hooks": reactHooks },
    // Preact: JSX without importing React
    settings: { react: { pragma: "h", version: "18.0" } },
    rules: {
      "react/jsx-uses-vars": "error",
      "react/jsx-key": "error",
      "react/jsx-no-undef": "error",
      "react/no-unknown-property": "off", // Preact accepte class, for…
      "react-hooks/rules-of-hooks": "error",
      "react-hooks/exhaustive-deps": "warn",
      "no-unused-vars": ["error", { argsIgnorePattern: "^_", caughtErrors: "none" }],
    },
  },
  {
    files: ["mock/**/*.mjs", "vite.config.js", "vitest.config.js", "eslint.config.js"],
    languageOptions: { globals: globals.node },
  },
];
