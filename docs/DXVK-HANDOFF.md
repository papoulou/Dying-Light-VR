# Continuing the DXVK adaptation

**AI-assisted development.** papoulou used OpenAI Codex for code, debugging, test automation and documentation. The maintainer tested the VR experience in the headset. Review generated changes against the source, logs and headset output.

## Start from a known version

- Fork baseline: [portable-v2.5.0](https://github.com/papoulou/Dying-Light-VR/tree/portable-v2.5.0), commit `017a3c1`. Upstream: [bymodify-ux v1.2](https://github.com/bymodify-ux/Dying-Light-VR/releases/tag/v1.2), commit `cb1c15d`. The previous fork release was `871291e`. The integration was committed as a single change. Git ancestry alone will miss the upstream import.
- Start a branch with `git switch -c dxvk-work portable-v2.5.0`. Keep this guide available from main. For the next upstream update, review the upstream delta from v1.2 separately from the fork changes. Pay particular attention to swapchain waits, the submit retry policy and Data3 integrity checks.
- The portable launcher embeds the game mod. The user supplies the Steam game, GPU driver, headset and OpenXR runtime. Keep a working release and original file backups before deploying a development build.

## Follow one stereo frame

| Stage | Source and what to inspect |
| --- | --- |
| Game renderer | [dlssflat.cpp](../src/bootstrap/dlssflat.cpp) loads the private DXVK pair from `dlvr/dxvk`. The engine issues D3D11 calls. DXVK 3.2.1 translates them to Vulkan. Keep the system D3D11 runtime available for the headset. |
| Vulkan integration | [DLVR.json](../src/dxvk/layer/DLVR.json) and [lab.cpp](../src/dxvk/layer/lab.cpp) describe the Vulkan layer and device creation. Inspect [interop.h](../src/dxvk/interop.h) and [vkngx.h](../src/dxvk/vkngx.h) for device handles and NGX. |
| Eye resolution and AA | [pakgen.cpp](../src/bootstrap/pakgen.cpp) prepares the engine profile. Compare the final `DW/dlvr_pp.mth` dimensions against the actual inputs in [dlssflat.cpp](../src/bootstrap/dlssflat.cpp). The first estimate can come from the previous launch. The two eyes have separate DLSS state. Native mode uses two spatial SMAA passes. |
| Stereo and pose timing | [ovr2xr.cpp](../src/ovr2xr/ovr2xr.cpp) handles the Oculus-compatible interface, views, frame timing and OpenXR submission. Preserve both eyes per frame, their distinct projections and the matching pose timestamps. |
| VDXR handoff | [v21_bridge.h](../src/ovr2xr/v21_bridge.h) creates a native D3D11 device on the adapter requested by OpenXR. Read `start`, `init` and `send` alongside [share.h](../src/ovr2xr/share.h). Follow the shared texture, keyed mutex, `CopyResource`, `Flush` and swapchain release. Check both device ownership and completion before reusing a surface. |
| Installer | [Deploy.cs](../portable/Deploy.cs) owns the archive, profile, backup index and rollback. [Program.cs](../portable/Avalonia/Program.cs) checks the installed hashes and handles FR/EN. |

The shipping VDXR path uses a D3D11 OpenXR graphics binding. A separate Vulkan OpenXR probe displayed stereo test markers. That experiment did not replace the shipping bridge. A Windows mirror effect alone does not demonstrate that either headset view changed.

## Build locally without deploying

Use Windows x64, Visual Studio 2022 C++ tools, CMake, vcpkg with [the manifest](../vcpkg.json), Vulkan headers, the NVIDIA DLSS SDK, FidelityFX SDK 2.3.0 and the [Oculus headers](../third_party/OVR/README.md). See [upstream build notes](../README-upstream.md). Set the environment variables below to your own SDK roots. Run from the repository root in PowerShell.

```powershell
cmake -S . -B b/native -G "Visual Studio 17 2022" -A x64 `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  "-DDLVR_NGX_SDK=$env:DLSS_SDK" `
  "-DDLVR_FFX_SDK=$env:FSR_SDK/Kits/FidelityFX" `
  "-DDLVR_VK_INCLUDE=$env:VULKAN_SDK/Include" `
  -DDLVR_BETA_BUILD=ON -DDLVR_GAME_DIR=OFF
cmake --build b/native --config Release --target xinput1_3 LibOVRRT64_1 dlvr_lab
```

Keep automatic deployment disabled. Stage the two proxy DLLs at the game root and `dlvr_lab.dll` under `dlvr/dxvk/ngx` only after closing the game and backing up the files. Keep the matching DXVK pair, layer manifest and Data3 pack together. The upstream installer has a different layout.

### Rebuild or change the portable EXE

Follow [portable/README.md](../portable/README.md) with Python 3 and .NET 10. [prepare.py](../portable/prepare.py) verifies the published EXE and extracts its embedded payload. This reproduces the launcher inputs using existing binaries. It does **not** package newly compiled native DLLs automatically.

1. For a changed native build, prepare the original archive first. Replace the three DLLs at the paths above in a staging archive. Preserve case, forward slashes and all metadata entries. Do not copy a live game folder into a release.
2. For Data3 changes, preserve both SMAA passes, the no-bloom variant and upstream tutorial and marker changes. Update [layout checks](../src/bootstrap/fixed_data3_layout.h), [whole-file MD5](../src/bootstrap/fixed_data3_md5.h) and the [test](../src/tests/data3_md5_test.cpp) before rebuilding. The v2.5.0 pack MD5 is `4605986abcc37f8f57ec41dcac4db899`. Verify the compiled DLL recognizes it at runtime.
3. Refresh [manifest.sha256](../portable/manifest.sha256), the generated `b/portable25/Hash.cs` archive digest and count, `Deploy.Stable`, `Base12` and the launcher's `Ready()` checks. Count entries using `Deploy.Resource` rules. Version 2.5.0 has 162 ZIP entries and 158 deployable resources including `@video`. Update backup migration for a changed file set.
4. Publish locally, run `--preview` and `--preview --en` in separate directories, then verify the EXE alone. Refresh the EXE hash, embedded archive offset, length and digest in the extraction script for each release. The current script is pinned to 2.5.0. No complete source-only repack script is included.
5. Test clean installation, upgrade and restoration in a disposable fixture. For a 2.4.1 index, omit only the six paths in `Base12`. Three older files also live under `DW/Data`. Verify existing files by hash after restore. A leftover empty directory may trigger confirmation on the next install.

## Validate changes in VR

Use solo play, the same save and viewpoint, and one setting change per run. Record GPU, driver, runtime, refresh rate, render scale, SSW and AA mode. Keep the game closed while changing binaries. In the launcher, **Reinstall** reapplies VR. **Tools → Restore original backup** restores the indexed files. Files added manually outside that index need separate review.

| Check | Evidence |
| --- | --- |
| Startup | In `dlvr_bootstrap.log`, verify the Data3 verdict is `OURS` and the layout matches. In `dlvr_ovr2xr.log`, look for `DXVK render device / native VDXR session active`. Investigate global DXVK overrides if the native device check fails. |
| DLSS | In the bootstrap log find `UPSCALING LIVE`, actual dimensions, the NVIDIA preset for the selected mode and successful `[VKNGX]` submissions for eyes 0 and 1. Check both again after changing resolution. |
| Stereo | Check depth, head turns, HUD, objective markers and edge artifacts inside the headset. Record menu and loading separately. A mirror capture cannot validate stereo. |
| Timing | Collect at least three 600-frame gameplay windows. Compare achieved frame time, engine, submit, xrWaitFrame and xrEndFrame. These are elapsed timings. To attribute GPU work, add timestamp queries on the relevant graphics queues and collect them asynchronously. Avoid forcing idle waits for measurement. |

**Reference observation** — Quest 3, Virtual Desktop / VDXR at 72 Hz, SSW off, NeuralRenderingVR off, mirror off, 90% scale, DLSS Balanced M. The observed per-eye path was 1428 × 1538 to 2456 × 2644. Three gameplay windows averaged about 47.5 FPS (21.1 ms). This is one session, without a matched comparison to 2.4.1. Co-op and other runtimes remain unverified.

## Suggested next task

Measure the shared-texture transfer and synchronization in `send` before considering direct Vulkan submission. Compare the same scene with native SMAA and DLSS. Preserve the stable bridge as a fallback. Report the exact commit, settings, per-eye dimensions, timings and visual regressions with each change. Remove local paths and account identifiers from shared logs.
