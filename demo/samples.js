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

// The Universal Declaration of Human Rights in Korean, from the same project
// (data/udhr/udhr_kor.xml): the first three paragraphs of its preamble, then
// Articles 1 and 2.
const KOREAN = "모든 인류 구성원의 천부의 존엄성과 동등하고 양도할 수 없는 권리를 인정하는 것이 세계의 자유, 정의 및 평화의 기초이며,\n인권에 대한 무시와 경멸이 인류의 양심을 격분시키는 만행을 초래하였으며, 인간이 언론과 신앙의 자유, 그리고 공포와 결핍으로부터의 자유를 누릴 수 있는 세계의 도래가 모든 사람들의 지고한 열망으로서 천명되어 왔으며,\n인간이 폭정과 억압에 대항하는 마지막 수단으로서 반란을 일으키도록 강요받지 않으려면, 법에 의한 통치에 의하여 인권이 보호되어야 하는 것이 필수적이며,\n모든 인간은 태어날 때부터 자유로우며 그 존엄과 권리에 있어 동등하다. 인간은 천부적으로 이성과 양심을 부여받았으며 서로 형제애의 정신으로 행동하여야 한다.\n모든 사람은 인종, 피부색, 성, 언어, 종교, 정치적 또는 기타의 견해, 민족적 또는 사회적 출신, 재산, 출생 또는 기타의 신분과 같은 어떠한 종류의 차별이 없이, 이 선언에 규정된 모든 권리와 자유를 향유할 자격이 있다.\n더 나아가 개인이 속한 국가 또는 영토가 독립국, 신탁통치지역, 비자치지역이거나 또는 주권에 대한 여타의 제약을 받느냐에 관계없이, 그 국가 또는 영토의 정치적, 법적 또는 국제적 지위에 근거하여 차별이 있어서는 아니된다.";

// The Universal Declaration of Human Rights in Thai, from the same project
// (data/udhr/udhr_tha.xml): the first three paragraphs of its preamble, then
// Articles 1 and 2, with two words the transcription corrects in brackets
// ("ใต้[ได้]") set as corrected. Words aren't spaced; spaces end phrases.
const THAI = "โดยที่การยอมรับนับถือเกียรติศักดิ์ประจำตัว และสิทธิเท่าเทียมกันและโอนมิได้ของบรรดา สมาชิก ทั้ง หลายแห่งครอบครัว มนุษย์เป็นหลักมูลเหตุแห่งอิสรภาพ ความยุติธรรม และสันติภาพในโลก\nโดยที่การไม่นำพาและการเหยียดหยามต่อสิทธิมนุษยชน ยังผลให้มีการหระทำอันป่าเถื่อน ซี่งเป็นการละเมิดมโนธรรมของมนุษยชาติอย่างร้ายแรง และได้มีการประกาศว่า ปณิธานสูงสุดของสามัญชนได้แก่ความต้องการให้มนุษย์มีชีวิตอยู่ในโลกด้วยอิสรภาพในการพูด และความเชื่อถือ และอิสรภาพพ้นจากความหวาดกลัวและความต้องการ\nโดยที่เป็นการจำเป็นอย่างยิ่งที่สิทธิมนุษยชนควรได้รับความคุ้มครองโดยหลักบังคับของกฎหมาย ถ้าไม่ประสงค์จะให้คนตกอยู่ในบังคับให้หันเข้าหาการขบถขัดขืนต่อทรราชและการกดขี่เป็นวิถีทางสุดท้าย\nมนุษย์ทั้งหลายเกิดมามีอิสระและเสมอภาคกันในเกียรติศักดิ์และสิทธิ ต่างมีเหตุผลและมโนธรรม และควรปฏิบัติต่อกันด้วยเจตนารมณ์แห่งภราดรภาพ\nทุกคนย่อมมีสิทธิและอิสรภาพบรรดาที่กำหนดไว้ในปฏิญญานี้ โดยปราศจากความแตกต่างไม่ว่าชนิดใด ๆ ดังเช่น เชื้อชาติ ผิว เพศ ภาษา ศาสนา ความคิดเห็นทางการเมืองหรือทางอื่น เผ่าพันธุ์แห่งชาติ หรือสังคม ทรัพย์สิน กำเนิด หรือสถานะอื่น ๆ\nอนึ่งจะไม่มีความแตกต่างใด ๆ ตามมูลฐานแห่งสถานะทางการเมือง ทางการศาล หรือทางการระหว่างประเทศของประเทศหรือดินแดนที่บุคคลสังกัด ไม่ว่าดินแดนนี้จะเป็นเอกราช อยู่ในความพิทักษ์มิได้ปกครองตนเอง หรืออยู่ภายใต้การจำกัดอธิปไตยใด ๆ ทั้งสิ้น";

// The Universal Declaration of Human Rights in Japanese, from the same project
// (data/udhr/udhr_jpn.xml): the first three paragraphs of its preamble, then
// Articles 1 and 2. Then a paragraph written for the demo, with Latin words,
// numbers and brackets, which the declaration hasn't.
const JAPANESE = "人類社会のすべての構成員の固有の尊厳と平等で譲ることのできない権利とを承認することは、世界における自由、正義及び平和の基礎であるので、\n人権の無視及び軽侮が、人類の良心を踏みにじった野蛮行為をもたらし、言論及び信仰の自由が受けられ、恐怖及び欠乏のない世界の到来が、一般の人々の最高の願望として宣言されたので、\n人間が専制と圧迫とに対する最後の手段として反逆に訴えることがないようにするためには、法の支配によって人権を保護することが肝要であるので、\nすべての人間は、生まれながらにして自由であり、かつ、尊厳と権利とについて平等である。人間は、理性と良心とを授けられており、互いに同胞の精神をもって行動しなければならない。\nすべて人は、人種、皮膚の色、性、言語、宗教、政治上その他の意見、国民的もしくは社会的出身、財産、門地その他の地位又はこれに類するいかなる自由による差別をも受けることなく、この宣言に掲げるすべての権利と自由とを享有することができる。\nさらに、個人の属する国又は地域が独立国であると、信託統治地域であると、非自治地域であると、又は他のなんらかの主権制限の下にあるとを問わず、その国又は地域の政治上、管轄上又は国際上の地位に基ずくいかなる差別もしてはならない。\n世界人権宣言（Universal Declaration of Human Rights）は、1948年12月10日に第3回国際連合総会で採択された。「すべての人間は、生まれながらにして自由であり」で始まる第1条は、500以上の言語に訳されている。";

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
  korean: { label: "Korean", text: KOREAN, font: "fonts/NotoSerifKR-wght.ttf", direction: "ltr", language: "ko" },
  japanese: { label: "Japanese", text: JAPANESE, font: "fonts/NotoSerifJP-wght.ttf", direction: "ltr", language: "ja" },
  thai: { label: "Thai", text: THAI, font: "fonts/NotoSerifThai-wdth-wght.ttf", direction: "ltr", language: "th" },
  mixed: { label: "Mixed", text: MIXED, font: "fonts/EBGaramond.ttf", direction: "auto", language: "" },
  verse: { label: "Verse", text: VERSE, font: "fonts/EBGaramond.ttf", direction: "ltr", language: "en" },
};
