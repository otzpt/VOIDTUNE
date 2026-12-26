# VOIDTUNE for Linux

Shows temperatures, fan speeds, clocks, power and memory use, and changes a few CPU settings the kernel documents. There are no sysctl tweaks: a setting is only here if the kernel offers it on your machine.

- `voidtune`: the command
- `voidtune-gtk`: the same in a GTK 4 window

No telemetry, no background service and no network access. The window reads the hardware every 2 seconds while the Overview page is showing, and stops when you minimise it or switch to Tuning. It is drawn on the CPU, which takes about 100 MB less memory than GTK's default; start it with `GSK_RENDERER=ngl` to use the GPU.

## Install

```sh
curl -fsSLO https://raw.githubusercontent.com/otzpt/VOIDTUNE/main/linux/install.sh
sh install.sh
```

The script detects Arch, Void, Debian/Ubuntu, Fedora and distributions based on them, and installs GTK 4 and polkit with the system's package manager. It downloads the released program and checks its SHA-256 checksum. Without a release for your system (ARM, musl) it builds from source instead. Everything else goes to `/usr/local`, except the polkit policy.

Remove it with `sh install.sh --uninstall`, which first undoes your changes.

## Build it yourself

```sh
git clone https://github.com/otzpt/VOIDTUNE
cd VOIDTUNE/linux
sh install.sh --build
```

Or install the packages yourself (gcc, make, pkg-config and the GTK 4 development files), then run `make` and `make install`. `make cli` builds only the command, without GTK.

`make test` runs the program against a fake `/sys`. It never touches your real settings.

## Use

```sh
voidtune                                      # readings
voidtune settings                             # what can be changed here, and to what
sudo voidtune set governor=powersave boost=off
sudo voidtune undo
```

| Setting | What it changes |
|---|---|
| `profile` | Firmware power profile, mostly on laptops (`platform_profile`) |
| `governor` | How the kernel picks the CPU clock |
| `energy` | Hint to the CPU: speed or saving power. Under the `performance` governor only `performance` is allowed |
| `boost` | Clocks above base speed |
| `splitlock` | Slowdown the kernel gives programs that use [split locks](https://docs.kernel.org/admin-guide/sysctl/kernel.html#split-lock-mitigate-x86-only), which includes some games. Off removes it, but lets such a program slow down the whole computer |
| `hugepages` | [Transparent huge pages](https://docs.kernel.org/admin-guide/mm/transhuge.html): `always` can speed up programs that use a lot of memory, and uses more of it |
| `pcie` | PCIe power saving. `performance` turns it off: less delay, more power |

Whether a setting helps depends on your computer and the program, so measure before and after.

Changes last until you restart. The first one saves the original values in `/run/voidtune`, and `undo` puts them all back. The window runs as your user and asks for your password through polkit when you apply.

power-profiles-daemon, tuned, TLP and auto-cpufreq manage the same settings and can overwrite them.

Fan speeds appear only if a kernel driver exposes them. On many desktops that needs the mainboard's sensor module, such as `nct6775`.
