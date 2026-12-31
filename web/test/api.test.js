// haven-io: board API access (src/api.js).
import { afterEach, describe, expect, it, vi } from "vitest";
import { api } from "../src/api.js";
import { installFakeBoard } from "./fake_board.js";

afterEach(() => vi.useRealTimers());

describe("api", () => {
  it("adds the X-Haven-Request header and sends JSON", async () => {
    const board = installFakeBoard();
    await api.post("/api/power", { enabled: false });
    expect(board.posts[0].path).toBe("/api/power");
    expect(board.posts[0].body).toEqual({ enabled: false });
    expect(board.posts[0].headers["X-Haven-Request"]).toBe("1");
  });

  it("gives the board's message when it refuses", async () => {
    installFakeBoard({ "/api/guest/action": new Error("Device not available on the guest page") });
    await expect(api.post("/api/guest/action", {})).rejects.toThrow("Device not available on the guest page");
  });

  it("says 'unreachable' when the board does not answer", async () => {
    globalThis.fetch = vi.fn(async () => { throw new TypeError("network"); });
    await expect(api.get("/api/info")).rejects.toThrow("unreachable");
  });

  it("scans the Wi-Fi in the background until the list is ready", async () => {
    vi.useFakeTimers();
    const board = installFakeBoard();
    const result = api.scanWifi();
    await vi.advanceTimersByTimeAsync(1000);
    expect((await result).networks).toHaveLength(2);
    expect(board.calls["/api/wifi-scan"]).toBe(2);
  });

  it("gives up the Wi-Fi scan after about 20 seconds", async () => {
    vi.useFakeTimers();
    installFakeBoard({ "/api/wifi-scan": [{ scanning: true }] });
    const result = api.scanWifi();
    await vi.advanceTimersByTimeAsync(21000);
    expect(await result).toEqual({ networks: [] });
  });
});

describe("api files", () => {
  it("sends a file as a form", async () => {
    const board = installFakeBoard();
    await api.upload("/api/filesystem", new Blob(["data"]));
    expect(board.posts[0].path).toBe("/api/filesystem");
    expect(board.posts[0].headers["X-Haven-Request"]).toBe("1");
  });

  it("downloads a backup under its name", async () => {
    globalThis.fetch = vi.fn(async () => ({ ok: true, blob: async () => new Blob(["{}"]) }));
    URL.createObjectURL = vi.fn(() => "blob:backup");
    URL.revokeObjectURL = vi.fn();
    const click = vi.spyOn(HTMLAnchorElement.prototype, "click").mockImplementation(function () {
      expect(this.download).toBe("1W.json");
      expect(this.href).toBe("blob:backup");
    });
    await api.download("/api/files/1W.json", "1W.json");
    expect(click).toHaveBeenCalledOnce();
    expect(URL.revokeObjectURL).toHaveBeenCalledWith("blob:backup");
    expect(fetch.mock.calls[0][1].headers["X-Haven-Request"]).toBe("1");
    click.mockRestore();
  });

  it("says why a download failed", async () => {
    globalThis.fetch = vi.fn(async () => ({ ok: false, status: 404 }));
    await expect(api.download("/api/files/x", "x")).rejects.toThrow("HTTP 404");
  });

  it("gives the HTTP status when the board's answer is not JSON", async () => {
    globalThis.fetch = vi.fn(async () => ({ ok: false, status: 500, json: async () => { throw new SyntaxError("html"); } }));
    await expect(api.get("/api/info")).rejects.toThrow("HTTP 500");
  });
});
