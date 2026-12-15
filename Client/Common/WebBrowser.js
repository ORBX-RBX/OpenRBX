addToLibrary({
	$RbxBrowser__deps: ['$UTF8ToString', '$stringToNewUTF8', 'free'],
	$RbxBrowser: {
		views: {},

		take(pointer) {
			const text = UTF8ToString(pointer);
			_free(pointer);
			return text;
		},

		notify(view, kind, text) {
			const pointer = stringToNewUTF8(text);
			{{{ makeDynCall('viip', 'view.event') }}}(view.id, kind, pointer);
			_free(pointer);
		},

		request(id, text) {
			const view = RbxBrowser.views[id];
			if (!view) {
				return '{"error":"no view"}';
			}
			const pointer = stringToNewUTF8(text);
			const reply = {{{ makeDynCall('pip', 'view.request') }}}(id, pointer);
			_free(pointer);
			return RbxBrowser.take(reply);
		},

		start(frame) {
			let top = frame;
			while (top.parent !== window) {
				top = top.parent;
			}
			const view = Object.values(RbxBrowser.views).find((candidate) => candidate.iframe.contentWindow === top);
			if (!view || frame.rbxBrowserStarted) {
				return;
			}
			frame.rbxBrowserStarted = true;

			const nested = top !== frame;
			frame.navigation.addEventListener('navigate', (event) => {
				const url = event.destination.url;
				if (!event.cancelable || event.destination.sameDocument || url === 'about:srcdoc') {
					return;
				}
				if (!nested && view.direct === url) {
					view.direct = null;
					return;
				}
				const pointer = stringToNewUTF8(url);
				const cancel = {{{ makeDynCall('iipi', 'view.navigating') }}}(view.id, pointer, nested);
				_free(pointer);
				if (cancel) {
					event.preventDefault();
				}
				else if (!nested) {
					view.busy = true;
				}
			});
			if (nested) {
				return;
			}

			frame.addEventListener('focus', () => RbxBrowser.notify(view, 2, ''));
			let title = null;
			const titleChanged = () => {
				if (frame.document.title !== title) {
					title = frame.document.title;
					RbxBrowser.notify(view, 1, title);
				}
			};
			const documentParsed = () => {
				titleChanged();
				new frame.MutationObserver(titleChanged).observe(frame.document.head, {
					childList: true,
					characterData: true,
					subtree: true,
				});
			};
			if (frame.document.readyState === 'loading') {
				frame.addEventListener('DOMContentLoaded', documentParsed);
			}
			else {
				documentParsed();
			}
			if (view.script !== null && view.scripts) {
				frame.eval(view.script);
			}
		},
	},

	rbxBrowserCreate__proxy: 'async',
	rbxBrowserCreate__deps: ['$RbxBrowser'],
	rbxBrowserCreate: (id, parent, request, navigating, event) => {
		globalThis.rbxBrowserRequest = RbxBrowser.request;
		globalThis.rbxBrowserStart = RbxBrowser.start;

		const iframe = document.createElement('iframe');
		iframe.style.cssText = 'position:absolute;border:0;background:#fff';
		const view = {id, iframe, request, navigating, event, script: null, scripts: true, direct: null, busy: false};
		RbxBrowser.views[id] = view;
		iframe.addEventListener('load', () => {
			if (!view.busy) {
				return;
			}
			view.busy = false;
			view.direct = null;

			const frame = iframe.contentWindow;
			let url = '';
			try {
				url = frame.location.href;
				RbxBrowser.start(frame);
				RbxBrowser.notify(
					view, 3, (frame.navigation.canGoBack ? '1' : '0') + (frame.navigation.canGoForward ? '1' : '0')
				);
			}
			catch {
			}
			RbxBrowser.notify(view, 0, url);
		});
		document.getElementById('rbx-window-' + parent).appendChild(iframe);
	},

	rbxBrowserDestroy__proxy: 'async',
	rbxBrowserDestroy__deps: ['$RbxBrowser'],
	rbxBrowserDestroy: (id) => {
		RbxBrowser.views[id].iframe.remove();
		delete RbxBrowser.views[id];
	},

	rbxBrowserSetBounds__proxy: 'async',
	rbxBrowserSetBounds__deps: ['$RbxBrowser'],
	rbxBrowserSetBounds: (id, x, y, width, height) => {
		const style = RbxBrowser.views[id].iframe.style;
		style.left = x / devicePixelRatio + 'px';
		style.top = y / devicePixelRatio + 'px';
		style.width = width / devicePixelRatio + 'px';
		style.height = height / devicePixelRatio + 'px';
	},

	rbxBrowserShow__proxy: 'async',
	rbxBrowserShow__deps: ['$RbxBrowser'],
	rbxBrowserShow: (id, shown) => {
		RbxBrowser.views[id].iframe.style.display = shown ? '' : 'none';
	},

	rbxBrowserSetScript__proxy: 'async',
	rbxBrowserSetScript__deps: ['$RbxBrowser'],
	rbxBrowserSetScript: (id, script) => {
		RbxBrowser.views[id].script = RbxBrowser.take(script);
	},

	rbxBrowserSetScriptsEnabled__proxy: 'async',
	rbxBrowserSetScriptsEnabled__deps: ['$RbxBrowser'],
	rbxBrowserSetScriptsEnabled: (id, enabled) => {
		const view = RbxBrowser.views[id];
		view.scripts = enabled;
		if (enabled) {
			view.iframe.removeAttribute('sandbox');
		}
		else {
			view.iframe.setAttribute('sandbox', 'allow-same-origin allow-forms allow-popups allow-modals allow-downloads');
		}
	},

	rbxBrowserNavigate__proxy: 'async',
	rbxBrowserNavigate__deps: ['$RbxBrowser'],
	rbxBrowserNavigate: (id, url) => {
		const view = RbxBrowser.views[id];
		const target = RbxBrowser.take(url);
		view.busy = true;
		view.direct = new URL(target, location.href).href;
		view.iframe.removeAttribute('srcdoc');
		view.iframe.src = target;
	},

	rbxBrowserSetHtml__proxy: 'async',
	rbxBrowserSetHtml__deps: ['$RbxBrowser'],
	rbxBrowserSetHtml: (id, html) => {
		const view = RbxBrowser.views[id];
		view.busy = true;
		view.iframe.srcdoc = '<script>top.rbxBrowserStart(window)</script>' + RbxBrowser.take(html);
	},

	rbxBrowserExecuteScript__proxy: 'async',
	rbxBrowserExecuteScript__deps: ['$RbxBrowser'],
	rbxBrowserExecuteScript: (id, script) => {
		const view = RbxBrowser.views[id];
		const code = RbxBrowser.take(script);
		if (view.scripts) {
			view.iframe.contentWindow.eval(code);
		}
	},

	rbxBrowserTraverse__proxy: 'async',
	rbxBrowserTraverse__deps: ['$RbxBrowser'],
	rbxBrowserTraverse: (id, delta) => {
		const navigation = RbxBrowser.views[id].iframe.contentWindow.navigation;
		if (delta < 0 && navigation.canGoBack) {
			navigation.back();
		}
		else if (delta > 0 && navigation.canGoForward) {
			navigation.forward();
		}
	},

	rbxBrowserRefresh__proxy: 'async',
	rbxBrowserRefresh__deps: ['$RbxBrowser'],
	rbxBrowserRefresh: (id) => {
		RbxBrowser.views[id].iframe.contentWindow.location.reload();
	},

	rbxBrowserStop__proxy: 'async',
	rbxBrowserStop__deps: ['$RbxBrowser'],
	rbxBrowserStop: (id) => {
		RbxBrowser.views[id].iframe.contentWindow.stop();
	},

	rbxBrowserFocus__proxy: 'async',
	rbxBrowserFocus__deps: ['$RbxBrowser'],
	rbxBrowserFocus: (id) => {
		RbxBrowser.views[id].iframe.focus();
	},
});
