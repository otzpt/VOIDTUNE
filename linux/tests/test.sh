#!/bin/sh
# Runs the command against a fake /sys, /proc and /run. Nothing on the real system is touched.
set -eu
BIN=$(realpath "$1")
BASE=$(mktemp -d)
trap 'rm -rf "${BASE:?}"' EXIT

fail() { echo "FAIL: $1" >&2; exit 1; }
is()   { [ "$(cat "$T$1")" = "$2" ] || fail "$1 is '$(cat "$T$1")', expected '$2'"; }
no()   { if "$BIN" "$@" >"$T/out" 2>&1; then fail "should have failed: $*"; fi; }
put()  { mkdir -p "$T$(dirname "$1")"; printf '%s\n' "$2" >"$T$1"; }

# Each case gets its own empty tree.
empty() { T=$(mktemp -d "$BASE/XXXXXX"); export VOIDTUNE_ROOT="$T"; mkdir "$T/run"; }

CPU=/sys/devices/system/cpu/cpufreq
two_cores() {
    empty
    for p in 0 1; do
        put $CPU/policy$p/scaling_governor powersave
        put $CPU/policy$p/scaling_available_governors "performance powersave"
        put $CPU/policy$p/energy_performance_preference balance_performance
        put $CPU/policy$p/energy_performance_available_preferences "default performance balance_performance power"
        put $CPU/policy$p/scaling_cur_freq 3000000
    done
}

# A change reaches every core, and undo restores the values from before the first change.
two_cores
put $CPU/boost 1
"$BIN" set governor=performance energy=power boost=off >/dev/null
is $CPU/policy0/scaling_governor performance
is $CPU/policy1/scaling_governor performance
is $CPU/policy1/energy_performance_preference power
is $CPU/boost 0
"$BIN" set governor=powersave boost=on >/dev/null
"$BIN" set boost=off >/dev/null
"$BIN" settings | grep -q 'Changed since boot' || fail "settings does not report the change"
"$BIN" undo >/dev/null
is $CPU/policy0/scaling_governor powersave
is $CPU/policy1/energy_performance_preference balance_performance
is $CPU/boost 1
[ ! -e "$T/run/voidtune/original" ] || fail "undo left its state behind"
[ "$("$BIN" undo)" = "Nothing to undo" ] || fail "second undo"

# Different values per core are shown as mixed, and each core gets its own value back.
put $CPU/policy1/scaling_governor performance
"$BIN" settings | grep -q 'governor *mixed' || fail "mixed not shown"
"$BIN" set governor=powersave >/dev/null
"$BIN" undo >/dev/null
is $CPU/policy0/scaling_governor powersave
is $CPU/policy1/scaling_governor performance

# Values and names the kernel doesn't offer never reach a file.
two_cores
put $CPU/boost 1
no set governor=turbo
no set boost=1
no set fan=9
no set governor
no set
no nonsense
is $CPU/policy0/scaling_governor powersave
[ ! -e "$T/run/voidtune/original" ] || fail "a refused change saved state"

# If one core fails, the cores already changed go back. Root ignores file modes, so skip it there.
if [ "$(id -u)" != 0 ]; then
    two_cores
    chmod a-w "$T$CPU/policy1/scaling_governor"
    no set governor=performance
    is $CPU/policy0/scaling_governor powersave
    grep -q 'cannot write' "$T/out" || fail "wrong message: $(cat "$T/out")"
fi

# Undo runs as root: its saved values must not be writable by others, whatever the caller's umask,
# and it must refuse to write anywhere else.
two_cores
(umask 0; "$BIN" set governor=performance >/dev/null)
[ "$(stat -c %a "$T/run/voidtune/original")" = 644 ] || fail "saved values are writable by others"
[ "$(stat -c %a "$T/run/voidtune")" = 755 ] || fail "state folder is writable by others"
put /etc/victim safe
echo "/etc/victim=owned" >>"$T/run/voidtune/original"
echo "$CPU/policy0/../../../../../../etc/victim=owned" >>"$T/run/voidtune/original"
no undo
is /etc/victim safe
is $CPU/policy0/scaling_governor powersave

