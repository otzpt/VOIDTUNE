/* style.h - colours of the voidtune-gtk window: near-black, white, and purple for what is active.
 * The shapes are GTK's own, so buttons, switches and menus look like in other Linux apps. */
#ifndef STYLE_H
#define STYLE_H

#define PURPLE 0xa974ff /* graphs */

static const char style[] =
    "window { background-color: #0f0f12; color: #ffffff; }"
    "headerbar { background: #18181c; color: #ffffff; }"
    /* The header has its own logo, so hide the small window icon some desktops ask for. */
    "windowcontrols image.icon { -gtk-icon-size: 0; margin: 0; padding: 0; }"
    ".brand { font-weight: 700; }"
    "stackswitcher button { padding-left: 18px; padding-right: 18px; }"
    "switch { background: #3d3d47; }"
    "stackswitcher button:checked, button.suggested-action, switch:checked"
    "  { background: #6d35d9; border-color: #6d35d9; color: #ffffff; }"
    "switch > slider { background: #ffffff; }"
    "button.suggested-action:hover { background: #7d47e6; }"
    "button.suggested-action:disabled { background: #26262d; border-color: #34343d; color: #9a9aa6; }"
    "*:focus-visible { outline-color: #a974ff; }"

    ".card { background: #1c1c21; border-radius: 12px; padding: 18px; }"
    ".card-title, .section, .setting-name { font-weight: 700; }"
    ".soft { color: #b4b4c0; }"
    ".big { font-weight: 700; font-size: 2.4em; }"
    "progressbar > trough > progress { background: #a974ff; border: none; margin: 0; }"
    ".warning-note, .plain-note { border-radius: 12px; padding: 12px 16px; }"
    ".warning-note { background: #ffffff; color: #0f0f12; font-weight: 700; }"
    ".plain-note { background: #26262d; }"

    ".settings-list { padding: 0 18px; }"
    ".setting { padding: 14px 0; border-top: 1px solid #34343d; }"
    ".setting:first-child { border-top: none; }"
    ".was { color: #b98fff; }"
    ".bar { background: #18181c; border-top: 1px solid #34343d; padding: 10px 18px; }";

#endif
