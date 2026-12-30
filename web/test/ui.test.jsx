// haven-io: shared pieces of the interface (src/components/ui.jsx).
import { describe, expect, it } from "vitest";
import { render } from "@testing-library/preact";
import { ShutterGauge, clampPos, positionLabel } from "../src/components/ui.jsx";
import { makeTranslator } from "../src/i18n/index.js";

describe("ui", () => {
  it("keeps positions between 0 and 100", () => {
    expect(clampPos(-5)).toBe(0);
    expect(clampPos(140)).toBe(100);
    expect(clampPos("35.4")).toBe(35);
    expect(clampPos(undefined)).toBe(0);
  });

  it("says closed and open in words, the rest in percent open", () => {
    const t = makeTranslator({});
    expect(positionLabel(t, 0)).toBe("Closed");
    expect(positionLabel(t, 100)).toBe("Open");
    expect(positionLabel(t, 45)).toBe("45 % open");
  });

  it("draws the shutter gauge", () => {
    const { container } = render(<ShutterGauge pos={35} />);
    expect(container.firstChild).not.toBeNull();
  });
});
