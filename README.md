# Settings

The System Settings application for Cutefish Desktop.

<img src="screenshots/settings.png" alt="Settings" width="937">

## Dependencies

Settings is built on [cutefish-toolkit](https://github.com/cutefishos/cutefish-toolkit)
and the clients of [cutefish-framework](https://github.com/cutefishos/cutefish-framework);
install those first.

Arch/Manjaro Dependencies:
```shell
sudo pacman -S cmake pkgconf icu libxcrypt fontconfig libxcursor libxkbcommon expat systemd-libs cups sane
```

Debian/Ubuntu Dependencies:
```shell
sudo apt install cmake pkg-config libicu-dev libcrypt-dev libfontconfig-dev libxcursor-dev libxkbcommon-dev libexpat1-dev libsystemd-dev cups cups-pk-helper sane-utils ipp-usb
```

> **Note (Printers & Scanners):** For passwordless printer management in Cutefish OS, `cups` and `cups-pk-helper` should be preinstalled at OS setup and the primary user added to the `lpadmin` group (`sudo usermod -aG lpadmin $USER`).

## Build

```shell
mkdir build
cd build
cmake -DCMAKE_INSTALL_PREFIX:PATH=/usr ..
make
sudo make install
```

## License

BSD-3-Clause; see [LICENSE](LICENSE).
