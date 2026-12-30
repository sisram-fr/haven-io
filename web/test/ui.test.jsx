// haven-io: shared pieces of the interface (src/components/ui.jsx).
import { describe, expect, it } from "vitest";
import { render } from "@testing-library/preact";
import { ShutterGauge, clampPos } from "../src/components/ui.jsx";

describe("ui", () => {
  it("keeps positions between 0 and 100", () => {
    expect(clampPos(-5)).toBe(0);
    expect(clampPos(140)).toBe(100);
    expect(clampPos("35.4")).toBe(35);
    expect(clampPos(undefined)).toBe(0);
  });

  it("draws the shutter gauge", () => {
    const { container } = render(<ShutterGauge pos={35} />);
    expect(container.firstChild).not.toBeNull();
  });
});
