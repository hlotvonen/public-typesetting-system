// Module resolve hook: the jsDelivr harfbuzzjs URL → the installed package.
const CDN = /^https:\/\/cdn\.jsdelivr\.net\/npm\/harfbuzzjs@[^/]+\/dist\/index\.mjs$/;

export async function resolve(specifier, context, next) {
  if (CDN.test(specifier)) return next("harfbuzzjs", context);
  return next(specifier, context);
}
