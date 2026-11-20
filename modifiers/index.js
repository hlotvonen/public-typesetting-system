// Available modifiers, in the order they appear in the UI.

import alignLeft from "./align-left.js";
import alignRight from "./align-right.js";
import alignCenter from "./align-center.js";
import justify from "./justify.js";
import semiJustify from "./semi-justify.js";
import alternateLeftRightRag from "./alternate-left-right-rag.js";
import centerOnWordSpace from "./center-on-word-space.js";
import stretchSentenceSpaces from "./stretch-sentence-spaces.js";
import relativeIndent from "./relative-indent.js";
import alternateJustifiedRag from "./alternate-justified-rag.js";
import centerOnLetter from "./center-on-letter.js";
import mesostic from "./mesostic.js";
import texJustify from "./tex-justify.js";
import bindShortWords from "./bind-short-words.js";
import avoidRunts from "./avoid-runts.js";
import runInParagraphs from "./run-in-paragraphs.js";
import cascadingWordSizes from "./cascading-word-sizes.js";
import softJustify from "./soft-justify.js";
import ragShaper from "./rag-shaper.js";
import ragPattern from "./rag-pattern.js";
import ragNoWordOnAir from "./rag-no-word-on-air.js";
import shiftParagraphEnds from "./shift-paragraph-ends.js";
import shortLastLineToEnd from "./short-last-line-to-end.js";
import paragraphDirection from "./paragraph-direction.js";
import kashida from "./kashida.js";
import headline from "./headline.js";
import centerVerse from "./center-verse.js";
import maxChars from "./max-chars.js";
import koreanBreaks from "./korean-breaks.js";
import japanese from "./japanese.js";
import thaiWordGaps from "./thai-word-gaps.js";
import sizeJustify from "./size-justify.js";
import composerSettings from "./composer-settings.js";
import hangingIndent from "./hanging-indent.js";
import paragraphShape from "./paragraph-shape.js";
import balanceRaggedLines from "./balance-ragged-lines.js";
import bindPatterns from "./bind-patterns.js";
import frenchSpacing from "./french-spacing.js";
import spacingPatterns from "./spacing-patterns.js";
import opentypePatterns from "./opentype-patterns.js";
import narrowParentheses from "./narrow-parentheses.js";

// Grouped by what they do: alignment and justification; what justifying may
// stretch; an axis down the text; where lines start; where lines may break;
// sizes; baseline shifts; the paragraph's direction; the composer's settings.
export default [
  alignLeft, alignRight, alignCenter, justify, semiJustify, softJustify, ragShaper, ragPattern, balanceRaggedLines, texJustify, stretchSentenceSpaces, frenchSpacing, spacingPatterns,
  alternateJustifiedRag, alternateLeftRightRag, shortLastLineToEnd, centerVerse,
  kashida, headline, paragraphDirection,
  centerOnWordSpace, centerOnLetter, mesostic,
  relativeIndent, hangingIndent, paragraphShape, runInParagraphs,
  bindShortWords, bindPatterns, avoidRunts, ragNoWordOnAir, maxChars, koreanBreaks, japanese, thaiWordGaps,
  cascadingWordSizes, sizeJustify, opentypePatterns, narrowParentheses,
  shiftParagraphEnds,
  composerSettings,
];
