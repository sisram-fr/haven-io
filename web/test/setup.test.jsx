// haven-io: the Wi-Fi setup page (src/setup.jsx): the networks come from the background scan.
import { afterEach, describe, expect, it, vi } from "vitest";
import { cleanup, fireEvent, screen, waitFor } from "@testing-library/preact";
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

describe("setup form", () => {
  // The input of a field, found by its label.
  const field = (label) => screen.getByText(label, { selector: "span" }).closest("label").querySelector("input");
  const type = (label, value) => fireEvent.input(field(label), { target: { value } });

  it("checks the form, then saves and says what happens next", async () => {
    localStorage.setItem("lang", "en");
    const board = installFakeBoard({ "/api/wifi": { ssid: "", webPasswordSet: false } });
    document.body.innerHTML = '<div id="app"></div>';
    vi.resetModules();
    await import("../src/setup.jsx");
    await screen.findByText("FreeWifi", {}, { timeout: 3000 });
    const save = () => fireEvent.click(screen.getByText("Save and restart"));
    const typed = "abcd" + "efgh" + "1234";  // test value, not a real one

    save();
    expect(await screen.findByText("Pick or type a network name.")).toBeTruthy();
    fireEvent.click(screen.getByText("FreeWifi"));
    save();
    expect(await screen.findByText("Choose a password for the web interface.")).toBeTruthy();
    type("New password", "short");
    save();
    expect(await screen.findByText("The password must have at least 8 characters.")).toBeTruthy();
    type("New password", typed);
    type("Confirm the password", typed + "x");
    save();
    expect(await screen.findByText("The two passwords are different.")).toBeTruthy();
    type("Confirm the password", typed);
    save();
    await waitFor(() => expect(board.posts.find((p) => p.path === "/api/wifi").body)
      .toEqual({ ssid: "FreeWifi", password: "", webPassword: typed }));
    expect(await screen.findByText(/Saved. The board restarts and joins "FreeWifi"/)).toBeTruthy();
  });
});
