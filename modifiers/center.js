// Centers lines no pin holds.
export default {
  id: "center",
  name: "Center",
  params: {},

  align() {
    return 0.5;
  },

  // For the engine's fast path (fast.js).
  fast() {
    return { align: 0.5 };
  },
};
