// Sets the paragraph's direction: right to left for Arabic or Hebrew, left
// to right, or as its first letter (Auto). InDesign's own Paragraph
// Direction is only in its Middle East editions; this does the same in any.
// The paragraph's lines then reach every hook mirrored (see Right-to-left
// text in README.md), and text in the other direction is turned around in
// place, as the Unicode Bidirectional Algorithm says.
export default {
  id: "paragraph-direction",
  name: "Paragraph direction",
  params: {
    direction: {
      type: "select", default: "rtl",
      options: [
        { value: "rtl", label: "Right to left" },
        { value: "ltr", label: "Left to right" },
        { value: "auto", label: "Auto (first letter)" },
      ],
      label: "Direction",
    },
  },

  direction(ctx, params) {
    return params.direction;
  },
};
