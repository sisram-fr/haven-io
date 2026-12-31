// haven-io: the Log page (pages/Log.jsx): messages, filters, last address and console.
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { cleanup, fireEvent, render, screen, waitFor } from "@testing-library/preact";
import { App } from "../src/App.jsx";
import { FakeSocket, installFakeBoard, installFakeSocket } from "./fake_board.js";

let board;

beforeEach(() => {
  localStorage.setItem("lang", "en");
  sessionStorage.clear();
  installFakeSocket();
});

afterEach(cleanup);

const start = async (overrides) => {
  board = installFakeBoard(overrides);
  location.hash = "#log";
  render(<App />);
  await screen.findByText("Console");
};

const typeCommand = (text) => fireEvent.input(screen.getByPlaceholderText("e.g. ls"), { target: { value: text } });
const send = () => fireEvent.click(screen.getByText("Send"));

describe("log page", () => {
  it("sends a console command for the chosen device", async () => {
    await start({ "/api/command": { success: true, message: "Command executed" } });
    await screen.findByRole("option", { name: "Volet salon" });  // the list of blinds is loaded
    fireEvent.change(screen.getByLabelText("Device"), { target: { value: "d4e5f6" } });
    fireEvent.click(screen.getByRole("button", { name: "open" }));  // suggestion
    send();
    await waitFor(() => expect(board.posts.find((p) => p.path === "/api/command").body)
      .toEqual({ command: "open", deviceId: "d4e5f6" }));
    expect(await screen.findByText("OK: Command executed")).toBeTruthy();
  });

  it("shows a refused or failed command as an error, and the errors alone", async () => {
    await start({ "/api/command": [] });
    send();
    expect(await screen.findByText("Type a command.")).toBeTruthy();
    board = installFakeBoard({ "/api/command": { success: false, message: "Unknown command" } });
    typeCommand("dance");
    send();
    expect(await screen.findByText("Failed: Unknown command")).toBeTruthy();
    installFakeBoard({ "/api/command": new Error("Busy") });
    send();
    expect(await screen.findByText("Error: Busy")).toBeTruthy();

    fireEvent.click(screen.getByText("Errors"));
    expect(screen.queryByText("Interface ready")).toBeNull();
    expect(screen.getByText("Failed: Unknown command")).toBeTruthy();
    fireEvent.click(screen.getByLabelText("Clear the view"));
    expect(screen.getByText("Nothing yet. Radio frames and actions show up here.")).toBeTruthy();
  });

  // The board no longer sends its log through the WebSocket when it opens (memory): the page asks for it.
  it("reads the board's latest log lines once the WebSocket is open", async () => {
    await start({ "/api/logs": [
      { message: "Connected to MQTT", level: "info", time: 1798714800 },
      { message: "Radio: send failed", level: "error" },
    ] });
    await waitFor(() => expect(FakeSocket.all.length).toBe(1));
    expect(board.calls["/api/logs"]).toBeUndefined();
    const socket = FakeSocket.last();
    socket.open();
    socket.receive({ type: "init", devices: [] });
    expect(await screen.findByText("Connected to MQTT")).toBeTruthy();
    expect(screen.getByText("Radio: send failed")).toBeTruthy();
    expect(board.calls["/api/logs"]).toBe(1);
  });

  it("copies the last address heard", async () => {
    const writeText = vi.fn(async () => {});
    Object.defineProperty(navigator, "clipboard", { value: { writeText }, configurable: true });
    await start();
    expect(await screen.findByText("B60D1A")).toBeTruthy();
    fireEvent.click(screen.getByLabelText("Copy"));
    await waitFor(() => expect(writeText).toHaveBeenCalledWith("B60D1A"));
  });
});
