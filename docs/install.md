# Installation

Install, upgrade and remove the driver, and the distributions it is tested on. Back to the [README](../README.md).

<details>
<summary><b>Arch / Garuda / Manjaro</b> — pacman + DKMS</summary>

```bash
sudo pacman -S --noconfirm linux-headers dkms git iw
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

Note: If using Manjaro on RasPi4B/5B, use `linux-rpi4-headers` instead.

</details>

<details>
<summary><b>Ubuntu / Debian / Kali</b> — apt</summary>

```bash
sudo apt install -y linux-headers-$(uname -r) build-essential dkms git libelf-dev rfkill iw
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

For Kali on RasPi4B/5B, use `kalipi-kernel-headers` instead of `linux-headers-$(uname -r)`.

</details>

<details>
<summary><b>Fedora / CentOS</b> — dnf</summary>

```bash
sudo dnf -y install git dkms kernel-devel
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>openSUSE</b> — zypper</summary>

```bash
sudo zypper install -t pattern devel_kernel dkms
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>Raspberry Pi OS</b> — apt</summary>

```bash
sudo apt install -y raspberrypi-kernel-headers build-essential dkms git
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>Void Linux</b> — xbps</summary>

```bash
sudo xbps-install linux-headers dkms git make
git clone https://github.com/Andrei-Dr/8814au.git
cd 8814au
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>Manual installation</b> — without install script</summary>

```bash
make clean
make
sudo make install    # if Secure Boot is OFF
sudo make sign-install  # if Secure Boot is ON
sudo reboot
```

To remove:

```bash
sudo make uninstall
sudo reboot
```

Note: Manual installs must be repeated after each kernel upgrade. Use `install-driver.sh` with DKMS for automatic rebuilds.

</details>

<details>
<summary><b>Secure Boot</b> — MOK enrollment</summary>

If Secure Boot is active, after `sudo make sign-install` you will be prompted for a password. On reboot:

1. MOK management screen appears → **Enroll key** → **Continue** → **Yes**
2. Enter the password from the install step

Fedora users may also need:

```bash
sudo mokutil --import /var/lib/dkms/mok.pub
```

See `FAQ.md` for more details.

</details>

## Upgrading & Removal

<details>
<summary><b>Upgrade</b> — pull latest and reinstall</summary>

```bash
cd ~/src/8814au
sudo ./remove-driver.sh
git pull
sudo ./install-driver.sh
```

</details>

<details>
<summary><b>Remove</b> — uninstall driver</summary>

```bash
cd ~/src/8814au
sudo ./remove-driver.sh
```

</details>

## Tested Distributions

This fork's own testing is listed under [Known limitations](limitations.md): gcc builds on RHEL 8.10 and 9.9,
Ubuntu 24.04 and mainline 5.4 to 7.3, clang 18 builds on 6.18, and hardware tests on the Raspberry Pi's 6.1, in x86
KVM guests on mainline 6.18 and 7.3, and on x86 bare metal with Ubuntu 24.04's 6.8.

<details>
<summary><b>Distributions reported for the upstream driver</b> (morrownr/8814au's list, not retested on this fork)</summary>

| Distribution | Kernel(s) |
|:---|:---|
| Arch Linux | 5.4, 5.11, 6.6 |
| Debian | 5.10, 5.15, 6.1, 6.6 |
| Fedora 38 | 6.2 |
| Manjaro | 5.15 |
| openSUSE Tumbleweed | 5.15 |
| Raspberry Pi OS | 2023-12-05 (ARM 32/64) |
| Ubuntu 22.04 / 22.10 | 5.15, 5.19, 6.2, 6.5 |
| Void Linux | 5.18 |

</details>

## Agent hosts

The Python SDK (see `python/README.md`) ships an MCP server and a skill for coding agents. Both need the SDK
installed on the host that has the adapter, with the `rtl8814au` console script on the agent host's `PATH`. The
`plugin/` directory of this repository packages them for agent hosts: its `.mcp.json` starts `rtl8814au mcp`, and
its `skills/` holds a copy of this repository's two skills (`skills/rtl8814au`, the SDK skill, and
`skills/rtl8814au-mcp`, the MCP entry), file for file, so a host that copies the plugin gets them whole.

- **Claude Code**: add this repository's `plugin/` directory as a plugin marketplace (`/plugin marketplace add
  <checkout>/plugin`), then install the `rtl8814au` plugin from it.
- **pi**: `claudePlugins: [{path: "<checkout>/plugin", mcp: true, skills: true}]`.
- **A host without MCP**: `rtl8814au skill --install <the host's skills directory>` copies the SDK skill into
  `<dir>/rtl8814au` (never overwriting: an install that differs is refused and names the file).
  `rtl8814au skill --path` prints where the installed skill lives.
- **The adapter on another machine**: the same server over ssh. In the host's MCP configuration, give the server
  `"args": ["mcp", "--remote", "user@radio-host"]` (`user@radio-host` stands for your own ssh destination): the
  local `rtl8814au` relays every message to `rtl8814au mcp` on that host.
