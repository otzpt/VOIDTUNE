/* style.h - colours and shapes of the voidtune-gtk window: near-black, white, and purple for
 * what is active */
#ifndef STYLE_H
#define STYLE_H

#define PURPLE 0xa974ff /* graphs */

/* The gradients are not decoration: a hard edge between transparent and the fill colour is how
 * GTK's CSS cuts a corner. */
static const char style[] =
    "window, .page { background: #0d0d10; color: #ffffff; }"
    "headerbar { background: #0d0d10; color: #ffffff; border: none; box-shadow: none; min-height: 52px; }"
    /* The header has its own logo, so hide the small window icon some desktops ask for. */
    "windowcontrols image.icon { -gtk-icon-size: 0; margin: 0; padding: 0; }"
    ".brand { font-weight: 800; font-size: 1.1em; letter-spacing: 1px; }"
    "stackswitcher button { background: none; border: none; box-shadow: none; border-radius: 0; color: #d6d6de;"
    "  padding: 8px 18px; font-weight: 600; }"
    "stackswitcher button:hover { background: #26262d; }"
    "stackswitcher button:checked { background: #6d35d9; color: #ffffff; }"
    "*:focus-visible { outline: 2px solid #ffffff; outline-offset: 2px; }"

    ".card { background: linear-gradient(135deg, transparent 13px, #18181d 14px); border: none; border-radius: 0;"
    "  box-shadow: none; padding: 20px 22px; }"
    ".card-title { font-weight: 700; font-size: 1.1em; }"
    ".section { font-weight: 800; font-size: 1.5em; }"
    ".soft { color: #b4b4c0; }"
    ".big { font-weight: 800; font-size: 3em; }"
    "progressbar trough, progressbar progress { min-height: 4px; min-width: 0; margin: 0; border: none; border-radius: 0; }"
    "progressbar trough { background: #34343d; }"
    "progressbar progress { background: #a974ff; }"
    ".warning-note { background: #ffffff; color: #0d0d10; padding: 14px 18px; font-weight: 700; }"
    ".plain-note { background: #26262d; padding: 14px 18px; }"

    ".setting { padding: 16px 0; border-top: 1px solid #34343d; }"
    ".setting:first-child { border-top: none; padding-top: 4px; }"
    ".setting:last-child { padding-bottom: 0; }"
    ".setting-name { font-weight: 700; }"
    ".was { color: #b98fff; font-weight: 600; }"
    "dropdown > button { background: #2b2b33; color: #ffffff; border: none; box-shadow: none; border-radius: 0;"
    "  min-height: 40px; padding: 0 14px; }"
    "dropdown > button:hover { background: #3a3a45; }"
    "popover > contents { background: #2b2b33; color: #ffffff; border: none; border-radius: 0; }"
    "popover listview { background: none; color: inherit; }"
    "popover row:hover, popover row:selected { background: #6d35d9; color: #ffffff; }"
    "switch { background: #34343d; border: none; border-radius: 0; }"
    "switch:checked { background: #6d35d9; }"
    "switch > slider { background: #ffffff; border: none; border-radius: 0; box-shadow: none; }"
    "dropdown:disabled, switch:disabled { opacity: 0.6; }"

    ".bar { background: #18181d; padding: 12px 24px; }"
    ".bar button { background: #2b2b33; color: #ffffff; border: none; box-shadow: none; border-radius: 0;"
    "  min-height: 44px; padding: 0 22px; font-weight: 700; }"
    ".bar button:hover { background: #3a3a45; }"
    ".bar button.primary { background: linear-gradient(135deg, transparent 9px, #a974ff 10px); color: #0d0d10; }"
    ".bar button.primary:hover { background: linear-gradient(135deg, transparent 9px, #c3a0ff 10px); }"
    ".bar button:disabled { background: #222228; color: #9a9aa6; }";

#endif
