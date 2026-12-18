/*
    nc_webg.js - browser half of the Nocturne web platform backend.

    Paired with src/nc_webg.c (the GLFW-compatible shim) and linked into
    `make web` builds with --js-library. DOM events only update the plain
    state object below; the C side pulls it during its once-per-frame
    poll. Nothing here calls back into WebAssembly - that is what keeps
    the shim safe with -sASYNCIFY, where the engine's frame limiter
    suspends the C stack through the event loop.
*/

mergeInto(LibraryManager.library, {
    // Shared state, created on first use (top-level library code is not
    // emitted, so everything hangs off this $-helper).
    $NCWEB_G: function () {
        if (!globalThis.NCWEB) {
            globalThis.NCWEB = {
                canvas: null,
                keys: new Int8Array(512),
                buttons: new Int8Array(8),
                mouseX: 0,
                mouseY: 0,
                wheelX: 0,
                wheelY: 0,
                // Pointer into a persistent UTF-8 buffer per gamepad
                // slot, so the name the C side copies stays valid.
                padName: new Array(16).fill(0),
            };

            // KeyboardEvent.code -> GLFW key id (values taken from the
            // vendored glfw3.h by scripts/gen_web_keymap.py - never
            // hand-edit the numbers).
            globalThis.NCWEB.keymap = {
                "AltLeft": 342, "AltRight": 346, "ArrowDown": 264, "ArrowLeft": 263,
                "ArrowRight": 262, "ArrowUp": 265, "Backquote": 96, "Backslash": 92,
                "Backspace": 259, "BracketLeft": 91, "BracketRight": 93, "CapsLock": 280,
                "Comma": 44, "ContextMenu": 348, "ControlLeft": 341, "ControlRight": 345,
                "Delete": 261, "Digit0": 48, "Digit1": 49, "Digit2": 50,
                "Digit3": 51, "Digit4": 52, "Digit5": 53, "Digit6": 54,
                "Digit7": 55, "Digit8": 56, "Digit9": 57, "End": 269,
                "Enter": 257, "Equal": 61, "Escape": 256, "F1": 290,
                "F10": 299, "F11": 300, "F12": 301, "F2": 291,
                "F3": 292, "F4": 293, "F5": 294, "F6": 295,
                "F7": 296, "F8": 297, "F9": 298, "Home": 268,
                "Insert": 260, "KeyA": 65, "KeyB": 66, "KeyC": 67,
                "KeyD": 68, "KeyE": 69, "KeyF": 70, "KeyG": 71,
                "KeyH": 72, "KeyI": 73, "KeyJ": 74, "KeyK": 75,
                "KeyL": 76, "KeyM": 77, "KeyN": 78, "KeyO": 79,
                "KeyP": 80, "KeyQ": 81, "KeyR": 82, "KeyS": 83,
                "KeyT": 84, "KeyU": 85, "KeyV": 86, "KeyW": 87,
                "KeyX": 88, "KeyY": 89, "KeyZ": 90, "MetaLeft": 343,
                "MetaRight": 347, "Minus": 45, "NumLock": 282, "Numpad0": 320,
                "Numpad1": 321, "Numpad2": 322, "Numpad3": 323, "Numpad4": 324,
                "Numpad5": 325, "Numpad6": 326, "Numpad7": 327, "Numpad8": 328,
                "Numpad9": 329, "NumpadAdd": 334, "NumpadDecimal": 330, "NumpadDivide": 331,
                "NumpadEnter": 335, "NumpadEqual": 336, "NumpadMultiply": 332, "NumpadSubtract": 333,
                "PageDown": 267, "PageUp": 266, "Pause": 284, "Period": 46,
                "PrintScreen": 283, "Quote": 39, "ScrollLock": 281, "Semicolon": 59,
                "ShiftLeft": 340, "ShiftRight": 344, "Slash": 47, "Space": 32,
                "Tab": 258,
            };

            // Browser button index per GLFW gamepad button, because the
            // two standard layouts disagree on ordering (browser:
            // back=8, start=9, guide=16; GLFW: back=6, start=7, guide=8,
            // dpad up=11).
            globalThis.NCWEB.padButtonMap = [0, 1, 2, 3, 4, 5, 8, 9, 16, 10, 11, 12, 15, 13, 14];

            // Browser mouse button -> GLFW mouse button (middle and
            // right swap).
            globalThis.NCWEB.mouseButtonMap = [0, 2, 1, 3, 4];

            // Keys the browser would act on (scroll, history) unless we
            // eat them.
            globalThis.NCWEB.eatenKeys = {
                "Space": 1, "ArrowLeft": 1, "ArrowRight": 1, "ArrowUp": 1, "ArrowDown": 1,
                "PageUp": 1, "PageDown": 1, "Home": 1, "End": 1, "Tab": 1, "Backspace": 1,
            };
        }
        return globalThis.NCWEB;
    },

    // Find the canvas and attach every listener. Returns 0 if there is
    // no canvas to run on.
    nc_webg_js_init: function () {
        var S = NCWEB_G();
        var canvas = (typeof Module !== "undefined" && Module.canvas) ||
                     document.getElementById("canvas");
        if (!canvas) return 0;
        S.canvas = canvas;

        var onKeyDown = function (e) {
            var key = S.keymap[e.code];
            if (key !== undefined) {
                S.keys[key] = 1;
                if (S.eatenKeys[e.code] && !e.ctrlKey && !e.metaKey && !e.altKey)
                    e.preventDefault();
            }
        };
        var onKeyUp = function (e) {
            var key = S.keymap[e.code];
            if (key !== undefined) S.keys[key] = 0;
        };
        var onBlur = function () {
            S.keys.fill(0);     // a stuck "held" key after tab switches
            S.buttons.fill(0);   // is the classic browser-game bug
        };
        var onMouseDown = function (e) {
            var b = S.mouseButtonMap[e.button];
            if (b !== undefined) S.buttons[b] = 1;
            e.preventDefault();
        };
        var onMouseUp = function (e) {
            var b = S.mouseButtonMap[e.button];
            if (b !== undefined) S.buttons[b] = 0;
        };
        var onMouseMove = function (e) {
            var rect = S.canvas.getBoundingClientRect();
            S.mouseX = e.clientX - rect.left;
            S.mouseY = e.clientY - rect.top;
        };
        var onWheel = function (e) {
            e.preventDefault();
            // One wheel "notch" = one GLFW-style step, like on desktop.
            S.wheelY += Math.sign(e.deltaY);
            S.wheelX += Math.sign(e.deltaX);
        };

        window.addEventListener("keydown", onKeyDown);
        window.addEventListener("keyup", onKeyUp);
        window.addEventListener("blur", onBlur);
        canvas.addEventListener("mousedown", onMouseDown);
        window.addEventListener("mouseup", onMouseUp);
        window.addEventListener("mousemove", onMouseMove);
        canvas.addEventListener("wheel", onWheel, { passive: false });
        canvas.addEventListener("contextmenu", function (e) { e.preventDefault(); });
        return 1;
    },
    nc_webg_js_init__deps: ["$NCWEB_G"],

    nc_webg_js_set_title: function (title) {
        document.title = UTF8ToString(title);
    },
    nc_webg_js_set_title__deps: ["$NCWEB_G", "$UTF8ToString"],

    // Logical window size (CSS pixels) and framebuffer size (drawing
    // buffer pixels, includes devicePixelRatio). Keeps the drawing
    // buffer matched to the on-screen size of the canvas.
    nc_webg_js_sizes: function (w, h, fw, fh) {
        var S = NCWEB_G();
        var c = S.canvas;
        var cw = Math.round(c.clientWidth);
        var ch = Math.round(c.clientHeight);
        var dpr = globalThis.devicePixelRatio || 1;
        var bw = Math.round(cw * dpr);
        var bh = Math.round(ch * dpr);
        // Assigning canvas.width clears it, so only assign on a real
        // change (also avoids a reset every frame).
        if (cw > 0 && ch > 0 && (c.width !== bw || c.height !== bh)) {
            c.width = bw;
            c.height = bh;
        }
        HEAP32[w >> 2] = cw;
        HEAP32[h >> 2] = ch;
        HEAP32[fw >> 2] = c.width;
        HEAP32[fh >> 2] = c.height;
    },
    nc_webg_js_sizes__deps: ["$NCWEB_G"],

    nc_webg_js_get_key: function (glfw_key) {
        var S = NCWEB_G();
        return glfw_key >= 0 && glfw_key < S.keys.length ? S.keys[glfw_key] : 0;
    },
    nc_webg_js_get_key__deps: ["$NCWEB_G"],

    nc_webg_js_get_mouse_button: function (button) {
        var S = NCWEB_G();
        return button >= 0 && button < S.buttons.length ? S.buttons[button] : 0;
    },
    nc_webg_js_get_mouse_button__deps: ["$NCWEB_G"],

    nc_webg_js_get_cursor_pos: function (x, y) {
        var S = NCWEB_G();
        HEAPF64[x >> 3] = S.mouseX;
        HEAPF64[y >> 3] = S.mouseY;
    },
    nc_webg_js_get_cursor_pos__deps: ["$NCWEB_G"],

    nc_webg_js_take_wheel: function (dx, dy) {
        var S = NCWEB_G();
        HEAPF64[dx >> 3] = S.wheelX;
        HEAPF64[dy >> 3] = S.wheelY;
        S.wheelX = 0;
        S.wheelY = 0;
    },
    nc_webg_js_take_wheel__deps: ["$NCWEB_G"],

    // GLFW cursor modes: 0x00034001 normal, 0x00034002 hidden,
    // 0x00034003 disabled (captured, for FPS-style relative input).
    nc_webg_js_set_cursor_mode: function (mode) {
        var S = NCWEB_G();
        var c = S.canvas;
        c.style.cursor = mode === 0x00034002 ? "none" : "default";
        if (mode === 0x00034003) {
            if (c.requestPointerLock) c.requestPointerLock();
        } else if (document.pointerLockElement === c) {
            if (document.exitPointerLock) document.exitPointerLock();
        }
    },
    nc_webg_js_set_cursor_mode__deps: ["$NCWEB_G"],

    nc_webg_js_joystick_present: function (jid) {
        var pads = navigator.getGamepads ? navigator.getGamepads() : [];
        return pads[jid] != null ? 1 : 0;
    },

    // Pointer to a persistent UTF-8 buffer with the pad's id (or 0).
    nc_webg_js_joystick_name: function (jid) {
        var S = NCWEB_G();
        var pads = navigator.getGamepads ? navigator.getGamepads() : [];
        var pad = pads[jid];
        if (!pad) return 0;
        if (!S.padName[jid]) S.padName[jid] = _malloc(128);
        stringToUTF8(pad.id, S.padName[jid], 128);
        return S.padName[jid];
    },
    nc_webg_js_joystick_name__deps: ["$NCWEB_G", "$stringToUTF8"],

    // Fill a GLFWgamepadstate: 15 bytes of buttons at offset 0, then 6
    // floats at offset 16 (layout checked at compile time in nc_webg.c).
    // Returns 0 unless the pad reports the standard mapping, mirroring
    // GLFW's "no gamepad mapping -> GLFW_FALSE" behaviour.
    nc_webg_js_gamepad_state: function (jid, state) {
        var pads = navigator.getGamepads ? navigator.getGamepads() : [];
        var pad = pads[jid];
        if (!pad || pad.mapping !== "standard") return 0;

        for (var i = 0; i < 15; i++) {
            var b = pad.buttons[NCWEB_G().padButtonMap[i]];
            HEAPU8[state + i] = b && (b.pressed || b.value > 0.5) ? 1 : 0;
        }
        // Sticks are axes 0..3; the triggers are analog buttons 6 and 7.
        var axes = (state + 16) >> 2;
        HEAPF32[axes] = pad.axes[0] || 0;
        HEAPF32[axes + 1] = pad.axes[1] || 0;
        HEAPF32[axes + 2] = pad.axes[2] || 0;
        HEAPF32[axes + 3] = pad.axes[3] || 0;
        HEAPF32[axes + 4] = pad.buttons[6] ? pad.buttons[6].value : 0;
        HEAPF32[axes + 5] = pad.buttons[7] ? pad.buttons[7].value : 0;
        return 1;
    },
    nc_webg_js_gamepad_state__deps: ["$NCWEB_G"],

    nc_webg_js_get_time: function () {
        return (globalThis.performance ? performance.now() : Date.now()) / 1000;
    },
});
