import { moveLetters } from "./wave.js";

// Letters around a circle, as Godot's RichTextLabel [tornado] sets them,
// still: each letter moved by the radius, at an angle that turns with
// where it is across the column (a full turn every wavelength from the
// frame's left edge), so neighbors are at different places round it. The
// phase is where the turn starts, as Godot's time moves it. Each word may
// move as one. Only where it's drawn: the line is set as it was.
export default {
  id: "tornado",
  name: "Tornado",
  ranged: true,
  params: {
    radius: { type: "number", default: 2, min: 0, max: 48, step: 0.1, unit: "length", label: "Radius" },
    wavelength: { type: "number", default: 30, min: 2, max: 1000, step: 0.1, unit: "length", label: "A turn every" },
    phase: { type: "number", default: 0, min: -360, max: 360, step: 1, label: "Phase (°)" },
    move: {
      type: "select", default: "letter", label: "Move",
      options: [{ value: "letter", label: "Each letter" }, { value: "word", label: "Each word, as one" }],
    },
  },

  decorate(line, ctx, params) {
    if (!(params.radius !== 0 && params.wavelength > 0)) return [];
    const k = (2 * Math.PI) / params.wavelength;
    const phase = (params.phase * Math.PI) / 180;
    moveLetters(line, ctx, params, (x) => ({
      offsetX: params.radius * Math.sin(phase + k * x),
      offsetY: params.radius * Math.cos(phase + k * x),
    }));
    return [];
  },
};
