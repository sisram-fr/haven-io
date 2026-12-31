// haven-io: new-version check (src/version.js): same comparison as the board, GitHub asked by
// the page on the boards without OTA.
import { afterEach, describe, expect, it, vi } from "vitest";
import { fetchLatestRelease, isDevVersion, isNewerVersion, latestFromBoardOrGitHub } from "../src/version.js";

const answer = (status, body) => ({ ok: status >= 200 && status < 300, status, json: async () => body });

describe("versions", () => {
  it("compares like the board", () => {
    expect(isDevVersion("0.2.0-dev")).toBe(true);
    expect(isDevVersion("0.2.0")).toBe(false);
    expect(isNewerVersion("0.2.0", "0.1.1")).toBe(true);
    expect(isNewerVersion("v0.10.0", "0.9.9")).toBe(true);
    expect(isNewerVersion("0.1.1", "0.2.0-dev")).toBe(false);
    expect(isNewerVersion("0.2.0", "0.2.0-dev")).toBe(true);
    expect(isNewerVersion("0.2.0", "0.2.0")).toBe(false);
    expect(isNewerVersion("1", "0.9")).toBe(true);
    expect(isNewerVersion("", "")).toBe(false);
  });
});

describe("GitHub release", () => {
  afterEach(() => vi.restoreAllMocks());

  it("reads the latest release", async () => {
    globalThis.fetch = vi.fn(async () => answer(200, { tag_name: "v0.3.0", html_url: "https://github.com/o/r/releases/tag/v0.3.0" }));
    expect(await fetchLatestRelease("o/r")).toEqual({ version: "0.3.0", url: "https://github.com/o/r/releases/tag/v0.3.0" });
    expect(fetch.mock.calls[0][0]).toBe("https://api.github.com/repos/o/r/releases/latest");
  });

  it("keeps only a GitHub link, and says when nothing is published", async () => {
    globalThis.fetch = vi.fn(async () => answer(200, { tag_name: "0.3.0", html_url: "javascript:alert(1)" }));
    expect((await fetchLatestRelease("o/r")).url).toBe("https://github.com/o/r/releases");
    globalThis.fetch = vi.fn(async () => answer(404, {}));
    expect(await fetchLatestRelease("o/r")).toBeNull();
  });

  it("refuses a strange repository name or answer", async () => {
    globalThis.fetch = vi.fn(async () => answer(200, {}));
    await expect(fetchLatestRelease("../../x")).rejects.toThrow();
    await expect(fetchLatestRelease(undefined)).rejects.toThrow();
    expect(fetch).not.toHaveBeenCalled();
    await expect(fetchLatestRelease("o/r")).rejects.toThrow("no tag");
    globalThis.fetch = vi.fn(async () => answer(500, {}));
    await expect(fetchLatestRelease("o/r")).rejects.toThrow("GitHub 500");
  });
});

describe("what the Update card shows", () => {
  it("asks GitHub from the page", async () => {
    const fetcher = vi.fn(async () => ({ version: "0.3.0", url: "https://github.com/o/r/releases/tag/v0.3.0" }));
    expect(await latestFromBoardOrGitHub({ versionCheckBy: "browser", releaseRepo: "o/r" }, fetcher))
      .toEqual({ state: "ok", latest: "0.3.0", url: "https://github.com/o/r/releases/tag/v0.3.0" });
    expect(fetcher).toHaveBeenCalledWith("o/r");
    expect(await latestFromBoardOrGitHub({ versionCheckBy: "browser", releaseRepo: "o/r" }, async () => null)).toEqual({ state: "none" });
    expect(await latestFromBoardOrGitHub({ versionCheckBy: "browser", releaseRepo: "o/r" }, async () => { throw new Error("offline"); }))
      .toEqual({ state: "failed" });
  });

  it("Heltec: GitHub first, the board's own check when the browser is offline", async () => {
    const board = { versionCheckBy: "board", releaseRepo: "o/r", version_check_ok: true, latest_version: "0.2.0", release_url: "u" };
    expect(await latestFromBoardOrGitHub(board, async () => ({ version: "0.3.0", url: "g" })))
      .toEqual({ state: "ok", latest: "0.3.0", url: "g" });
    expect(await latestFromBoardOrGitHub(board, async () => { throw new Error("offline"); }))
      .toEqual({ state: "ok", latest: "0.2.0", url: "u" });
    expect(await latestFromBoardOrGitHub({ ...board, version_check_ok: false }, async () => { throw new Error("offline"); }))
      .toEqual({ state: "failed" });
  });

  it("an older board without releaseRepo: only its own check", async () => {
    const fetcher = vi.fn();
    expect(await latestFromBoardOrGitHub({ version_check_ok: true, latest_version: "0.2.0", release_url: "u" }, fetcher))
      .toEqual({ state: "ok", latest: "0.2.0", url: "u" });
    expect(await latestFromBoardOrGitHub({ version_check_completed: true }, fetcher)).toEqual({ state: "failed" });
    expect(await latestFromBoardOrGitHub({}, fetcher)).toEqual({ state: "checking" });
    expect(fetcher).not.toHaveBeenCalled();
  });
});
