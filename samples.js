// Sample texts for the demo and the tests: each with the bundled font and
// the direction it's set in.

// Moby-Dick, the demo's text from the start.
const ENGLISH = "Call me Ishmael. Some years ago, never mind how long precisely, having little or no money in my purse, and nothing particular to interest me on shore, I thought I would sail about a little and see the watery part of the world.\nIt is a way I have of driving off the spleen and regulating the circulation. Whenever I find myself growing grim about the mouth; whenever it is a damp, drizzly November in my soul; then, I account it high time to get to sea as soon as I can.\nThis is my substitute for pistol and ball.\n\nThere now is your insular city of the Manhattoes, belted round by wharves as Indian isles by coral reefs; commerce surrounds it with her surf.";

// The Universal Declaration of Human Rights in Arabic, the UN's translation,
// from the UDHR in XML project (github.com/eric-muller/udhr,
// data/udhr/udhr_arb.xml): the first three paragraphs of its preamble, then
// Articles 1 and 2. It has marks (shadda, tanween) and Arabic commas.
const ARABIC = "لمّا كان الاعتراف بالكرامة المتأصلة في جميع أعضاء الأسرة البشرية وبحقوقهم المتساوية الثابتة هو أساس الحرية والعدل والسلام في العالم.\nولما كان تناسي حقوق الإنسان وازدراؤها قد أفضيا إلى أعمال همجية آذت الضمير الإنساني. وكان غاية ما يرنو إليه عامة البشر انبثاق عالم يتمتع فيه الفرد بحرية القول والعقيدة ويتحرر من الفزع والفاقة.\nولما كان من الضروري أن يتولى القانون حماية حقوق الإنسان لكيلا يضطر المرء آخر الأمر إلى التمرد على الاستبداد والظلم.\nيولد جميع الناس أحرارًا متساوين في الكرامة والحقوق. وقد وهبوا عقلاً وضميرًا وعليهم أن يعامل بعضهم بعضًا بروح الإخاء.\nلكل إنسان حق التمتع بكافة الحقوق والحريات الواردة في هذا الإعلان، دون أي تمييز، كالتمييز بسبب العنصر أو اللون أو الجنس أو اللغة أو الدين أو الرأي السياسي أو أي رأي آخر، أو الأصل الوطني أو الإجتماعي أو الثروة أو الميلاد أو أي وضع آخر، دون أية تفرقة بين الرجال والنساء.";

// The note before the declaration's preamble, from the same file: Arabic with
// numbers, a parenthesis, a hyphen and a slash, for bidi (plan-scripts.md, B).
export const ARABIC_WITH_NUMBERS = "اعتُمد بموجب قرار الجمعية العامة 217 ألف (د-3) المؤرخ في 10 كانون الأول / ديسمبر 1948.";

// English quoting Arabic, then Arabic with numbers: each paragraph in its own
// direction, the Arabic in a fallback font where the font has none.
const MIXED = "Article 1 of the Universal Declaration of Human Rights, adopted in 1948, begins in Arabic «يولد جميع الناس أحرارًا متساوين في الكرامة والحقوق» and in English “All human beings are born free and equal in dignity and rights.”\n"
  + ARABIC_WITH_NUMBERS;

// Emily Dickinson, "Hope" is the thing with feathers (Poems, Second Series,
// 1891): a paragraph a stanza, an empty one between them, its lines ended by
// forced line breaks (U+2028), for Center verse.
const VERSE = [
  ["\u201cHope\u201d is the thing with feathers", "That perches in the soul,", "And sings the tune without the words,", "And never stops at all,"],
  ["And sweetest in the gale is heard;", "And sore must be the storm", "That could abash the little bird", "That kept so many warm."],
  ["I\u2019ve heard it in the chillest land,", "And on the strangest sea;", "Yet, never, in extremity,", "It asked a crumb of me."],
].map((stanza) => stanza.join("\u2028")).join("\n\n");

export const SAMPLES = {
  english: { label: "English", text: ENGLISH, font: "fonts/EBGaramond.ttf", direction: "ltr", language: "en" },
  arabic: { label: "Arabic", text: ARABIC, font: "fonts/NotoNaskhArabic-wght.ttf", direction: "rtl", language: "ar" },
  mixed: { label: "Mixed", text: MIXED, font: "fonts/EBGaramond.ttf", direction: "auto", language: "" },
  verse: { label: "Verse", text: VERSE, font: "fonts/EBGaramond.ttf", direction: "ltr", language: "en" },
};
