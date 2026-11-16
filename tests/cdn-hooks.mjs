// Module resolve hook: the jsDelivr URLs of harfbuzzjs and bidi-js → the
// installed packages, found from here, so that a module outside the repo
// (the bundle tests/bundle.test.mjs builds in a temporary folder) gets them.
const CDN = [
  [/^https:\/\/cdn\.jsdelivr\.net\/npm\/harfbuzzjs@[^/]+\/dist\/index\.mjs$/, "harfbuzzjs"],
  [/^https:\/\/cdn\.jsdelivr\.net\/npm\/bidi-js@[^/]+\/dist\/bidi\.mjs$/, "bidi-js/dist/bidi.mjs"],
];

export async function resolve(specifier, context, next) {
  const local = CDN.find(([url]) => url.test(specifier));
  return local ? next(local[1], { ...context, parentURL: import.meta.url }) : next(specifier, context);
}
