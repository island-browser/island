# Island prototype review

The [Chromium checks](check.cjs) passed for the three [workspace walkthroughs](../docs/workspace-design.md).
They cover the standalone prototype. The native browser and live agent providers
need separate tests.

| Area | What we checked |
| --- | --- |
| Navigation | Tab and Shift+Tab leave and return to the input. Enter opens Projects and Tab reaches its first item. Escape closes the menu before the drawer. |
| Tab groups | Create, rename, fold, move tabs, ungroup and open the tab menu with Shift+F10. The new tab button stays last. |
| Layout | The main screens fit 320, 640, 1024 and 1344 CSS pixels. The new tab also passed a 200% CSS zoom check. |
| Appearance | Both themes, the optional landscape, independent section controls and the collapsed sidebar. |
| Text | Sample replies, task status, permissions, session limits and the labels on the new tab. |
| Projects | Expanding the agent keeps the selected sources. Switching projects changes the conversation and model. |
| Tasks | Changing the first task's model, permissions and running state left the second task intact. |
| Reports | Editing, restoring a version and exporting a text file. |

Two Figma tabs with identical icons and titles showed distinct numbers on hover
and in their accessible names. Tab focus also revealed the title.

The browser made no HTTP requests during the checks.

## Contrast on the new tab

The checks measure the placeholder, mode selector, space switcher, project tab count
and task percentage. The lowest contrast among those five pairs exceeded 4.5:1
in every palette.

| Palette | Light minimum | Dark minimum |
| --- | ---: | ---: |
| Paper | 5.06:1 | 8.20:1 |
| Graphite | 5.49:1 | 9.32:1 |
| Pine | 5.08:1 | 8.17:1 |
| Violet | 5.50:1 | 8.79:1 |
| Ocean | 5.50:1 | 8.79:1 |
| Forest | 5.50:1 | 8.79:1 |

These checks exclude VoiceOver, native browser zoom, a full WCAG audit and
other browser engines. See [running the checks](README.md#check-the-prototype).
