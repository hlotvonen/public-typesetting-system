// Module resolve hook: the jsDelivr URLs of harfbuzzjs and bidi-js → the
// installed packages.
const CDN = [
  [/^https:\/\/cdn\.jsdelivr\.net\/npm\/harfbuzzjs@[^/]+\/dist\/index\.mjs$/, "harfbuzzjs"],
  [/^https:\/\/cdn\.jsdelivr\.net\/npm\/bidi-js@[^/]+\/dist\/bidi\.mjs$/, "bidi-js/dist/bidi.mjs"],
];

export async function resolve(specifier, context, next) {
  const local = CDN.find(([url]) => url.test(specifier));
  return next(local ? local[1] : specifier, context);
}