# Files that list every choice and mark the current one in brackets.
empty
put /sys/kernel/mm/transparent_hugepage/enabled "[always] madvise never"
put /sys/module/pcie_aspm/parameters/policy "[default] performance powersave powersupersave "
put /proc/sys/kernel/split_lock_mitigate 1
"$BIN" settings | grep -q 'hugepages *always$' || fail "current choice not read"
"$BIN" settings | grep -q 'allowed: default performance powersave powersupersave$' || fail "choices not read"
no set hugepages='[always]'
"$BIN" set hugepages=never pcie=performance splitlock=off >/dev/null
is /sys/kernel/mm/transparent_hugepage/enabled never
is /sys/module/pcie_aspm/parameters/policy performance
is /proc/sys/kernel/split_lock_mitigate 0
"$BIN" undo >/dev/null
is /sys/kernel/mm/transparent_hugepage/enabled always
is /sys/module/pcie_aspm/parameters/policy default
is /proc/sys/kernel/split_lock_mitigate 1

# Intel's file is inverted: no_turbo=1 means boost off.
two_cores
put /sys/devices/system/cpu/intel_pstate/no_turbo 0
"$BIN" set boost=off >/dev/null
is /sys/devices/system/cpu/intel_pstate/no_turbo 1
"$BIN" undo >/dev/null
is /sys/devices/system/cpu/intel_pstate/no_turbo 0

# Readings: units, a hot sensor, an unconnected one, two chips of one kind, a battery.
two_cores
H=/sys/class/hwmon
put $H/hwmon0/name k10temp; put $H/hwmon0/temp1_label Tctl; put $H/hwmon0/temp1_input 93000; put $H/hwmon0/temp1_crit 95000
put $H/hwmon0/temp2_input -128000
put $H/hwmon1/name nvme; put $H/hwmon1/temp1_input 40000; put $H/hwmon1/device/model "KINGSTON X   "; put $H/hwmon1/temp2_input 99000
put $H/hwmon4/name amdgpu; put $H/hwmon4/power1_input 45000000
put $H/hwmon2/name nvme; put $H/hwmon2/temp1_input 41000
put $H/hwmon3/name hp; put $H/hwmon3/fan1_input 2200; put $H/hwmon3/power1_input 15500000
put /sys/class/power_supply/BAT0/capacity 80; put /sys/class/power_supply/BAT0/status Discharging
put /proc/pressure/memory "some avg10=30.00 avg60=25.00 avg300=1.00 total=1"
put /proc/77/comm tuned
"$BIN" status >"$T/out"
for want in 'Temperature *93 °C' 'KINGSTON X *40 °C' 'SSD 2 *41 °C' 'Package power *45.0 W' '2200 RPM' '15.5 W' '80 %, Discharging' '3.00 GHz' 'close to its 95' '25 % of the last minute' 'tuned is running'; do
    grep -q "$want" "$T/out" || { cat "$T/out"; fail "status is missing: $want"; }
done
if grep -q -- '-128' "$T/out"; then fail "unconnected sensor shown"; fi
if grep -q '99 °C\|No case or CPU fan' "$T/out"; then fail "extra drive sensor or wrong fan note"; fi

# A separate AMD card has a power cap, and its power is its own. Without fans there is a note.
rm "$T$H/hwmon3/fan1_input"; put $H/hwmon4/power1_cap 200000000
"$BIN" status >"$T/out"
grep -q 'Package power' "$T/out" && fail "card power shown as CPU power"
grep -q 'No case or CPU fan' "$T/out" || fail "no fan note"

# An empty system must not crash anything.
empty
"$BIN" status >/dev/null
"$BIN" settings >/dev/null
echo "all tests passed"
