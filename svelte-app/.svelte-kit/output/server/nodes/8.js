

export const index = 8;
let component_cache;
export const component = async () => component_cache ??= (await import('../entries/pages/public/_page.svelte.js')).default;
export const imports = ["_app/immutable/nodes/8.I0sz5adz.js","_app/immutable/chunks/bundle.ySQj4W2q.js"];
export const stylesheets = ["_app/immutable/assets/bundle.CKqYGxYy.css"];
export const fonts = [];
