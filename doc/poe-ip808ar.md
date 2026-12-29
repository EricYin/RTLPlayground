# IC+ IP808AR PoE+

The [Mercury SE109P Pro](devices/2088501109.md) enables this driver without
a separate controller image. Each channel supplies one copper port.
The controller detects and classifies powered devices. The firmware reads
the saved port settings before enabling detection.

Use **Ports** or `poe port <1-8> <on|off>` and
`poe priority <1-8> <high|medium|low>`. Ports default to enabled with low
priority. Use **Save to flash** to retain changes. Overview shows the
estimated power, class and reason for a power cut.

Once a second the driver checks for a controller reset, clears latched
faults and measures the combined load. Above 116 W, it switches off one
powered port per sample, starting with the lowest priority and breaking
ties by highest port number. The PoE max LED indicates less than 7 W
remaining. A port disconnected by this policy stays off until enabled
again or the switch reboots. A controller reset alone keeps it off.

The register map comes from the [LEDE implementation](https://github.com/coolsnowwolf/RTLPlayground/commit/96fe8d506d450cf975096ffa0137449de4c44428).
Register 0 selects the page. Channel `n` maps to port `n + 1`.

| Page | Register | Meaning |
| --- | --- | --- |
| 0x44 | 0x06 | Configuration marker 0xa5 |
| 0x44 | 0x82 | Powered channel mask |
| 0x44 | 0x90 + n | Fault in bit 7, cleared by writing 0xa0 |
| 0x44 | 0x98 + n | Detection enable in bit 0 |
| 0x04 | 0x88 + n / 2 | Class, low nibble for even channels |
| 0x04 | 0xa0 + 2n | 12-bit current in 0.25 mA units |
| 0x04 | 0xe0 | 12-bit supply voltage in 62.5 mV units |
