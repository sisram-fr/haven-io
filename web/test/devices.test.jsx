// haven-io: the Devices page (pages/Devices.jsx): blinds and remotes, against a fake board.
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { cleanup, fireEvent, render, screen, waitFor } from "@testing-library/preact";
import { App } from "../src/App.jsx";
import { installFakeBoard, installFakeSocket } from "./fake_board.js";

let board;

beforeEach(() => {
  localStorage.setItem("lang", "en");
  sessionStorage.clear();
  installFakeSocket();
});

afterEach(cleanup);

const REMOTES = [{ id: "fd316f", name: "Living room remote", devices: ["d4e5f6"] }];

const start = async (overrides) => {
  board = installFakeBoard({ "/api/remotes": REMOTES, ...overrides });
  location.hash = "#devices";
  render(<App />);
  await screen.findByLabelText("Edit Volet salon");
};

const commands = () => board.posts.filter((p) => p.path === "/api/command").map((p) => p.body.command);
// A field with a hint: its label text also holds the hint.
const field = (label) => screen.getByLabelText((text) => text.startsWith(label));
const type = (label, value) => fireEvent.input(field(label), { target: { value } });

describe("blinds", () => {
  it("sends an order to a blind", async () => {
    await start();
    fireEvent.click(screen.getByLabelText("Open Volet salon"));
    await waitFor(() => expect(board.posts.find((p) => p.path === "/api/action").body).toEqual({ deviceId: "d4e5f6", action: "open" }));
  });

  it("saves only what changed, in order", async () => {
    await start();
    fireEvent.click(screen.getByLabelText("Edit Volet salon"));
    await screen.findByText("Settings: Volet salon");
    type("Name", "Salon");
    type("Opening time (seconds)", "20");
    type("Closing time (seconds)", "25");
    type("Room", "Séjour");
    fireEvent.click(screen.getByText("Save"));
    await waitFor(() => expect(commands()).toEqual(["edit1W Salon", "time1W 20 25", "room1W Séjour"]));
    await waitFor(() => expect(screen.queryByText("Settings: Volet salon")).toBeNull());
    expect(board.posts.find((p) => p.path === "/api/command").body.deviceId).toBe("d4e5f6");
  });

  it("stops at the first refusal and keeps the window open", async () => {
    await start({ "/api/command": ({ command }) => (command.startsWith("edit1W") ? new Error("refused") : { success: true }) });
    fireEvent.click(screen.getByLabelText("Edit Volet salon"));
    await screen.findByText("Settings: Volet salon");
    type("Name", "Salon");
    type("Room", "Séjour");
    fireEvent.click(screen.getByText("Save"));
    await waitFor(() => expect(commands()).toEqual(["edit1W Salon"]));
    expect(screen.getByText("Settings: Volet salon")).toBeTruthy();
  });

  it("pairs a blind and adds a new one", async () => {
    await start();
    fireEvent.click(screen.getByLabelText("Edit Volet salon"));
    fireEvent.click(await screen.findByText("Pair"));
    await waitFor(() => expect(commands()).toEqual(["add"]));
    fireEvent.click(screen.getByText("Cancel"));
    fireEvent.click(screen.getByLabelText("New device"));
    type("Device name", "Cuisine");
    fireEvent.submit(field("Device name").closest("form"));
    await waitFor(() => expect(commands()).toEqual(["add", "new1W Cuisine"]));
  });
});

describe("remotes", () => {
  it("adds a remote with the last address heard", async () => {
    await start();
    fireEvent.click(screen.getByLabelText("New remote"));
    expect(field("Remote ID").value).toBe("B60D1A");
    type("Name", "Cuisine remote");
    fireEvent.submit(field("Name").closest("form"));
    await waitFor(() => expect(commands()).toEqual(["newRemote B60D1A Cuisine remote"]));
  });

  it("renames, links, unlinks and deletes a remote", async () => {
    await start();
    fireEvent.click(await screen.findByLabelText("Edit Living room remote"));
    await screen.findByText("Remote settings");
    fireEvent.click(screen.getByText("Link"));
    await waitFor(() => expect(commands()).toEqual(["linkRemote fd316f a1b2c3"]));
    fireEvent.click(screen.getByText("Unlink"));
    await waitFor(() => expect(commands()).toContain("unlinkRemote fd316f d4e5f6"));
    fireEvent.click(screen.getByText("Delete"));
    fireEvent.click(screen.getByText("Confirm"));
    await waitFor(() => expect(commands()).toContain("delRemote fd316f"));
  });

  it("saves a new remote name: address first, as the board expects (issue #10)", async () => {
    await start();
    fireEvent.click(await screen.findByLabelText("Edit Living room remote"));
    type("Name", "Salon remote");
    fireEvent.click(screen.getByText("Save"));
    await waitFor(() => expect(board.posts.find((p) => p.path === "/api/command").body)
      .toEqual({ command: "editRemote fd316f Salon remote" }));
  });
});
