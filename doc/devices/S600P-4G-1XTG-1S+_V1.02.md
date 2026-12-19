# MokerLink 2G04210GSMX

The [upstream unit](https://github.com/RTLPlayground/firmware/pull/1138)
has a Hasivo PCB marked `S600P-4G-1XTG-1S+ V1.02`, an RTL8372 and a 2 MiB
FM25Q16A SPI Flash at U6. Its front panel says POE-2G04210GSMX, but the
bottom sticker identifies the non-PoE model. The PoE daughterboard and its
headers are absent.

```sh
make MACHINE=MOKERLINK_2G04210GSMX CI=1
```

Ports 1–4 are 2.5 GbE RJ45. Port 5 is SFP+ on SDS1. Port 6 is 10GBASE-T
on SDS0 with an RTL8261BE. The profile reads the factory MAC at `0x1fc000`.
Back up the entire Flash before installation.

## Front-panel indicators

The speed groups for ports 1–4 follow the 2.5G/1G and 100/10M labels.
Port 6 keeps the upstream 10GBASE-T link/activity and speed outputs.
The two SFP indicators are labelled 10G/5G and 2.5G/1G. They use separate
high- and lower-speed LED outputs. The panel also labels a PWR light. The
photographs do not confirm a separate SYS light. The normal SYS mode
is steady.

The panel labels establish the speed groups. The LED wiring, colors,
polarity and activity patterns still need verification on a matching unit.

The experimental Hasivo S600W-4GT-1SX-1XGT target shares this definition.
Check the PCB and port order before use. The Hasivo model and PoE variants
have no confirmed hardware test here.

```sh
make MACHINE=HASIVO_S600W_4GT_1SX_1XGT CI=1
make PCB=S600P_4G_1XTG_1S_PLUS_V1_02 CI=1
```

![Front panel](photos/S600P-4G-1XTG-1S+_V1.02/front.jpg)
![Switch PCB](photos/S600P-4G-1XTG-1S+_V1.02/pcb_top.jpg)

The contributor added the UART header at T17. In the photo the red wire
is TX, white is ground and black is RX. Leave the fourth pin (3.3 V) open.
