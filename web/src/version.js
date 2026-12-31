// haven-io: new-version check. Versions are compared like the board does
// (firmware/src/core/firmware_version.h). The page asks GitHub itself on every board
// (releaseRepo in /api/info). The Heltec board also checks on its own, for Home Assistant: its
// result is used when the browser cannot reach GitHub. The LilyGo boards (versionCheckBy
// "browser") have too little memory for an HTTPS request and never check themselves.

export const isDevVersion = (version) => /-dev$/.test(version || "");

// "v1.2.3-rc.1" -> [1, 2, 3]: a leading "v" and a suffix are allowed, a missing number is 0.
function versionNumbers(version) {
  const match = /^[vV]?(\d*)\.?(\d*)\.?(\d*)/.exec(version || "");
  return [1, 2, 3].map((i) => Number(match[i]) || 0);
}

// True when `latest` is newer than `current`. A dev build is older than the release with the
// same number (0.1.0-dev < 0.1.0), and newer than the releases before it.
export function isNewerVersion(latest, current) {
  const a = versionNumbers(latest);
  const b = versionNumbers(current);
  for (let i = 0; i < 3; i++) {
    if (a[i] !== b[i]) return a[i] > b[i];
  }
  return isDevVersion(current) && !isDevVersion(latest);
}

const REPO = /^[\w.-]+\/[\w.-]+$/;
const RELEASE_PAGE = /^https:\/\/github\.com\//;

// Latest published release of `repo` ("owner/name"): { version, url }, or null when none is
// published yet. Throws when GitHub cannot be reached.
export async function fetchLatestRelease(repo, timeoutMs = 10000) {
  if (!REPO.test(repo || "")) throw new Error("bad repository");
  const response = await fetch(`https://api.github.com/repos/${repo}/releases/latest`, {
    headers: { Accept: "application/vnd.github+json" },
    signal: AbortSignal.timeout(timeoutMs),
  });
  if (response.status === 404) return null;
  if (!response.ok) throw new Error("GitHub " + response.status);
  const release = await response.json();
  const tag = typeof release.tag_name === "string" ? release.tag_name : "";
  if (!tag) throw new Error("no tag");
  const url = typeof release.html_url === "string" && RELEASE_PAGE.test(release.html_url)
    ? release.html_url : `https://github.com/${repo}/releases`;
  return { version: tag.replace(/^[vV]/, ""), url };
}

// What the Update card shows: GitHub asked by the page, else the board's own check.
// { state: "checking" | "failed" | "none" | "ok", latest, url }.
export async function latestFromBoardOrGitHub(info, fetcher = fetchLatestRelease) {
  if (info.releaseRepo) {
    try {
      const release = await fetcher(info.releaseRepo);
      return release ? { state: "ok", latest: release.version, url: release.url } : { state: "none" };
    } catch {
      // No Internet for the browser: the board's result, if it has one.
    }
  }
  if (info.versionCheckBy !== "browser" && info.version_check_ok && info.latest_version) {
    return { state: "ok", latest: info.latest_version, url: info.release_url };
  }
  return { state: info.versionCheckBy === "browser" || info.version_check_completed || info.releaseRepo ? "failed" : "checking" };
}
