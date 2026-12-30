// haven-io: the Wi-Fi setup page (src/setup.jsx): the networks come from the background scan.
import { afterEach, describe, expect, it, vi } from "vitest";
import { cleanup, screen } from "@testing-library/preact";
import { installFakeBoard } from "./fake_board.js";

afterEach(() => { cleanup(); document.body.innerHTML = ""; });

describe("setup page", () => {
  it("lists the networks of the background scan", async () => {
    localStorage.setItem("lang", "en");
    const board = installFakeBoard();
    document.body.innerHTML = '<div id="app"></div>';
    vi.resetModules();
    await import("../src/setup.jsx");
    expect(await screen.findByText("FreeWifi", {}, { timeout: 3000 })).toBeTruthy();
    expect(board.calls["/api/wifi-scan"]).toBe(2);
  });
});
