# Galaxy M23 5G (SM-M236B, m23xq, SM7225) port status

Verified on the phone (probe v1): boot from BOOT at EL1 with the MMU off, 16K pages, LSE
atomics, no PAC, 19.2 MHz timer, GICv3, framebuffer 0xa0000000 1080x2408 (video mode, writes
are visible at once), RAM samples from 0x120000000 to 0x15f000000, PSCI 1.1, watchdog off.

Not verified: XNU itself, Samsung's hypervisor (RKP/uH) against XNU's page tables,
interrupts, secondary cores, UFS, touch (Novatek NT36672C on SPI, 0x888000), buttons.

Kernel RAM: 0x10c000000 + 0x74000000. No UFS node in the ADT unless `mkadt.py --ufs`.

First boot command line (one core, no storage, no board drivers, no root device):

    debug=0xc serial=3 cpus=1 keepsyms=1 -enable_kprintf_spam -noprogress wdt=-1 sweetkeys=0 sweettouch=0 sweetusb=0 sweetbattery=0 sweetlog=0

Never pass `ufsroot=userdata`, `ufsrw=1` or `sweetlog=1` while Android's data is still wanted.

Build: `shim/m23xq/build.sh`. Test: `shim/m23xq/test/run.sh`. Pack: `shim/m23xq/pack.pl`.
The kernel itself needs macOS (GitHub Actions workflow `xnu`); mkadt.py/mkpayload.py need Python 3.
