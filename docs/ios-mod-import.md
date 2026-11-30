# iPad mod imports

Before tapping **Play game** on the app's startup screen, tap **Import mods** and choose a downloaded file in Files. Reopen the app to return to this screen after playing. Importing is only available while the engine is stopped, so it cannot change a running game's object set.

Supported inputs:

- Locomotion `.DAT` objects, including vehicles and bridges.
- Locomotion `.SC5` scenarios.
- `.zip` archives containing either or both. Subfolders and accompanying documentation are allowed.
- `.olmod` files: the same ZIP format with a different extension. No special manifest is required.

Rusted Warfare `.rwmod` content, loose artwork, executable plugins, and other games' assets are not compatible. Objects must already use the Locomotion object format; the importer does not convert them.

After importing, tap **Play game**. Imported scenarios appear in New Game. New vehicles, bridges and other objects are available in the scenario editor's object selection. Importing does not automatically add objects to an existing save, bypass invention dates, or increase the engine's object limits. A scenario or object may require additional objects supplied separately by its author.

Imports go into separate, immutable packs under the app's user-data `Mods` folder. Original game files and existing packs are not overwritten. The app checks ZIP structure, supported file checksums and resource limits, stages the whole pack, then publishes it with one directory rename. Failed imports are discarded. Reimporting the same content reports that it is already installed.

This first version has no in-app pack removal or enable/disable screen. ZIP support covers ordinary stored and deflated archives; encrypted, multipart and ZIP64 archives are unsupported. Limits are 256 MB per package, 32 MB per supported file or decoded object, 512 MB expanded total, and fewer than 10,000 archive entries.

Local verification includes malformed archive tests and a native engine probe that imports a private bridge fixture and scenario, discovers the bridge in the object index, and starts the imported scenario. No original game assets are included in the source or review archive. Native Files-picker behavior and third-party compatibility still require iPad testing.
