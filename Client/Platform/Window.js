addToLibrary({
	$RbxCursor: {
		element(canvas) {
			if (!canvas.rbxCursor) {
				canvas.rbxCursor = document.createElement('canvas');
				canvas.rbxCursor.style.cssText = 'position:absolute;pointer-events:none;display:none';
				canvas.parentElement.appendChild(canvas.rbxCursor);
				document.addEventListener('pointerlockchange', () => {
					if (canvas.rbxCursorLocked && document.pointerLockElement !== canvas) {
						canvas.rbxCursor.style.display = 'none';
					}
				});
			}
			return canvas.rbxCursor;
		},

		shared() {
			return [...document.querySelectorAll('iframe, dialog[open]')].some((element) => element.checkVisibility());
		},

		place(canvas, x, y, locked) {
			const style = canvas.rbxCursor.style;
			canvas.rbxCursorLocked = locked;
			style.left = `${canvas.offsetLeft + x}px`;
			style.top = `${canvas.offsetTop + y}px`;
			style.display = locked && document.pointerLockElement !== canvas ? 'none' : '';
			if (locked && document.pointerLockElement === canvas && RbxCursor.shared()) {
				document.exitPointerLock();
			}
		},
	},

	rbxCursorDraw__proxy: 'sync',
	rbxCursorDraw__deps: ['$RbxCursor', '$UTF8ToString'],
	rbxCursorDraw: (selector, pixels, width, height, x, y, locked) => {
		const canvas = document.querySelector(UTF8ToString(selector));
		const cursor = RbxCursor.element(canvas);
		if (pixels) {
			cursor.width = width;
			cursor.height = height;
			const image = new ImageData(width, height);
			image.data.set(HEAPU8.subarray(pixels, pixels + width * height * 4));
			cursor.getContext('2d').putImageData(image, 0, 0);
			cursor.style.mixBlendMode = '';
		}
		RbxCursor.place(canvas, x, y, locked);
	},

	rbxCursorText__proxy: 'sync',
	rbxCursorText__deps: ['$RbxCursor', '$UTF8ToString'],
	rbxCursorText: (selector, x, y) => {
		const canvas = document.querySelector(UTF8ToString(selector));
		const cursor = RbxCursor.element(canvas);
		cursor.width = 7;
		cursor.height = 16;
		const context = cursor.getContext('2d');
		context.fillStyle = '#fff';
		context.fillRect(3, 1, 1, 14);
		for (const row of [0, 15]) {
			context.fillRect(0, row, 3, 1);
			context.fillRect(4, row, 3, 1);
		}
		cursor.style.mixBlendMode = 'difference';
		RbxCursor.place(canvas, x - 3, y - 8, true);
	},

	rbxPointerPin__proxy: 'sync',
	rbxPointerPin__deps: ['$RbxCursor', '$UTF8ToString'],
	rbxPointerPin: (selector, pinned) => {
		const canvas = document.querySelector(UTF8ToString(selector));
		if (!canvas.rbxLock) {
			canvas.rbxLock = () => {
				if (canvas.rbxPinned && document.pointerLockElement !== canvas) {
					canvas.requestPointerLock()?.catch(() => {});
				}
			};
			canvas.addEventListener('pointerdown', canvas.rbxLock);
		}
		canvas.rbxPinned = pinned;
		if (pinned) {
			canvas.rbxLock();
			return true;
		}
		if (document.pointerLockElement !== canvas) {
			return false;
		}
		if (RbxCursor.shared()) {
			document.exitPointerLock();
			return false;
		}
		return true;
	},

	rbxCursorHide__proxy: 'sync',
	rbxCursorHide__deps: ['$RbxCursor', '$UTF8ToString'],
	rbxCursorHide: (selector) => {
		RbxCursor.element(document.querySelector(UTF8ToString(selector))).style.display = 'none';
	},

	$RbxView: {
		observer: null,
	},

	rbxViewAttach__proxy: 'sync',
	rbxViewAttach__deps: ['$RbxView', '$UTF8ToString'],
	rbxViewAttach: (selector, resized, owner) => {
		const canvas = document.querySelector(UTF8ToString(selector));
		RbxView.observer = new ResizeObserver(([entry]) => {
			const device = entry.devicePixelContentBoxSize?.[0];
			const size = entry.contentBoxSize[0];
			{{{ makeDynCall('vpii', 'resized') }}}(
				owner,
				device ? device.inlineSize : Math.round(size.inlineSize * devicePixelRatio),
				device ? device.blockSize : Math.round(size.blockSize * devicePixelRatio)
			);
		});
		try {
			RbxView.observer.observe(canvas, {box: 'device-pixel-content-box'});
		} catch {
			RbxView.observer.observe(canvas);
		}
	},

	rbxViewDetach__proxy: 'sync',
	rbxViewDetach__deps: ['$RbxView'],
	rbxViewDetach: () => {
		RbxView.observer.disconnect();
		RbxView.observer = null;
	},

	$RbxScreen: {
		changed: null,

		forget() {
			document.removeEventListener('fullscreenchange', RbxScreen.changed);
			RbxScreen.changed = null;
		},
	},

	rbxScreenEnter__proxy: 'sync',
	rbxScreenEnter__deps: ['$RbxScreen'],
	rbxScreenEnter: (lost, owner) => {
		if (!document.fullscreenEnabled || navigator.userActivation?.isActive === false) {
			return false;
		}
		RbxScreen.forget();
		const changed = () => {
			if (RbxScreen.changed === changed && !document.fullscreenElement) {
				RbxScreen.forget();
				{{{ makeDynCall('vp', 'lost') }}}(owner);
			}
		};
		RbxScreen.changed = changed;
		document.addEventListener('fullscreenchange', changed);
		document.documentElement.requestFullscreen().catch(changed);
		return true;
	},

	rbxScreenLeave__proxy: 'sync',
	rbxScreenLeave__deps: ['$RbxScreen'],
	rbxScreenLeave: () => {
		RbxScreen.forget();
		if (document.fullscreenElement) {
			document.exitFullscreen();
		}
	},

	$RbxFrame: {
		frames: {},

		block() {
			let blocked = false;
			for (let element = document.body.lastElementChild; element; element = element.previousElementSibling) {
				element.inert = blocked;
				blocked ||= !!(element.open && element.rbxModal);
			}
		},
	},

	rbxFrameCreate__proxy: 'sync',
	rbxFrameCreate__deps: ['$RbxFrame'],
	rbxFrameCreate: (id, resizable, titleHeight, event) => {
		const notify = (kind, width, height) => {{{ makeDynCall('viiii', 'event') }}}(id, kind, width, height);
		const dialog = document.createElement('dialog');
		dialog.className = 'rbx-frame';
		const title = document.createElement('div');
		title.className = 'rbx-frame-title';
		title.style.height = `${titleHeight}px`;
		const caption = document.createElement('span');
		const close = document.createElement('button');
		close.textContent = '\u00d7';
		const client = document.createElement('div');
		client.className = 'rbx-frame-client';
		client.id = `rbx-window-${id}`;
		title.append(caption, close);
		dialog.append(title, client);
		document.body.appendChild(dialog);

		close.addEventListener('click', () => notify(0, 0, 0));
		title.addEventListener('pointerdown', (down) => {
			if (down.target === close) {
				return;
			}
			const left = dialog.offsetLeft - down.clientX;
			const top = dialog.offsetTop - down.clientY;
			const move = (moved) => {
				dialog.style.left = `${left + moved.clientX}px`;
				dialog.style.top = `${top + moved.clientY}px`;
			};
			title.setPointerCapture(down.pointerId);
			title.addEventListener('pointermove', move);
			title.addEventListener('lostpointercapture', () => title.removeEventListener('pointermove', move), {once: true});
		});
		if (resizable) {
			client.style.resize = 'both';
			client.style.overflow = 'hidden';
			new ResizeObserver(() => notify(1, client.clientWidth, client.clientHeight)).observe(client);
		}
		RbxFrame.frames[id] = {dialog, caption, client, titleHeight};
	},

	rbxFrameDestroy__proxy: 'sync',
	rbxFrameDestroy__deps: ['$RbxFrame'],
	rbxFrameDestroy: (id) => {
		RbxFrame.frames[id].dialog.remove();
		delete RbxFrame.frames[id];
		RbxFrame.block();
	},

	rbxFrameBounds__proxy: 'sync',
	rbxFrameBounds__deps: ['$RbxFrame'],
	rbxFrameBounds: (id, x, y, width, height) => {
		const frame = RbxFrame.frames[id];
		frame.dialog.style.left = `${x}px`;
		frame.dialog.style.top = `${y - frame.titleHeight}px`;
		frame.client.style.width = `${width}px`;
		frame.client.style.height = `${height}px`;
	},

	rbxFrameShow__proxy: 'sync',
	rbxFrameShow__deps: ['$RbxFrame'],
	rbxFrameShow: (id, modal) => {
		const dialog = RbxFrame.frames[id].dialog;
		dialog.rbxModal = !!modal;
		dialog.show();
		RbxFrame.block();
	},

	rbxFrameTitle__proxy: 'sync',
	rbxFrameTitle__deps: ['$RbxFrame', '$UTF8ToString'],
	rbxFrameTitle: (id, title) => {
		RbxFrame.frames[id].caption.textContent = UTF8ToString(title);
	},
});
