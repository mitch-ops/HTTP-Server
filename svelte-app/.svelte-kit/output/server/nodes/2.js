import * as universal from '../entries/pages/protected/_layout.js';

export const index = 2;
let component_cache;
export const component = async () => component_cache ??= (await import('../entries/fallbacks/layout.svelte.js')).default;
export { universal };
export const universal_id = "src/routes/protected/+layout.js";
export const imports = ["_app/immutable/nodes/2.BUZ1mivu.js","_app/immutable/chunks/bundle.ySQj4W2q.js"];
export const stylesheets = ["_app/immutable/assets/bundle.CKqYGxYy.css"];
export const fonts = [];
