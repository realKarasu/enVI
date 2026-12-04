# enVI

An Xbox Series compatibility layer for Windows PCs (AMD build, RX 6000 and newer), with its own mod menu.

- **Emulator** (repository root): based on jaxe (AMD), whose original repository is no longer online. Its last upstream state is kept on the `upstream-amd` and `upstream-nvidia` branches.
- **Mod menu** (`menu/`): the VIper mod menu and the ScriptHook VI trainer, merged here with their history from the former enVI-menu repository. See [menu/README.md](menu/README.md).

Controllers: Xbox pads through XInput, and DualSense / DualSense Edge read directly over USB or Bluetooth (no DS4Windows needed). Set `JAXE_DUALSENSE=0` if a wrapper already shows the DualSense as an Xbox pad.

Bring your own game folder; nothing from the game is in this repository (see [docs/asset-policy.md](docs/asset-policy.md)).

Licensed under GPL-3.0, see [LICENSE](LICENSE).
