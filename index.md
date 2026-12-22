---
title: Home
description: "Native macOS and Linux static recompilation of Call of Cthulhu: Dark Corners of the Earth used by the Dark Corners of the Earth Launcher."
---

<div class="hero">
  <div class="hero-header">
    <img class="hero-icon" src="{{ '/CoC-Recomp/icon.png' | relative_url }}" alt="DCoTE Recomp icon">
    <div>
      <span class="hero-badge">Native macOS (Metal) &amp; Linux (SDL3 + DXVK / Vulkan)</span>
      <h1>DCoTE Recomp</h1>
    </div>
  </div>
  <p class="hero-lead">
    Static recompilation runtime that runs <em>Call of Cthulhu: Dark Corners of the Earth</em> natively on macOS and Linux inside the Dark Corners of the Earth Launcher. Fork of Alyx-ML's macOS recompilation built on Recomp-Framework. No game files are included.
  </p>
  <div class="hero-actions">
    <a class="btn btn-primary" href="{{ site.launcher_site }}">Download via DCoTE Launcher</a>
    <a class="btn btn-secondary" href="{{ '/CoC-Recomp/STATUS.html' | relative_url }}#coverage-at-a-glance">Compatibility Status</a>
  </div>
</div>

> **Not for standalone use:** To play on macOS or Linux (including Bazzite and SteamOS), download the [Dark Corners of the Earth Launcher]({{ site.launcher_site }}), which bundles `DCotE-Recomp` and manages all settings. For a standalone macOS app without the launcher, see [Alyx-ML's upstream project](https://github.com/Alyx-ML/Call-of-Cthulhu-Dark-Corners-of-the-Earth-MacOS-Metal).

## How It Works on Linux and macOS

* **Linux:** Uses the same static recompilation and gameplay fixes with **SDL 3** for windowing/audio and **DXVK (Vulkan 1.3)** for Direct3D 9 graphics. Tested on Bazzite with AMD GPUs through both `DCotE-Launcher` and `DCoTE-mods`.
* **macOS:** Runs natively on Apple Silicon (macOS 26+) with Direct3D 9 translated directly to Metal (no Rosetta or Wine).
* **GOG release required:** Verifies `Engine/CoCMainWin32.exe` against the GOG release SHA-256 (`f562e71e050565775f3bcf0ddbcec07fdac0deda4491ef98c956437ab61b13fe`) and translates your copy locally on first launch.

## Save, Settings, and Log Paths

| Platform | Path |
| :--- | :--- |
| **Linux (tarball / native)** | `~/.local/share/dcote-recomp` |
| **Linux (SteamOS / Bazzite Flatpak)** | `~/.var/app/io.github.coreydwillis.DCoTELauncher/data/dcote-recomp` |
| **macOS** | `~/Library/Application Support/DCoTE Recomp` |

## Documentation

<div class="card-grid">
  <a class="card" href="{{ '/CoC-Recomp/STATUS.html' | relative_url }}#coverage-at-a-glance">
    <h3>Status &amp; Compatibility</h3>
    <p>Coverage by game area, with measured results and links to the underlying checks.</p>
  </a>
  <a class="card" href="{{ '/CoC-Recomp/MTSR/INTEGRATION.html' | relative_url }}">
    <h3>MTSR Integration</h3>
    <p>Technical notes on upscaling and Metal/Vulkan rendering integration.</p>
  </a>
  <a class="card" href="{{ '/CONTRIBUTING.html' | relative_url }}">
    <h3>Contributing</h3>
    <p>Repository structure (<code>main</code> vs <code>upstream</code> tracking Alyx-ML), rules, and PR guidelines.</p>
  </a>
  <a class="card" href="{{ site.launcher_site }}">
    <h3>DCoTE Launcher Docs</h3>
    <p>Installation instructions for Bazzite, SteamOS, Linux distros, macOS, and Windows.</p>
  </a>
</div>
