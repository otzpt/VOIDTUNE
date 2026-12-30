# Changelog

## Unreleased

### Fixed
- Startup no longer says it could not undo a removed tweak when the value was already gone
- The portable version could not update itself from a folder with an accent or an apostrophe in its path
- The standalone exe closed to update itself but stayed on the old version. It now links to the download instead
- A failed update reopened the app without saying so. It now shows what went wrong
- Registry Diff copied commands that could not be pasted into a Tweak Lab block, failed on removed values, expanded %VARIABLES% and mishandled default values. It now copies one line and says how many changes it left out
- Tweak Lab registry blocks failed when the text had a space in it

### Security
- Registry Diff did not quote values without spaces. A registry value written by another program could add its own command to the copied text, which then ran as administrator if saved as a tweak

## 0.8.22 - 2026-12-26

### Added
- A separate native Linux program in `linux/`: a terminal command and a GTK 4 window that show temperatures, fans, clocks, power and memory, and change a few settings the Linux kernel documents. Changes last until a restart, and one button undoes them

### Fixed
- Group svchost Processes reverted to a 380000 KB threshold instead of removing the value
- Startup repair now restores the minimum processor state and core parking ranges that the old ZENITH script locked for every power plan (min state 100-100, parking 0-0)
- Startup repair removes the values left behind by the tweaks removed in 0.8.21, including the NVIDIA values that landed on the AMD iGPU key
- Running a Restore reset now re-checks the tweaks it undid, so they no longer show as applied until the next launch. Tweaks that can't be read back (powercfg, netsh, PowerShell) still keep their old state
- Two dialogs could try to open at once, and the second one failed. That could skip the list of failed tweaks or the restart question after applying, or leave an Extreme switch on without applying it. Dialogs now wait for each other
- Closing the Extreme confirmation could flip the switch of a different tweak if the list had changed behind it
- The DevTools process monitor could stop updating if its Live switch fired while the page was still loading

### Security
- Tweak scripts ran elevated from the user's temp folder, where another program could replace them first. They now run from a new folder that only administrators can access
- Updates were downloaded to and installed from the temp folder. They now use a new folder that only administrators can access

### Changed
- De-prioritize Background Processes now only lowers SearchIndexer. Idle priority on sihost, ctfmon and fontdrvhost made the desktop and typing lag under load; startup repair removes those values

### Removed
- 34 tweaks with no proven benefit. Checked against the binaries, policy files and stock power plans of a Windows 11 install, and Microsoft's documentation. Startup undoes them once for anyone who had them applied
  - Had no effect: No Power Throttling (wrong registry path), DWM Flush Rate (no DWM binary contains the value), No Thumbnail Cache (not read by Explorer), Disable Animations (only the settings dialog reads it), Prefer P-Cores (not a documented setting, no sign the kernel reads it), AMD GPU Deep Sleep Off (not in the AMD driver checked), AMD Chill Off (wrote an old control panel key)
  - Already the default: Win32 Priority Separation, Perf Boost Mode, GPU Priority 8, Enable Write Cache, StorAHCI MSI Mode
  - Multimedia scheduler values that only affect threads registering with MMCSS, some documented by Microsoft as unused: MMCSS Responsiveness, MMCSS Games, CPU Priority Games, MMCSS Audio, No Network Throttling
  - Meant for driver debugging or undocumented: TDR Delay, Direct Flip, AMD ULPS Off, AMD No Energy Driver
  - Claimed a gain without evidence: No Overlay Hooks, Fullscreen Optim Off, Disable RSC, Low-Latency UDP, AMD Boost Max, Laptop AC Performance, Disable Superfetch, Disable Cortana
  - NTFS folklore: NTFS Optimization, No 8.3 Names, NTFS Disable Encrypt, NTFS Large MFT, Disable NTFS Journal (forces a full volume rescan)
