import * as universal from '../entries/pages/logout/_page.js';

export const index = 5;
let component_cache;
export const component = async () => component_cache ??= (await import('../entries/pages/logout/_page.svelte.js')).default;
export { universal };
export const universal_id = "src/routes/logout/+page.js";
export const imports = ["_app/immutable/nodes/5.CMqgbO8G.js","_app/immutable/chunks/bundle.ySQj4W2q.js"];
export const stylesheets = ["_app/immutable/assets/bundle.CKqYGxYy.css"];
export const fonts = [];
