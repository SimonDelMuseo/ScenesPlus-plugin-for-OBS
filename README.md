OBS plugin that installs a scenes dock that lets you have live previews of all scenes of the user's choice.
---

## GENERAL INFORMATION

### THREE SCENE VIEW FORMATS: (Accessible from the context menu or from the navigation sidebar)

- LIST VIEW: Full clone of OBS's native scenes panel.
- COLUMNS VIEW (Multiview):
    - Optional live scene previews.
    - Vertical ordering with reflow of the collapsed cards.
- GRID VIEW (Multiview):
    - Optional live scene previews.
    - Horizontal ordering.
        
### NAVIGATION SIDEBAR

- Button in the footer to show/hide the navigation sidebar.
- Switches between the 6 available tabs (7 colored buttons).
- If the tab in use is hidden, the 3 dots blink in the color of the tab in use.
- 3 view mode buttons (List · Columns · Grid).

![Navigation sidebar1](images-readme/Lista1.png)
![Navigation sidebar2](images-readme/Lista2.png)

### FIXED 7-TAB SYSTEM:
- Navigate through the tabs in the SIDEBAR and in the CONTEXT MENU.
- Own scene order per tab.
- An empty tab stays INACTIVE and off (except "All" (gray), always active).

### CONTEXT MENU: (Active in all 3 scene view modes)
- Duplicate.
- Add scene.
- Copy/paste filters.
- "in tab" option: Checkbox for the 6 colored tabs.
- Rename: inline (F2 / double click / menu, with empty/duplicate name validation).
- Delete: (Del/menu, native confirmation).
- Sort: Move up/down.
- Open scene projector.
- Save scene screenshot.
- Filters.
- Override transition.
- Show in Multiview (OBS's native Multiview).
- View mode: List/Columns/Grid.
- Developer signature.

### SCENES IN THE MULTIVIEW MODES:
- Editable scene name.
- Scene preview with a show/hide button.
- 7 colored buttons to add/remove the scene to/from tabs and as indicators of tab membership. If the scene is added to the blue and yellow tabs, those colors will appear lit.
- PER-SCENE TRANSITIONS:
    - Each Scene has a transition selector with the available transitions and a duration modifier in "ms", as well as access to the transition's properties if the transition has any.
    - "To Program": Sends the chosen scene directly to Program with the chosen transition.

![Multiview](images-readme/Multivista1.png)

## MISCELLANEOUS
- In addition, you can drag and drop scenes in any view mode.
- If you use an OBS theme that colors the Preview and Program tabs, the plugin's cards take on that color. If your theme does not color the tabs, they will use green for Preview and red for Program by default.
- Selection: program/preview depending on Studio Mode inactive/active.
- Optimized performance: scene previews run at ~30 fps with per-display throttle; and previews are not rendered when collapsed.
- Icons and texts that adapt to OBS's light/dark theme.
- Original plugin icons.
- ANIMATED TRANSITIONS for:
    - Expanding/collapsing scenes.
    - Expanding/collapsing the navigation menu.
- Switch in the footer to "Expand/collapse the side menu".
---

## 📜 PERSONAL NOTE
This plugin is and will always be FREE. It’s my way of thanking the community for all the contributions from which I’ve learned so much in my projects.