- Restore Visual FX, which only undid Disable Animations
- Timer resolution from the latency report. It took points off for normal idle behaviour and recommended a tweak that no longer exists
- DevTools checks that marked old myth values as "OPTIMIZED"
- SysMain from the Gaming service profile
- CPU 100% Min/Max. It wrote minimum processor state 100 into the active plan, usually Balanced, so the CPU stayed at full clocks at idle outside games. The VOIDTUNE Power Plan keeps that setting for game time. Startup repair puts Balanced back to 5% for anyone who applied it

## 0.8.21 - 2026-11-08

### Added
- Telemetry tweaks: minimum diagnostic data policy, advertising ID, typing and inking collection, device census tasks
- Extreme tweaks: disable Inventory and Data Usage services, remove the Copilot app, remove the Widgets host
- Recall removal policy, and a background apps policy alongside the per-user setting
- CPU generation detection. Dual-CCD X3D and 13th/14th gen Intel desktop CPUs get the Balanced-based power plan
- Microcode warning for 13th/14th gen Intel CPUs older than 0x12F
- Startup page reads Task Manager's enabled state, includes 32-bit machine-wide entries, and flags entries and shortcuts whose target is gone

### Changed
- Success is decided from live registry, service and scheduled task state, in both directions, instead of exit codes
- Tweaks whose services and tasks don't exist on this machine are hidden
- Health score counts disk space and pending reboots, and no longer penalizes normal RAM use. Latency score covers disk, memory and network
- Bulk applies back up every registry key they touch. Single toggles keep a rolling backup of their own keys
- The updater checks the published SHA-256 digest and only downloads from this project's releases
- Importing a share code shows its commands and requires confirmation
- settings.json is written atomically and falls back to its previous copy if corrupt

### Fixed
- Apply SAFE ran the Restore page's reset actions alongside the tweaks they undo
- App removal tweaks passed a list to Get-AppxPackage, which always failed silently while reporting success
- A failed revert was marked as reverted
- Reverts that left values behind, including several that restored only the first of a chained set
- MSI mode and write cache reverts forced 0 instead of restoring the previous value
- Normal service profile skipped 21 of the 31 services the Gaming profile disables
- Disk and memory benchmarks measured the page cache and CPU prefetcher
- Update checks reported "up to date" when the check failed

### Removed
- Tweaks whose registry values appear in no Windows binary of build 26200: IRQ8 Priority, Distribute Timers, AMD CPPC Perf, Async Present, D3D12 Independent Flip, Async Compute, No Framebuffer Compression, DWM Queue Size, Audio Enhancements, Exclusive Audio Mode, Audio Logging, and NVIDIA Max Performance, Shader Cache, HDCP Off, PCIe Max Link, No Power Gating
- Optimal Page File, which had no effect under automatic pagefile management
- Duplicates of other tweaks: deb1, deb21, deb40, lat1, p8, bg1, slim14, slim16, slim40
- Apps, Script Runner, Drivers, GPU Health, Privacy pages and the DevTools console

## 0.8.20 - 2026-08-08

### Added
- Standalone signed `.exe` release artifact, alongside the portable ZIP and MSI
- Release workflow: pushing a `v*` tag builds and publishes all three artifacts to a GitHub release

