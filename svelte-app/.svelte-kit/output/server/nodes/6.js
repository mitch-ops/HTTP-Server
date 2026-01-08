import * as universal from '../entries/pages/player/_page.js';

export const index = 6;
let component_cache;
export const component = async () => component_cache ??= (await import('../entries/pages/player/_page.svelte.js')).default;
export { universal };
export const universal_id = "src/routes/player/+page.js";
export const imports = ["_app/immutable/nodes/6.BeerEelv.js","_app/immutable/chunks/bundle.ySQj4W2q.js"];
export const stylesheets = ["_app/immutable/assets/bundle.CKqYGxYy.css"];
export const fonts = [];
