// Arabic joining, and where Arabic text may be lengthened by kashida.
// Pure, like scripts.js; the table is data from Unicode.
//
// Joining types and groups from Unicode's ArabicShaping.txt (Unicode 18.0),
// for the Arabic, Arabic Supplement, Arabic Extended-B and Extended-A
// blocks: each range's joining type (D dual, R right, L left, C join
// causing, U non-joining, T transparent) and joining group, the letter's
// basic shape. Characters not listed are transparent if they're marks or
// format characters, else non-joining, as Unicode says.
const TABLE = (
  "0600-0605 U, 0608 U, 060B U, 0620 D KASHMIRI_YEH, 0621 U, 0622-0623 R ALEF, 0624 R WAW, 0625 R ALEF," +
  "0626 D YEH, 0627 R ALEF, 0628 D BEH, 0629 R TEH_MARBUTA, 062A-062B D BEH, 062C-062E D HAH, 062F-0630 R DAL," +
  "0631-0632 R REH, 0633-0634 D SEEN, 0635-0636 D SAD, 0637-0638 D TAH, 0639-063A D AIN, 063B-063C D GAF," +
  "063D-063F D FARSI_YEH, 0640 C, 0641 D FEH, 0642 D QAF, 0643 D KAF, 0644 D LAM, 0645 D MEEM, 0646 D NOON," +
  "0647 D HEH, 0648 R WAW, 0649-064A D YEH, 066E D BEH, 066F D QAF, 0671-0673 R ALEF, 0674 U, 0675 R ALEF," +
  "0676-0677 R WAW, 0678 D YEH, 0679-0680 D BEH, 0681-0687 D HAH, 0688-0690 R DAL, 0691-0699 R REH," +
  "069A-069C D SEEN, 069D-069E D SAD, 069F D TAH, 06A0 D AIN, 06A1-06A6 D FEH, 06A7-06A8 D QAF, 06A9 D GAF," +
  "06AA D SWASH_KAF, 06AB D GAF, 06AC-06AE D KAF, 06AF-06B4 D GAF, 06B5-06B8 D LAM, 06B9-06BC D NOON, 06BD D NYA," +
  "06BE D KNOTTED_HEH, 06BF D HAH, 06C0 R TEH_MARBUTA, 06C1-06C2 D HEH_GOAL, 06C3 R TEH_MARBUTA_GOAL," +
  "06C4-06CB R WAW, 06CC D FARSI_YEH, 06CD R YEH_WITH_TAIL, 06CE D FARSI_YEH, 06CF R WAW, 06D0-06D1 D YEH," +
  "06D2-06D3 R YEH_BARREE, 06D5 R TEH_MARBUTA, 06DD U, 06EE R DAL, 06EF R REH, 06FA D SEEN, 06FB D SAD," +
  "06FC D AIN, 06FF D KNOTTED_HEH, 0750-0756 D BEH, 0757-0758 D HAH, 0759-075A R DAL, 075B R REH, 075C D SEEN," +
  "075D-075F D AIN, 0760-0761 D FEH, 0762-0764 D GAF, 0765-0766 D MEEM, 0767-0769 D NOON, 076A D LAM," +
  "076B-076C R REH, 076D D SEEN, 076E-076F D HAH, 0770 D SEEN, 0771 R REH, 0772 D HAH, 0773-0774 R ALEF," +
  "0775-0776 D FARSI_YEH, 0777 D YEH, 0778-0779 R WAW, 077A-077B D BURUSHASKI_YEH_BARREE, 077C D HAH," +
  "077D-077E D SEEN, 077F D KAF, 0870-0882 R ALEF, 0883-0885 C, 0886 D THIN_YEH, 0887-0888 U, 0889 D NOON," +
  "088A D HAH, 088B-088C D TAH, 088D D GAF, 088E R VERTICAL_TAIL, 088F D NOON, 0890-0891 U, 08A0-08A1 D BEH," +
  "08A2 D HAH, 08A3 D TAH, 08A4 D FEH, 08A5 D QAF, 08A6 D LAM, 08A7 D MEEM, 08A8-08A9 D YEH, 08AA R REH," +
  "08AB R WAW, 08AC R ROHINGYA_YEH, 08AD U, 08AE R DAL, 08AF D SAD, 08B0 D GAF, 08B1 R STRAIGHT_WAW, 08B2 R REH," +
  "08B3 D AIN, 08B4 D KAF, 08B5 D QAF, 08B6-08B8 D BEH, 08B9 R REH, 08BA D YEH, 08BB D AFRICAN_FEH," +
  "08BC D AFRICAN_QAF, 08BD D AFRICAN_NOON, 08BE-08C0 D BEH, 08C1 D HAH, 08C2 D GAF, 08C3 D AIN," +
  "08C4 D AFRICAN_QAF, 08C5-08C6 D HAH, 08C7 D LAM, 08C8 D GAF, 08E2 U"
).split(/,\s*/);

