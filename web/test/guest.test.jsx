// haven-io: the guest page (src/guest.jsx) against a fake board.
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { cleanup, fireEvent, screen, waitFor } from "@testing-library/preact";
import { installFakeBoard } from "./fake_board.js";

let board;

// guest.jsx draws itself into #app when it is loaded: a fresh copy for each test.
const openGuestPage = async (overrides) => {
  board = installFakeBoard(overrides);
  document.body.innerHTML = '<div id="app"></div>';
  vi.resetModules();
  await import("../src/guest.jsx");
};

beforeEach(() => localStorage.setItem("lang", "en"));
afterEach(() => { cleanup(); document.body.innerHTML = ""; });

describe("guest page", () => {
  it("lists the shared devices, rooms first", async () => {
    await openGuestPage();
    expect(await screen.findByText("Volet salon")).toBeTruthy();
    const headings = [...document.querySelectorAll("h2")].map((h) => h.textContent);
    expect(headings).toEqual(["Salon"]);  // the device without a room comes last, without heading
    expect(screen.getByText("Store")).toBeTruthy();
    expect(screen.getByText("Open")).toBeTruthy();  // the Store, at 100 %
    expect(document.title).toBe("Haven-io — Your shutters");
  });

  it("sends open, stop and close for one device", async () => {
    await openGuestPage();
    await screen.findByText("Volet salon");
    fireEvent.click(screen.getAllByLabelText(/Open/)[0]);
    fireEvent.click(screen.getAllByLabelText(/Stop/)[0]);
    fireEvent.click(screen.getAllByLabelText(/Close/)[0]);
    await waitFor(() => expect(board.posts.map((p) => p.body.action)).toEqual(["open", "stop", "close"]));
    expect(board.posts[0]).toMatchObject({ path: "/api/guest/action", body: { deviceId: "d4e5f6" } });
  });

  it("says so when no device is shared", async () => {
    await openGuestPage({ "/api/guest/devices": [] });
    expect(await screen.findByText("No device is shared on this page yet.")).toBeTruthy();
  });

  it("says so when the page is off or the device is refused", async () => {
    await openGuestPage({ "/api/guest/devices": new Error("Guest page not available") });
    expect(await screen.findByText(/This page is not available/)).toBeTruthy();
    cleanup();
    await openGuestPage({ "/api/guest/action": new Error("Device not available on the guest page") });
    await screen.findByText("Volet salon");
    fireEvent.click(screen.getAllByLabelText(/Open/)[0]);
    expect(await screen.findByText(/This page is not available/)).toBeTruthy();
  });

  it("says so when the board does not answer", async () => {
    board = installFakeBoard();
    globalThis.fetch = vi.fn(async () => { throw new TypeError("network"); });
    document.body.innerHTML = '<div id="app"></div>';
    vi.resetModules();
    await import("../src/guest.jsx");
    expect(await screen.findByText(/The board does not answer/)).toBeTruthy();
  });
});
