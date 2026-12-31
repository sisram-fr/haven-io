// haven-io: the main interface (App.jsx, store.jsx, pages/Settings.jsx) against a fake board.
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { cleanup, fireEvent, render, screen, waitFor, within } from "@testing-library/preact";
import { App } from "../src/App.jsx";
import { FakeSocket, installFakeBoard, installFakeSocket } from "./fake_board.js";

let board;

beforeEach(() => {
  localStorage.setItem("lang", "en");
  sessionStorage.clear();
  location.hash = "";
  installFakeSocket();
});

afterEach(() => {
  cleanup();
  vi.useRealTimers();
});

const start = async (overrides, hash = "#devices") => {
  board = installFakeBoard(overrides);
  location.hash = hash;
  render(<App />);
  await waitFor(() => expect(board.calls["/api/info"]).toBe(1));
};

const openTab = async (name) => {
  fireEvent.click(await screen.findByRole("tab", { name }));
};

describe("frame", () => {
  it("shows the Ko-fi link in the header and the footer line", async () => {
    await start();
    expect(screen.getByTitle("Support Haven-io on Ko-fi").getAttribute("href")).toContain("ko-fi.com");
    expect(screen.getByText("A solution developed by")).toBeTruthy();
    expect(await screen.findByText(/firmware 0\.2\.0/)).toBeTruthy();
  });

  it("shows Offline, then Live once the board's live link is open", async () => {
    await start();
    expect(screen.getByRole("status").textContent).toContain("Offline");
    FakeSocket.last().open();
    await waitFor(() => expect(screen.getByRole("status").textContent).toContain("Live"));
  });

  it("follows live positions sent by the board", async () => {
    await start();
    await screen.findByText("35 % open");
    expect(screen.getByText("Closed")).toBeTruthy();  // Velux chambre, at 0 %
    FakeSocket.last().open();
    FakeSocket.last().receive({ type: "position", id: "d4e5f6", position: 80 });
    expect(await screen.findByText("80 % open")).toBeTruthy();
  });

  it("reminds to set a password, except on Settings > System", async () => {
    await start(undefined, "#settings");
    expect(await screen.findByText(/No password protects this interface/)).toBeTruthy();
    fireEvent.click(screen.getByText("Set a password"));
    await waitFor(() => expect(screen.queryByText(/No password protects this interface/)).toBeNull());
    expect(sessionStorage.getItem("tab")).toBe("system");
  });
});

describe("live link", () => {
  it("reconnects after 1, 2, 5 then 10 seconds, and again from 1 s once connected", async () => {
    await start();
    vi.useFakeTimers();
    const waits = [];
    for (let i = 0; i < 5; i++) {
      const before = FakeSocket.all.length;
      FakeSocket.last().close();
      let waited = 0;
      while (FakeSocket.all.length === before) { await vi.advanceTimersByTimeAsync(500); waited += 500; }
      waits.push(waited);
    }
    expect(waits).toEqual([1000, 2000, 5000, 10000, 10000]);
    FakeSocket.last().open();
    const before = FakeSocket.all.length;
    FakeSocket.last().close();
    await vi.advanceTimersByTimeAsync(1000);
    expect(FakeSocket.all).toHaveLength(before + 1);
  });

  it("tries again at once when the tab comes back", async () => {
    await start();
    vi.useFakeTimers();
    FakeSocket.last().close();
    const before = FakeSocket.all.length;
    document.dispatchEvent(new Event("visibilitychange"));
    expect(FakeSocket.all).toHaveLength(before + 1);
  });
});

