# M1-XTP firmware

M1-XTP is an open-source firmware for the iPod Video (5.5 generation) and the iPod nano
(3rd generation), based on [Rockbox](https://www.rockbox.org). It adds its own menus, themes,
start-up and Now Playing screens, games and an album-centred music library on top of
Rockbox, and is installed and kept up to date by the Mac app M1-XTP Sync.

This repository is the complete source of the firmware: Rockbox's full history, then
M1-XTP's changes on the `m1xtp` branch. Each release is tagged `m1xtp-<version>`, and the
version is shown on the iPod in Settings > About and in `.rockbox/docs/M1-XTP-NOTICE.txt`.
The themes are built by a separate generator:
[M1-XTP-themes](https://github.com/ROGUEONE-SZ/M1-XTP-themes).

## Licence

GNU General Public License version 2 or later, the same as Rockbox: see `docs/COPYING`.
Code Rockbox includes from other projects keeps its own licence: see `docs/LICENSES`.
M1-XTP's changes are under the same GPL.

## Building

The same as Rockbox (see `docs/README` and the Rockbox wiki): build the ARM toolchain with
`tools/rockboxdev.sh`, then in a build folder run `../tools/configure` and choose
`ipodvideo` or `ipodnano3g`, then `make` and `make zip`.

M1-XTP builds leave out Rockbox's WMA, WMA Pro, RealAudio and ATRAC decoders, and most of
Rockbox's games.

## Not affiliated

iPod is a trademark of Apple Inc. M1-XTP isn't made or endorsed by Apple, or by the Rockbox
project. Installing other firmware on an iPod is at your own risk.
