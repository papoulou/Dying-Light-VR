# 🧟 Dying Light VR — Vulkan Edition

![Dying Light VR Mod Launcher — sunset over the rooftops of Harran](assets/branding/banner.png)

**AI-assisted development with OpenAI Codex** · [Continue the DXVK adaptation — developer guide](docs/DXVK-HANDOFF.md)

**[Download the Windows x64 launcher v2.5.0](https://github.com/papoulou/Dying-Light-VR/releases/download/portable-v2.5.0/Dying-Light-VR-Portable-V2.5.0.exe)**

Based on [bymodify-ux's Dying Light VR v1.2](https://github.com/bymodify-ux/Dying-Light-VR/releases/tag/v1.2). This edition combines the updated VR controls and objective markers with DXVK, OpenXR and per-eye anti-aliasing. The launcher includes all mod files and supports French and English.

**Upgrading from 2.4.1?** Close the game, run the new EXE and confirm installation in your existing Steam folder. Keep the backup folder in place. Tested in single-player on Quest 3 with Virtual Desktop. Co-op compatibility is unverified.

*One launcher. One installation. Full immersion.*

---

## 🚀 Welcome to Dying Light VR

Dying Light VR is a dedicated launcher designed to bring the original Dying Light into Virtual Reality using the power of **Vulkan and DXVK**.

Forget complicated installations, manual DLL replacements and endless configuration files. The launcher handles the setup for you.

**Simply download, install, launch and survive.**

## ✨ Key Features

- **Vulkan rendering** — Powered by DXVK.
- **Automated installation** — Required mod files and dependencies are installed automatically.
- **NVIDIA DLSS Super Resolution** — Optional per-eye upscaling on GeForce RTX GPUs, with four quality modes and a choice of presets K and M.
- **OpenXR integration** — Designed for modern VR runtimes.
- **Side-by-Side (SBS) stereoscopic rendering** — Both eyes are rendered for each stereo frame, delivering immersive 3D without Alternate Eye Rendering (AER).
- **Performance-focused architecture** — Built with VR performance in mind.
- **Dedicated launcher** — Simplified installation and configuration.
- **No manual DLL installation required.**

## 📥 Installation

1. Download the latest launcher from the [Releases](https://github.com/papoulou/Dying-Light-VR/releases) page.
2. Run the launcher.
3. Follow the installation instructions.
4. Let the launcher install and configure the required components.
5. Put on your VR headset and launch the game.

**That's it. The launcher takes care of the rest.**

## VR controls

See the [controller layout and holsters](assets/branding/controls.png) or open the [full upstream v1.2 controls guide](README-upstream.md#controls). Use the installation instructions above for the Vulkan Edition.

## 🎛️ Choosing your image quality

The launcher defaults to **SMAA ×2** on a fresh install. This applies two spatial anti-aliasing passes per eye at the selected resolution.

To use **NVIDIA DLSS Super Resolution** on a GeForce RTX GPU, close the game and open the launcher.

1. Under **Anti-aliasing** (*Anticrénelage*), select **DLSS Quality**, **DLSS Balanced**, **DLSS Performance** or **DLSS Ultra Performance** (shown as *DLSS Ultra perf.*).
2. Choose **K** or **M** under **DLSS preset** (*Preset DLSS*).
3. Click **Apply** (*Appliquer*), confirm the changes, then select **Play in VR** (*Jouer en VR*).

DLSS reconstructs each eye separately from a lower internal resolution before the game draws the HUD. Both eyes still render every stereo frame. This feature is independent of NeuralRenderingVR and does not generate extra frames.

**Verify DLSS in the log**

After loading a game, open `dlvr_bootstrap.log` in the game folder. Look for `UPSCALING LIVE` to see the actual input and output resolutions, then check for successful `[VKNGX]` evaluations for both `eye 0` and `eye 1` with `submit=00000001`.

## 🖥️ Rendering Architecture

```
Dying Light (DirectX 11)
          ↓
      DXVK / Vulkan
          ↓
   Per-eye SMAA ×2 or DLSS
          ↓
   SBS Stereoscopic Rendering
          ↓
        OpenXR
          ↓
       VR Headset
```

## 🛠️ Under Active Development

This project is continuously evolving, with ongoing work focused on:

- VR performance optimization.
- Image quality improvements.
- Reduced rendering latency.
- Improved frame pacing.
- Reduced visual artifacts.
- Enhanced VR immersion.

## ⚠️ Requirements

- A legitimate copy of Dying Light 1.
- A Vulkan-compatible graphics card.
- An OpenXR-compatible VR headset and runtime.
- Windows.

This is an experimental, unofficial VR modification. Performance and compatibility may vary depending on your hardware.

## 💬 Feedback & Bug Reports

Found a bug? Have a suggestion?

Feel free to open an issue on GitHub. Community feedback is welcome and helps improve the project.

## ⚖️ Disclaimer

This is an unofficial fan-made project and is not affiliated with Techland. The original game is required and is not included.

---

**GOOD NIGHT. GOOD LUCK.**

*This time, you're really inside Harran.*