describe("settings", () => {
  it("Integration: battery state and power saving switch", async () => {
    await start(undefined, "#settings");
    expect(await screen.findByText("On battery: 76 % (3.92 V) · saving power")).toBeTruthy();
    fireEvent.click(screen.getByLabelText("Save the battery when the board is unplugged"));
    await waitFor(() => expect(board.posts.find((p) => p.path === "/api/power").body).toEqual({ enabled: false }));
  });

  it("Integration: plugged in, no battery, low battery, or no battery measurement", async () => {
    const power = { available: true, enabled: true, active: false, batteryPresent: true, onBattery: false, percent: 98, millivolts: 4180, low: false };
    await start({ "/api/power": power }, "#settings");
    expect(await screen.findByText("Plugged in · battery 98 %")).toBeTruthy();
    cleanup();
    await start({ "/api/power": { ...power, batteryPresent: false } }, "#settings");
    expect(await screen.findByText("No battery connected")).toBeTruthy();
    cleanup();
    await start({ "/api/power": { ...power, onBattery: true, low: true } }, "#settings");
    expect(await screen.findByText("Low battery: plug the board in.")).toBeTruthy();
    cleanup();
    await start({ "/api/power": { available: false } }, "#settings");
    await screen.findByText("MQTT (Home Assistant)");
    expect(screen.queryByText("Battery")).toBeNull();
  });

  it("Integration: screen page control (previous, next, hold, loop)", async () => {
    await start(undefined, "#settings");
    expect(await screen.findByText("Page 2/5 · Status")).toBeTruthy();
    expect(screen.getByLabelText("Loop the pages again").disabled).toBe(true);  // already looping
    fireEvent.click(screen.getByLabelText("Next page"));
    expect(await screen.findByText("Page 3/5 · Board")).toBeTruthy();
    fireEvent.click(screen.getByLabelText("Hold on this page"));
    expect(await screen.findByText("Page 3/5 · Board · held")).toBeTruthy();
    expect(screen.getByLabelText("Hold on this page").disabled).toBe(true);
    fireEvent.click(screen.getByLabelText("Previous page"));
    expect(await screen.findByText("Page 1/5 · Blinds")).toBeTruthy();
    fireEvent.click(screen.getByLabelText("Loop the pages again"));
    await waitFor(() => expect(board.posts.filter((p) => p.path === "/api/display/page").map((p) => p.body.action))
      .toEqual(["next", "hold", "previous", "loop"]));
  });

  it("Integration: screen switch saved at once", async () => {
    await start(undefined, "#settings");
    fireEvent.click(await screen.findByLabelText("Turn on the board's screen"));
    await waitFor(() => expect(board.posts.find((p) => p.path === "/api/display").body).toEqual({ enabled: false }));
  });

  it("Integration: syslog saved with a number port, then a test message", async () => {
    await start(undefined, "#settings");
    await screen.findByText("Remote log (syslog)");
    fireEvent.input(screen.getAllByLabelText("Server").at(-1), { target: { value: "192.168.1.20" } });
    fireEvent.input(screen.getAllByLabelText("Port").at(-1), { target: { value: "1514" } });
    fireEvent.click(screen.getAllByText("Save").at(-1));
    await waitFor(() => expect(board.posts.find((p) => p.path === "/api/syslog").body)
      .toEqual({ enabled: false, server: "192.168.1.20", port: 1514, tag: "haven-io" }));
    fireEvent.click(screen.getByText("Send a test"));
    expect(await screen.findByText("Test message sent: check your syslog server.")).toBeTruthy();
  });

  it("Network: signal bars in 4 steps", async () => {
    const networks = [-50, -60, -70, -90].map((rssi, i) => ({ ssid: "Net" + i, rssi, secure: true }));
    await start({ "/api/wifi-scan": [{ scanning: false, networks }] }, "#settings");
    await openTab("Network");
    fireEvent.click(await screen.findByLabelText("Search networks"));
    const dialog = await screen.findByRole("dialog");
    await within(dialog).findByText("Net3", {}, { timeout: 3000 });
    const lit = (rssi) => within(dialog).getByLabelText(rssi + " dBm").querySelectorAll(".bg-brand").length;
    expect([-50, -60, -70, -90].map(lit)).toEqual([4, 3, 2, 1]);
  });

  it("Network: scan refused, the error is shown", async () => {
    await start({ "/api/wifi-scan": [new Error("Scan refused")] }, "#settings");
    await openTab("Network");
    fireEvent.click(await screen.findByLabelText("Search networks"));
    const dialog = await screen.findByRole("dialog");
    expect(await within(dialog).findByText(/Scan refused/, {}, { timeout: 3000 })).toBeTruthy();
  });

  it("System: memory line, firmware field hidden without Wi-Fi update", async () => {
    await start(undefined, "#settings");
    await openTab("System");
    expect(await screen.findByText("183 KB (lowest 148 KB) · largest block 108 KB")).toBeTruthy();
    expect(screen.getByText(/cannot receive firmware over Wi-Fi/)).toBeTruthy();
    expect(screen.queryByText("Firmware (.bin)")).toBeNull();
    expect(screen.getByText("Web interface / filesystem (.bin)")).toBeTruthy();
  });

  it("System: a board without OTA lets the page ask GitHub for the latest version", async () => {
    await start({ "/api/info": { version: "0.2.0", otaAvailable: false, versionCheckBy: "browser", releaseRepo: "o/r" },
      "/repos/o/r/releases/latest": { tag_name: "v0.3.0", html_url: "https://github.com/o/r/releases/tag/v0.3.0" } }, "#settings");
    await openTab("System");
    expect(await screen.findByText(/Version 0\.3\.0 is available/)).toBeTruthy();
    expect(screen.getByText("What's new").closest("a").getAttribute("href")).toBe("https://github.com/o/r/releases/tag/v0.3.0");
    expect(fetch.mock.calls.some(([url]) => url === "https://api.github.com/repos/o/r/releases/latest")).toBe(true);
  });

  it("System: the Heltec board also asks GitHub from the page", async () => {
    await start({ "/api/info": { version: "0.2.0", otaAvailable: true, versionCheckBy: "board", releaseRepo: "o/r",
      version_check_ok: true, latest_version: "0.2.0", release_url: "https://github.com/o/r/releases/tag/v0.2.0" },
      "/repos/o/r/releases/latest": { tag_name: "v0.2.0", html_url: "https://github.com/o/r/releases/tag/v0.2.0" } }, "#settings");
    await openTab("System");
    expect(await screen.findByText(/Up to date \(latest version: 0\.2\.0\)/)).toBeTruthy();
    expect(fetch.mock.calls.some(([url]) => url === "https://api.github.com/repos/o/r/releases/latest")).toBe(true);
  });

  it("System: firmware field shown when the board has Wi-Fi update", async () => {
    await start({ "/api/info": { version: "0.2.0", otaAvailable: true, webPasswordSet: true } }, "#settings");
    await openTab("System");
    expect(await screen.findByText("Firmware (.bin)")).toBeTruthy();
  });

  it("Network: Wi-Fi scan in the background, then the list", async () => {
    await start(undefined, "#settings");
    await openTab("Network");
    fireEvent.click(await screen.findByLabelText("Search networks"));
    const dialog = await screen.findByRole("dialog");
    expect(await within(dialog).findByText("FreeWifi", {}, { timeout: 3000 })).toBeTruthy();
    fireEvent.click(within(dialog).getByText("FreeWifi"));
    await waitFor(() => expect(screen.queryByRole("dialog")).toBeNull());
    expect(screen.getByDisplayValue("FreeWifi")).toBeTruthy();
  });

  it("System: a password already set is changed with the current one", async () => {
    await start({ "/api/info": { version: "0.2.0", webPasswordSet: true },
      "/api/security": { user: "admin", passwordSet: true } }, "#settings");
    await openTab("System");
    const current = await screen.findByLabelText(/^Current password/);
    expect(screen.getByText("Remove the password").closest("button").disabled).toBe(true);
    fireEvent.input(current, { target: { value: "oldpass12" } });
    fireEvent.input(screen.getByLabelText(/^New password/), { target: { value: "newpass34" } });
    fireEvent.input(screen.getByLabelText(/^Confirm the password/), { target: { value: "newpass34" } });
    fireEvent.click(screen.getAllByText("Save").at(-1));
    await waitFor(() => expect(board.posts.find((p) => p.path === "/api/security").body)
      .toEqual({ currentPassword: "oldpass12", password: "newpass34" }));
  });

  it("Guests: choose the devices and save", async () => {
    await start(undefined, "#settings");
    await openTab("Guests");
    expect(await screen.findByText(/a guest on your Wi-Fi could also open the full interface/)).toBeTruthy();
    expect(screen.getByDisplayValue(/\/guest\.html$/)).toBeTruthy();
    fireEvent.click(screen.getByLabelText("Velux chambre · Chambre"));
    fireEvent.click(screen.getByLabelText("Volet salon · Salon"));
    fireEvent.click(screen.getByText("Save"));
    await waitFor(() => expect(board.posts.find((p) => p.path === "/api/guest").body)
      .toEqual({ enabled: true, devices: ["a1b2c3"] }));
    fireEvent.click(screen.getByLabelText("Guest page on"));
    expect(screen.getByLabelText("Velux chambre · Chambre").disabled).toBe(true);
  });

  it("Guests: no paired device yet", async () => {
    await start({ "/api/devices": [] }, "#settings");
    await openTab("Guests");
    expect(await screen.findByText("No paired device yet.")).toBeTruthy();
  });
});
