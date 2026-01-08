

export const index = 7;
let component_cache;
export const component = async () => component_cache ??= (await import('../entries/pages/protected/_page.svelte.js')).default;
export const imports = ["_app/immutable/nodes/7.B5aGCLrR.js","_app/immutable/chunks/bundle.ySQj4W2q.js"];
export const stylesheets = ["_app/immutable/assets/bundle.CKqYGxYy.css"];
export const fonts = [];
