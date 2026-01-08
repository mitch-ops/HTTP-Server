export const manifest = (() => {
function __memo(fn) {
	let value;
	return () => value ??= (value = fn());
}

return {
	appDir: "_app",
	appPath: "_app",
	assets: new Set(["css/bootswatch-simplex.min.css","favicon.png","images/cs3214.png","images/svelte-logo.svg"]),
	mimeTypes: {".css":"text/css",".png":"image/png",".svg":"image/svg+xml"},
	_: {
		client: {"start":"_app/immutable/entry/start.BoLR2tNS.js","app":"_app/immutable/entry/app.BQDBB_Ly.js","imports":["_app/immutable/entry/start.BoLR2tNS.js","_app/immutable/chunks/bundle.ySQj4W2q.js","_app/immutable/entry/app.BQDBB_Ly.js","_app/immutable/chunks/bundle.ySQj4W2q.js"],"stylesheets":["_app/immutable/assets/bundle.CKqYGxYy.css","_app/immutable/assets/bundle.CKqYGxYy.css"],"fonts":[],"uses_env_dynamic_public":false},
		nodes: [
			__memo(() => import('./nodes/0.js')),
			__memo(() => import('./nodes/1.js')),
			__memo(() => import('./nodes/2.js')),
			__memo(() => import('./nodes/6.js')),
			__memo(() => import('./nodes/7.js'))
		],
		routes: [
			{
				id: "/player",
				pattern: /^\/player\/?$/,
				params: [],
				page: { layouts: [0,], errors: [1,], leaf: 3 },
				endpoint: null
			},
			{
				id: "/protected",
				pattern: /^\/protected\/?$/,
				params: [],
				page: { layouts: [0,2,], errors: [1,,], leaf: 4 },
				endpoint: null
			}
		],
		matchers: async () => {
			
			return {  };
		},
		server_assets: {}
	}
}
})();
