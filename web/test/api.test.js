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
