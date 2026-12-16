<h1 align="center">⚔️ ARES kernel · Linux 6.1 for the RedMagic 10 Air</h1>

<p align="center">
  <b>nubia NX779J (<code>qvymir</code>) · Snapdragon 8 Gen 3 (SM8650 "pineapple") · Android 16 GKI</b><br>
  <a href="https://github.com/Echeance/NX779J_crDroid">ROM</a> ·
  <a href="https://github.com/Echeance/android_kernel_nubia_sm8650-modules">vendor modules</a> ·
  <a href="#backports-from-newer-kernels">backports</a> ·
  <a href="#build">build</a>
</p>

<p align="center">
  <img alt="Linux" src="https://img.shields.io/badge/Linux-6.1.195_LTS-8B0000?style=for-the-badge&logo=linux&logoColor=white">
  <img alt="GKI" src="https://img.shields.io/badge/ACK-android14--6.1--lts-B87333?style=for-the-badge&logo=android&logoColor=white">
  <img alt="Root" src="https://img.shields.io/badge/KernelSU-v3.3.1_built--in-2b2b2b?style=for-the-badge">
  <img alt="SELinux" src="https://img.shields.io/badge/SELinux-enforcing-2b2b2b?style=for-the-badge">
</p>

The kernel of [**crDroid / Ares for the RedMagic 10 Air**](https://github.com/Echeance/NX779J_crDroid), branch
**`qvymir`**. It starts from the excellent [nubia-sm8650-devs](https://github.com/nubia-sm8650-devs) kernel
(Android Common Kernel 6.1 + Qualcomm SM8650 BSP + ZTE/nubia sources, made for the RedMagic 9 Pro) and adds:

- an update to the **latest 6.1 LTS (6.1.195)** through the official `android14-6.1-lts` ACK branch;
- **features backported from Linux 6.2 → 6.14**, each one measured on the phone, each one switchable at runtime;
- the NX779J bits: touch panel, RGB LED, built-in KernelSU, power and network tuning.

> Nothing of the vendor stack is lost: every Qualcomm/ACK vendor hook, WALT, the camera, modem, GPU and Wi-Fi
> drivers stay exactly as they are. An upgrade must be **transparent**: no feature or optimisation is dropped unless
> upstream does better.

---

## At a glance

| | |
|---|---|
| Base | ACK `android14-6.1` + Qualcomm SM8650 + nubia (via nubia-sm8650-devs) |
| Version | **6.1.195** (ACK `android14-6.1-lts`, 3-way merge, 53 conflicts resolved by hand) |
| Scheduler | Qualcomm **WALT** (kept), CFS + uclamp fixes from 6.2-6.6 (already in the LTS) |
| Memory | MGLRU, **zram multi-stream recompression** (6.2), **PCP high auto-tuning** (6.7) |
| Timers | **hierarchical "pull" timer migration** (6.9, + fixes up to 6.14) |
| Network | TCP **BBR** built (selectable), cubic stays the default |
| Root | **KernelSU v3.3.1** built in |
| Toolchain | Android clang r563880c (clang 21), LLVM IAS, built inline by the ROM |

## Backports from newer kernels

Everything below runs on **Linux 6.1**. The rule: port only what gives a real gain on *this* phone, keep the
ACK/vendor hooks intact, ship it behind a switch, and measure it.

| | Feature | From | What it does on the phone | Switch | Measured |
|---|---|---|---|---|---|
| **K1** | zram multi-stream **recompression** (14 commits) | 6.2 | idle and incompressible swap pages are recompressed with **zstd** while the screen is off; lz4 stays the fast primary | Ares › Experimental › *zram recompression* | **−26 %** RAM used by zram (879 → 653 MiB, 34 apps), half the "huge" pages recovered |
| **K2** | **PCP high auto-tuning** (8 commits, Huang Ying) | 6.7 | per-CPU page lists grow under allocation bursts (app launches) and decay when idle → less zone-lock contention | `vm.percpu_pagelist_high_fraction` ≠ 0 freezes it | `high` now varies per CPU/zone (34 591 – 45 097 pages) |
| **K3** | workqueue affinity scopes | 6.5 | — | — | **not ported**: SM8650 has one L3 shared by all 8 cores, so the default "cache" scope = today's behaviour |
| **K4** | **hierarchical pull timer migration** (54 commits) | 6.9 → 6.14 | timers stay on the CPU that armed them; when it sleeps, the last awake CPU expires them → sleeping cores are not woken for global timers | `kernel.timer_migration` | **≈ −60 %** timer interrupts at idle, screen off (≈ 230 → 87/s, mostly CPU0) |
| **K5** | uclamp fixes (Qais Yousef) | 6.2 – 6.6 | — | — | **already in 6.1.195** (verified commit by commit) |

<details>
<summary><b>Porting notes</b> (what had to be adapted)</summary>

- **K1** — the ACK zram carries a `__GFP_CMA` path, writeback limits and `ZRAM_HUGE` handling of its own:
  `comps[ZRAM_PRIMARY_COMP]` in the CMA path, `zram_reset_device()` rebuilt on `zram_destroy_comps()`, the priority
  bits placed after `ZRAM_FLAG_SHIFT`, `block_state` shows `r` (recompressed) and `n` (incompressible).
- **K2** — the ACK `get_populated_pcp_list()` (CMA-aware) now calls upstream `nr_pcp_alloc()` and *then* the
  `android_vh_nr_pcp_alloc` hook; `pageset_update()` keeps `android_vh_pageset_update` on the upper bound;
  the `ZONE_BELOW_HIGH` detection skips upstream's `goto try_this_zone` shortcut so that
  `android_vh_get_page_wmark` still sees every watermark check.
- **K4** — v11 series of Anna-Maria Behnsen and Thomas Gleixner plus every `timers/migration` fix up to 6.14;
  `5c0930ccaad5` (early hrtimer push on CPU offline) left out: not needed, and it needed two hotplug fixes upstream.
  `qcom-lpm` and WALT only use `tick_nohz_get_sleep_length()`, which is unchanged; `add_timer_on()` users
  (qcacld) keep their pinned semantics.
</details>

## The NX779J bits

| | |
|---|---|
| Touch (Goodix THP, `zte_tpd`) | Lineage touch/sensor HAL compatibility (`goodix_ts.0` sysfs), gestures armed across THP suspend, no double tap on a screen-off fingerprint press, early rate boost at screen-on |
| RGB LED (`aw22xxx`) | NX779J effect names read from the device tree |
| Power | lazy RCU on by default, SMMU autosuspend 5 ms, qcom-lpm cluster prediction, shorter alarm wakeups (switchable), RT push only when there is something to push |
| Network | BBR built (`TCP_CONG_ADVANCED`), chosen at runtime by the ROM |
| Root | KernelSU v3.3.1 in-tree (`drivers/kernelsu`) |
| 6.1.195 glue | IPCC PM-notifier error path, `CFG80211_TDLS_MGMT_LINK_ID` marker for the out-of-tree Wi-Fi driver |

## Branches

| Branch | Content |
|---|---|
| **`qvymir`** | what the ROM builds: 6.1.195 + K1 + K2 + K4 |
| `lineage-23.2` | upstream nubia-sm8650-devs (untouched) |

## Build

The kernel is built **inline by the ROM** (`TARGET_KERNEL_SOURCE := kernel/nubia/sm8650`, defconfig
`gki_defconfig` + `vendor/pineapple_GKI.config` + `oem/pineapple_diff.config` + `oem/boards/qvymir_diff.config`), together with
[sm8650-modules](https://github.com/Echeance/android_kernel_nubia_sm8650-modules) and the device trees.
Everything is driven by one script in the ROM repository:

```bash
git clone https://github.com/Echeance/NX779J_crDroid && cd NX779J_crDroid
./build_rom.sh -s ~/crdroid -f RedmagicOS11.0.7_NX779J_GB.zip      # boot.img, vendor_boot.img, vendor_dlkm.img …
```

Flash only `boot`, `vendor_boot`, `vendor_dlkm`, `system_dlkm` (+ `vbmeta`) from the **same** build: the modules
must match the kernel.

## Credits

[nubia-sm8650-devs](https://github.com/nubia-sm8650-devs) · ZTE/nubia (NX779J kernel source release) ·
[Android Common Kernel](https://android.googlesource.com/kernel/common) · Qualcomm CodeLinaro ·
the upstream authors of every backport (Sergey Senozhatsky for zram, Huang Ying for PCP, Anna-Maria Behnsen,
Thomas Gleixner and Frederic Weisbecker for timers) · [KernelSU](https://github.com/tiann/KernelSU).

<sub>Port by GHYS Nathan (Echeance). Linux is GPL-2.0, see <code>COPYING</code>.</sub>
