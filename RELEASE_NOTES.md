Part of the macOS and Linux versions of the [Dark Corners of the Earth Launcher](https://github.com/coreydwillis/DCotE-Launcher), and of the Mod Studio Flatpak. It can't be used on its own.

Based on [Alyx-ML's native macOS version](https://github.com/Alyx-ML/Call-of-Cthulhu-Dark-Corners-of-the-Earth-MacOS-Metal) 1.6.0, built on Recomp-Framework by NightSightProductions (MIT). `CoC-Recomp` and `MTSR` are Alyx-ML's work and have no license yet. We're asking for one. The Xbox lighting shaders and several fixes follow [CoCFix](https://github.com/cerwym/CoCFix) by cerwym (MIT).

It has no game files. It makes the game code on the player's computer from their own copy.

Changes since 1.6.0-15 (the versions in between were not published):

- Controller: optional gyro lean and aim for DualShock 4 and DualSense (off by default; one mode at a time; sensitivity and invert settings)
- Controller: deadzone, response curve and rumble strength settings
- PsyNet v2.8.0 join proof token, host secret and terminal replies
- Registration state is cleared when a room closes or an update is required
- Recompilation coverage report by game area

Gyro is not yet tried on a real controller on macOS or Linux.
