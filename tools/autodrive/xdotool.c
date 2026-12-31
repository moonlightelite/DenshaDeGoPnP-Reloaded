/* xdotool.c — minimal X11 key-injection shim for the autodrive harness.
 *
 * The tar's autodrive scripts invoke `xdotool keydown <key>` / `keyup <key>`
 * on DISPLAY=:0. This build box has no xdotool and lacks libXtst, so this
 * shim implements exactly that CLI surface with XSendEvent (Synthetic KeyPress/
 * KeyRelease delivered to the game window). It is a drop-in replacement for
 * the autodrive environment — the scripts themselves are never modified.
 *
 * Keys are resolved with XStringToKeysym, so every name the scripts use
 * ("bracketleft", "KP_Enter", "Return", "backslash", "0".."5", arrows...)
 * works. The target window is the first descendant of the root whose WM_NAME
 * matches the game title; the game also explicitly takes X input focus, so
 * both paths resolve.
 *
 * Build: cc -O2 -o xdotool xdotool.c -lX11
 */
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Window find_game_window(Display* dpy) {
    Window root = DefaultRootWindow(dpy);
    Atom wmName = XInternAtom(dpy, "WM_NAME", False);
    /* Iterative DFS over the window tree (depth-limited). */
    Window stack[256];
    int top = 0;
    stack[top++] = root;
    while (top > 0) {
        Window w = stack[--top];
        if (w == root || w == None) {
            /* still recurse through root's children */
        }
        char* name = NULL;
        if (XFetchName(dpy, w, &name) && name) {
            int hit = strncmp(name, "Densha", 6) == 0;
            XFree(name);
            if (hit) return w;
        }
        Window rootRet, parent, *children = NULL;
        unsigned int n = 0;
        if (XQueryTree(dpy, w, &rootRet, &parent, &children, &n) && n > 0) {
            for (unsigned int i = 0; i < n && top < 256; ++i) stack[top++] = children[i];
        }
        if (children) XFree(children);
    }
    return None;
}

static void send_key(Display* dpy, Window w, KeySym ks, Bool press) {
    KeyCode kc = XKeysymToKeycode(dpy, ks);
    XKeyEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = press ? KeyPress : KeyRelease;
    ev.display = dpy;
    ev.window = w;
    ev.root = DefaultRootWindow(dpy);
    ev.subwindow = None;
    ev.time = CurrentTime;
    ev.x = 1; ev.y = 1;
    ev.x_root = 1; ev.y_root = 1;
    ev.same_screen = True;
    ev.keycode = kc;
    ev.state = 0;
    XSendEvent(dpy, w, True, KeyPressMask | KeyReleaseMask, (XEvent*)&ev);
    XFlush(dpy);
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: xdotool keydown|keyup <keysym>\n");
        return 1;
    }
    const char* cmd = argv[1];
    const char* key = argv[2];
    int press;
    if (strcmp(cmd, "keydown") == 0) press = 1;
    else if (strcmp(cmd, "keyup") == 0) press = 0;
    else return 0;  /* other xdotool verbs: no-op, success */

    Display* dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "xdotool: cannot open DISPLAY=%s\n", getenv("DISPLAY") ? getenv("DISPLAY") : "");
        return 1;
    }
    KeySym ks = XStringToKeysym(key);
    if (ks == NoSymbol) {
        fprintf(stderr, "xdotool: unknown keysym %s\n", key);
        XCloseDisplay(dpy);
        return 1;
    }
    /* DGF_XDO_WINDOW pins the target window id.  Without it the name DFS
     * below returns the FIRST window titled "Densha*" in a LIFO tree walk,
     * which is a coin flip whenever two game processes share the seat — the
     * harness's PID targeting in capture_shot.py never reached this shim, so
     * driving inputs could land in the wrong process's window. */
    Window w = None;
    const char* pin = getenv("DGF_XDO_WINDOW");
    if (pin && *pin) w = (Window)strtoul(pin, NULL, 0);
    if (w == None) w = find_game_window(dpy);
    if (w == None) {
        fprintf(stderr, "xdotool: no Densha de Go window found on display\n");
        XCloseDisplay(dpy);
        return 1;
    }
    send_key(dpy, w, ks, press);
    XCloseDisplay(dpy);
    return 0;
}
