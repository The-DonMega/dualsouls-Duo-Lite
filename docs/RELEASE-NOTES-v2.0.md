# v2.0

First release of the Retroid Pocket Duo Lite version, based on igawa6's dualsouls v1.0.3.

## New
- Options → Video: top screen resolution (960x540, 1280x720, 1920x1080), frame rate cap (30, 45, 60) and bottom
  screen resolution (960x720, 1280x960). Defaults: 1280x720, 45, 960x720.
- Multithreaded rendering.
- Bottom-screen layout for the 4:3 panel, with larger text and icons and even margins.
- Black background on the bottom screen.
- The hub checks this repository for updates.
- Separate app: "Hollow Knight DSL", `duolite.dualsouls`. It installs next to the original.

## Fixed
- Saving failed after the first save on devices whose storage does not support hard links.
- Text on the Inventory and Charms tabs was drawn too thin.
- Long item descriptions ran into the tab row.
- The button prompt under an item name was not always level with its button.
- The frame rate and battery readout sat lower than the tab names.
- Long area names ran past the right margin.

## Known issues
See the README.

## Installing
Uses the game data patch from dualsouls v1.0.3. The app has its own data folder, so the game data has to be built
or installed for it even if the original app is already set up. Saves can be moved with Save Files on the hub.
