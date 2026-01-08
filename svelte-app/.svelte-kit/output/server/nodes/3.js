

export const index = 3;
let component_cache;
export const component = async () => component_cache ??= (await import('../entries/pages/_page.svelte.js')).default;
export const imports = ["_app/immutable/nodes/3.C3Xqe2EE.js","_app/immutable/chunks/bundle.ySQj4W2q.js"];
export const stylesheets = ["_app/immutable/assets/bundle.CKqYGxYy.css"];
export const fonts = [];