### Fixed
- `GameWatcherService`: reset `_powerGamePid` on `Stop()`, avoiding a stale/reused-PID race on the next `Start()`
- `CommandRunner`: bound the post-exit stdout/stderr read to the same timeout as the process wait, so a grandchild process holding the pipes open can't hang a tweak
- `UpdateService`: capped the self-wait loop in the MSI/portable update swap at 30s instead of waiting indefinitely
- `build.ps1`: checks `$LASTEXITCODE` after `dotnet publish` (`ErrorActionPreference` alone doesn't catch external process failures)
- LICENSE file was truncated to the preamble plus a link; replaced with the full GPL-3.0 text (GitHub's license detector was showing NOASSERTION as a result)

### Removed
- The original PowerShell + WPF edition (`core/`, `modules/`, `ui/`, `VOIDTUNE.ps1`, root `installer/`) — superseded by the WinUI 3 rewrite six weeks earlier, unreferenced by CI, and already out of sync with the shipping app's version number
- Duplicate `docs/CHANGELOG.md`, which was missing the two most recent releases

## 0.8.18 - 2026-07-23

### Fixed
- PS: tweaks could fail with "the term '...ps1' is not recognized" — `CommandRunner` invoked `powershell.exe` by bare name, which on some systems resolves to something other than real PowerShell (App Execution Alias shadowing, PATH ordering). Now invokes the fully-qualified System32 path.
- Reboot-gated tweaks could show as flipped off while scrolling the Tweaks/Startup/Customization lists — a remaining gap in 0.8.15's container-recycling fix. Added a short re-validation delay so a transient recycling artifact isn't mistaken for a real toggle.

## 0.8.17 - 2026-07-10

### Added
- Installer wizard (Welcome -> License -> Progress -> Exit) via WixUI_Minimal; the MSI previously had no authored UI at all
- "Launch VOIDTUNE" checkbox on the installer's finish page, checked by default
- Installer now closes a running VOIDTUNE before installing instead of failing on a locked exe

### Fixed
- MSI-based in-app updates now auto-launch VOIDTUNE when they finish, matching the portable-ZIP update path (previously required clicking through the wizard again and never reopened the app)

## 0.8.16 - 2026-07-08

### Fixed
- Extreme lag applying tweaks — 0.8.14's self-healing fallback retried failed tweaks sequentially in a blocking loop with no progress feedback. Fallback retries now run through the same bounded-parallelism batching as the main pass.

## 0.8.15 - 2026-07-08

### Fixed
- Toggling one tweak could silently apply/revert a different tweak while scrolling the Tweaks/Startup/Customization lists — a WinUI container-recycling race where `Toggled` could fire before a separately-bound `Tag` had caught up. Fixed by reading `DataContext` instead of `Tag`.

## 0.8.14 - 2026-07-07

### Added
- Automatic startup repair: on every launch, checks for known damage signatures from recalled tweaks and removes them without user action
- VOIDTUNE Power Plan — hardware-aware custom power plan (Ultimate-based on desktops, Balanced-based on laptops)
- Game-Time Power Plan — switches to the VOIDTUNE plan only while a game is running
- Tweak Validator (Benchmarks page) — 5x45s stress runs with a statistical verdict on whether tweaks helped, hurt, or made no measurable difference, including a thermal-throttle detector
- Failure logging with one-click GitHub issue report; full log written to `%LocalAppData%\VOIDTUNE\logs\`
- Self-healing fallbacks: when a service tweak is blocked, retries via the equivalent registry write

### Fixed
- "Intel Speed Shift EPP" tweak was disabling turbo boost machine-wide across every power plan, not just the one it targeted (confirmed on real hardware: 350->140 FPS regression). Removed; a "Restore CPU Turbo Boost" tool cleans up the stale override for anyone who applied it.
- "Faster Shutdown & App Kill" (`HungAppTimeout=2000` + `AutoEndTasks=1`) could cause Windows to kill and restart Explorer during routine stalls. Now scoped to shutdown timeouts only.
- "Max performance" power tweaks (CPU min 100%, aggressive boost, GPU max power state) made thermally-limited laptops throttle harder, not run faster. Now desktop-only.

## 0.8.13 - 2026-07-06

### Added
- Automated test suite: catalog-integrity checks, a dangerous-command blocklist, Apply/Revert round-trip tests running in CI
- GitHub Actions CI: every push/PR builds, tests, and validates release packaging
- 4 new tweaks (background process de-prioritization via IFEO, disable Automatic Maintenance wake, disable Fault Tolerant Heap, disable Explorer folder-type auto-discovery)
- 4 new NUCLEAR-tier tweaks (Bluetooth stack, Print Spooler, sensor/biometric services, Remote Desktop)

### Fixed
- 4 duplicate tweaks in the catalog, caught by the new integrity tests

## 0.8.12 - 2026-07-06

### Added
- Authenticode code signing for `VOIDTUNE.exe` and the MSI as part of the release build
- Custom app icon for the WinUI app, MSI, and Add/Remove Programs entry

## 0.8.11 - 2026-07-05

### Fixed
- "Full Reset to Windows Defaults" was deleting the Ultimate Performance power plan (`powercfg -restoredefaultschemes` wipes unlocked custom schemes) and could crash processes holding live sockets (`netsh int tcp/ip reset` reinitializes the Winsock LSP catalog). Replaced with targeted, settings-only resets.
- "Ultimate Performance" tweak detected an already-unlocked plan by matching the literal English string in `powercfg -list` output, which never matched on non-English Windows. Now detects by GUID.
- Removed "Disable Touch Keyboard Svc" — no real benefit (already Manual on most desktops), broke the Win+. emoji picker
- A stale process-affinity mask could inherit down into every child process, including VOIDTUNE itself

### Added
- Apply preview dialog for Apply SAFE / Apply EXTREME, listing every tweak about to run with individual checkboxes
- 7 more process-reducers mirrored from the Services page into the one-click flow

## 0.8.10 - 2026-07-04

### Changed
- Quality-over-quantity pass: every tweak now has to justify FPS/UX/process-count/RAM benefit without a stability tradeoff
- Hardware GPU Scheduling and GPU MSI Mode demoted from SAFE to EXTREME — both help some systems and hurt others
- Auto Game Boost no longer hard-pins core affinity (could hurt 1% lows); priority + EcoQoS-off only

### Removed
- ~27 tweaks that either hurt performance/stability (Force All Cores, GPU Preemption off, C-state disables) or had no measurable effect (most Network tweaks are TCP-only and don't affect UDP game traffic)

### Added
- Group svchost processes (largest single process-count reduction in the catalog), Disable Telemetry Tasks, Disable Background Apps, "Remove Promoted Junk," Block Driver Updates in Windows Update, Faster Shutdown
- "Full Reset to Windows Defaults" (Restore page)

### Fixed
- VOIDTUNE no longer opens a random folder at Windows login (disabled-startup stash was placed inside the real Startup folder)

## 0.8.9 - 2026-07-03

### Added
- Auto Game Boost — detects a running fullscreen game, pins it to the fastest cores, deprioritizes background apps, disables EcoQoS throttling, and restores everything when the game closes
- DevTools: Process Monitor, Registry Diff, Network toolkit, Console presets, Affinity pinner, persistent Tweak Lab with share codes
- Cloudflare DNS, Recall off, Core Parking off tweaks; RAM-gated and hybrid-CPU-gated tweaks

### Fixed
- Startup toggle no longer inverts
- Services page shows the real start type and waits for the stop to complete
- Tweaks that falsely reported "failed" now apply cleanly
- Removed base64-encoded PowerShell (antivirus heuristic trigger)

## 0.8.8 - 2026-07-03

### Added
- Dashboard redesign: health ring, CPU/RAM sparklines, per-drive storage meters, hardware/uptime chips, quick actions including restore-point creation
- Tweaks tab reorganized into 14 color-coded sections
- Search Highlights off, No Startup App Delay, Cloudflare DNS, Disable Core Parking, No Edge Preload, NTFS RAM Boost tweaks

## 0.8.7 - 2026-07-02

### Added
- Customization tab rebuilt as a searchable mod grid with instant toggles
- Tweaks now save and apply live, persisted to `settings.json`
- Developer mode / DevTools (WIP, gated behind a toggle)

### Removed
- Harmful/aggressive tweaks: DPC Watchdog off, HPET disable, Spectre mitigation off
- The entire Nuclear tier from this version (reintroduced later under stricter gating); Privacy tab folded into normal tweaks; camera/mic blocks removed

## 0.8.6 - 2026-07-01

### Fixed
- App-removal, security-tray, NTFS-journal, and CTCP tweaks reported failure for benign reasons (target already in desired state); now best-effort
- PowerShell tweaks sent via base64 `-EncodedCommand`, fixing scripts containing their own quotes

### Added
- Self-elevation fallback if the app is ever started unelevated

## 0.8.5 - 2026-07-01

### Fixed
- Apply could hang indefinitely near the end of a batch — stdout/stderr are now read concurrently with a timeout instead of sequentially with none

### Changed
- Power plans trimmed to one: Ultimate Performance (now activates the plan, not just unlocks it)

## 0.8.4 - 2026-07-01

### Fixed
- Startup toggle could spin into an infinite loop; now updates the entry in place

### Added
- Apply progress dialog with a live progress bar

## 0.8.3 - 2026-06-30

### Fixed
- Startup page crash when toggling an entry (list rebuild deferred until after the event unwinds)
- Registry backup and apply/revert commands now run concurrently (bounded) instead of one at a time

### Changed
- Gaming/Normal service profiles apply in parallel

## 0.8.2 - 2026-06-27

### Added
- Processes tweak category: ~50 reversible tweaks (services, scheduled tasks, per-user service templates, bloatware removal, idle updater disables)
- "Hide Security Tray Icon" tweak (Defender protection stays on)
- Services manager expanded to 37 services

### Removed
- Standalone Processes viewer page — process reduction now lives entirely in the Tweaks tab

## 0.8.1 - 2026-06-27

### Added
- Native C# / WinUI 3 rewrite (Windows App SDK): Mica backdrop, Fluent design, custom title bar
- In-app auto-update (MSI flow for installed users, self-extracting ZIP swap for portable)
- ~150 reversible tweaks including architecture-specific (Intel/AMD/NVIDIA/laptop) entries
- Registry backup before every apply; state persisted to `%LOCALAPPDATA%\VOIDTUNE`
- Portable ZIP and MSI installer builds (WiX v5)

## 0.8 - 2026-06-27

### Added
- One-click tiered apply: SAFE / EXTREME / NUCLEAR / REVERT ALL
- NUCLEAR tab (security-disabling tweaks, all revertible, gated behind confirmation)
- Process grouping by category
- Optimal Page File tweak
- MSI installer: per-machine install, Start Menu/Desktop shortcuts, Add/Remove Programs entry, clean upgrades and uninstall

### Fixed
- XAML failing to load (missing `xmlns:sys` namespace)
- App not starting (source files now saved UTF-8 with BOM)
- Splash screen crash under the compiled `-noConsole` build
- Executable path resolution inside the ps2exe build

## 0.7 - 2026-03-28

### Added
- Driver Info page (version, date, manufacturer, category, CSV export)
- GPU Health page via nvidia-smi
- Full System Latency Checker (6-section report, scored out of 100)
- Architecture-specific tweaks: Intel/AMD CPU, NVIDIA/AMD GPU
- Laptop detection with AC-only performance tweaks

### Fixed
- Chained commands (`&&`) now run correctly
- GUID corruption in registry paths
- GPU Health VRAM total now reads from registry before falling back to WMI (fixed an incorrect 4GB cap on modern GPUs)
- `nvidia-smi` path detection now checks multiple candidate paths instead of one

## 0.6 - 2026-03

### Added
- Initial public release
- Dashboard with health score and bottleneck detection
- Tweaks: CPU, GPU, RAM, Network, Debloat, Power, Latency, Game, Restore
- Privacy tab
- App Installer via winget / Chocolatey
- Services manager with Gaming and Normal presets
- Process Monitor with bloat detection
- Hardware Diagnostics
- Benchmarks: disk, RAM, CPU, network, DNS
- Personalize: dark mode, transparency, accent color, wallpaper, taskbar, animations
- Startup Manager
- Backup & Restore with automatic registry backup
- Script Runner
