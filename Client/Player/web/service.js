const start = '<script>try{top.rbxBrowserStart(window)}catch(error){}</script>';
const doctype = /^\s*(?:<!--[\s\S]*?-->\s*)*<!doctype[^>]*>/i;

self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', (event) => event.waitUntil(self.clients.claim()));
self.addEventListener('fetch', (event) => {
	if (event.request.destination !== 'iframe') {
		return;
	}
	event.respondWith(
		fetch(event.request).then(async (response) => {
			if (!(response.headers.get('Content-Type') || '').toLowerCase().startsWith('text/html')) {
				return response;
			}
			const body = new Uint8Array(await response.arrayBuffer());
			const head = doctype.exec(new TextDecoder('latin1').decode(body.subarray(0, 4096)));
			const offset = head ? head[0].length : 0;
			const headers = new Headers(response.headers);
			headers.delete('Content-Length');
			headers.set('Cross-Origin-Embedder-Policy', 'require-corp');
			return new Response(new Blob([body.subarray(0, offset), start, body.subarray(offset)]), {
				status: response.status,
				statusText: response.statusText,
				headers,
			});
		})
	);
});