const TYPES = new Map();
const GROUPS = new Map();
for (const entry of TABLE) {
  const [range, type, group] = entry.split(" ");
  const [from, to = from] = range.split("-").map((hex) => parseInt(hex, 16));
  for (let code = from; code <= to; code++) {
    TYPES.set(code, type);
    if (group) GROUPS.set(code, group);
  }
}

const TRANSPARENT = /^[\p{Mn}\p{Me}\p{Cf}]$/u;

// A character's joining type: "D", "R", "L", "C", "U" or "T".
export function joiningType(char) {
  const type = TYPES.get(char.codePointAt(0));
  if (type) return type;
  return TRANSPARENT.test(char) ? "T" : "U";
}

// A character's joining group, e.g. "SEEN" for seen and sheen; null if none.
export function joiningGroup(char) {
  return GROUPS.get(char.codePointAt(0)) ?? null;
}

// Where a word may take kashida, by priority, as commonly done (Microsoft's
// rules for Arabic justification; LibreOffice's): the lower, the better.
// Each rule looks at a join between two letters, a before and b after.
//   1. after an initial or medial seen or sad;
//   2. before a final teh marbuta, heh, hah or dal;
//   3. before a final alef, tah, lam, kaf or gaf;
//   4. before a medial beh-like letter (beh, noon, yeh) followed by reh or yeh;
//   5. before a final waw, reh, ain, qaf or feh;
//   6. at any other join.
// Never between lam and alef, which make one ligature.
const AFTER_SEEN = new Set(["SEEN", "SAD"]);
const BEFORE_FINAL = [
  [2, new Set(["TEH_MARBUTA", "TEH_MARBUTA_GOAL", "HEH", "HEH_GOAL", "HAH", "DAL"])],
  [3, new Set(["ALEF", "TAH", "LAM", "KAF", "SWASH_KAF", "GAF"])],
  [5, new Set(["WAW", "REH", "AIN", "QAF", "AFRICAN_QAF", "FEH", "AFRICAN_FEH"])],
];
const BEH_LIKE = new Set(["BEH", "NOON", "AFRICAN_NOON", "YEH", "FARSI_YEH"]);
const BEFORE_BEH_OF = new Set(["REH", "YEH", "FARSI_YEH"]);

const joinsAfter = (type) => type === "D" || type === "L" || type === "C";
const joinsBefore = (type) => type === "D" || type === "R" || type === "C";

// The kashida opportunities in text: at most one per word, its best, the
// last of equals. Each is { char, priority, start, end }: kashida goes just
// before text[char], the letter b of its join, after a and a's marks, in
// the word text[start, end) (its letters and their marks).
// allowed(char): whether the font lets a kashida go there (not inside a
// ligature or a contextual form); a word whose best join isn't allowed
// takes its next best.
export function kashidaPoints(text, allowed = () => true) {
  const points = [];
  // Letters of the word so far, marks skipped: { index, char, type, group }.
  let word = [];
  const finish = (end) => {
    let best = null;
    for (let k = 0; k + 1 < word.length; k++) {
      const [a, b] = [word[k], word[k + 1]];
      if (!joinsAfter(a.type) || !joinsBefore(b.type)) continue;
      if (a.group === "LAM" && b.group === "ALEF") continue;
      const c = word[k + 2];
      const bFinal = !(c && joinsAfter(b.type) && joinsBefore(c.type));
      let priority = 6;
      if (AFTER_SEEN.has(a.group)) priority = 1;
      else if (bFinal) priority = BEFORE_FINAL.find(([, groups]) => groups.has(b.group))?.[0] ?? 6;
      else if (BEH_LIKE.has(b.group) && c && BEFORE_BEH_OF.has(c.group)) priority = 4;
      if (a.type === "C" || b.type === "C") priority = 6; // next to a tatweel
      if (best && priority > best.priority) continue;
      if (allowed(b.index)) best = { char: b.index, priority, start: word[0].index, end };
    }
    if (best) points.push(best);
    word = [];
  };
  let index = 0;
  for (const char of text) {
    const type = joiningType(char);
    if (type === "T") {
      // A mark stays with its letter; a mark alone isn't part of a word.
    } else if (type === "U") {
      finish(index);
    } else {
      word.push({ index, char, type, group: joiningGroup(char) });
    }
    index += char.length;
  }
  finish(index);
  return points;
}
