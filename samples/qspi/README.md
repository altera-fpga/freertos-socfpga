# QSPI Sample

This sample erases, writes, reads back and verifies 4 MB of flash through the
`socfpga_flash` driver.

- **Agilex 5 / Agilex 3:** uses the Cadence QSPI controller.
- **Agilex 27 (KM):** uses the Cadence xSPI controller (`0x09008000`) in STIG
  mode. The number of data lanes is selected at build time.

---

## Building for Agilex 27 (KM)

Run from the repository root. The output is in `build/qspi_sample/`.

| Data lanes | Protocol | Read / program opcodes | Command |
|------------|----------|------------------------|---------|
| 1 | 1S-1S-1S | `0x13` / `0x12` | `make qspi_sample SOC=AGILEX27 XSPI_LANES=1` |
| 2 | 1S-1S-2S read, 1S-1S-1S program | `0x3C` / `0x12` | `make qspi_sample SOC=AGILEX27 XSPI_LANES=2` |
| 4 | 1S-1S-4S | `0x6C` / `0x34` | `make qspi_sample SOC=AGILEX27 XSPI_LANES=4` |
| 8 | 1S-1S-8S | `0x7C` / `0x84` | `make qspi_sample SOC=AGILEX27 XSPI_LANES=8` |

`XSPI_LANES` defaults to `1`. With 8 lanes the sample uses 1S-1S-8S
(`XSPI_OCTAL=118`, the default).

**8S-8S-8S (OPI, `XSPI_OCTAL=888`) is not supported.**

With CMake directly, pass the same value as `-DXSPI_DATA_LANES=<1|2|4|8>`.

The sample prints the selected configuration at startup:

```
xSPI data lanes: 8
xSPI octal mode: 118
```

### Notes

- **4 lanes** sets the flash Quad Enable bit if the part has one. Parts without
  it (such as the Simics flash model) only log a warning.

---

## Running on KM Simics

The Simics flash model (`generic_ospi_flash`) has its dual, quad and octal
commands disabled by default. Enable them in the Simics launch script after the
target script is loaded:

```
run-script "targets/km/agilex72-universal.simics"

system.board.ospi0_flash0.spi_flash->frdo_enabled = TRUE
system.board.ospi0_flash0.spi_flash->frqo_enabled = TRUE
system.board.ospi0_flash0.spi_flash->fpqi_enabled = TRUE
system.board.ospi0_flash0.spi_flash->froo_enabled = TRUE
system.board.ospi0_flash0.spi_flash->fpoi_enabled = TRUE
```

| Build | Simics |
|-------|--------|
| `XSPI_LANES=1` | Supported |
| `XSPI_LANES=2` | Supported |
| `XSPI_LANES=4` | Supported |
| `XSPI_LANES=8` | Supported |
| `XSPI_LANES=8 XSPI_OCTAL=888` | **Not supported** |

**8S-8S-8S is not supported.** On Simics the flash model does not implement the
Macronix CR2 register, so the switch to OPI mode is ignored and the sample stops
with:

```
Flash did not enter octal STR mode, CR2 0x0
```

---

## QSPI DMA Sample (`qspi_dma/`, Agilex 27 only)

This sample uses the xSPI controller in Auto Command (ACMD) work mode instead of
STIG. It programs the controller registers directly and does not use the
`socfpga_flash` driver.

It erases 256 KB at flash address `0x03C00000`, then programs and reads it back
using the controller's DMA master. The controller moves the data between the
flash and system memory.

The Auto Command submode is selected at build time with `XSPI_ACMD`:

| Submode | How commands are issued | Command |
|---------|-------------------------|---------|
| PIO (default) | The CPU writes erase, program and read into the command registers one at a time and polls the status register after each. | `make qspi_dma_sample SOC=AGILEX27` or `make qspi_dma_sample SOC=AGILEX27 XSPI_ACMD=PIO` |
| CDMA | The CPU builds a chain of three descriptors (erase, program, read) in memory and starts it with one command. The controller runs the chain on its own and writes each status back into its descriptor. | `make qspi_dma_sample SOC=AGILEX27 XSPI_ACMD=CDMA` |

The number of data lanes uses the same `XSPI_LANES` option as `qspi_sample`:

| Data lanes | Protocol | Read / program opcodes | Command |
|------------|----------|------------------------|---------|
| 1 (default) | 1S-1S-1S | `0x13` / `0x12` | `make qspi_dma_sample SOC=AGILEX27 XSPI_LANES=1` |
| 2 | 1S-1S-2S read, 1S-1S-1S program | `0x3C` / `0x12` | `make qspi_dma_sample SOC=AGILEX27 XSPI_LANES=2` |
| 4 | 1S-1S-4S | `0x6C` / `0x34` | `make qspi_dma_sample SOC=AGILEX27 XSPI_LANES=4` |
| 8 | 1S-1S-8S | `0x7C` / `0x84` | `make qspi_dma_sample SOC=AGILEX27 XSPI_LANES=8` |

Combine the two options freely, for example
`make qspi_dma_sample SOC=AGILEX27 XSPI_LANES=4 XSPI_ACMD=CDMA`.

All lane widths use 4-byte address opcodes. Sector erase (`0x21`), write enable
(`0x06`) and busy polling (read status `0x05`, bit 0) always use one lane and
are issued by the controller.

Notes:

- **8 lanes** always uses 1S-1S-8S and ignores `XSPI_OCTAL`. 8S-8S-8S is not
  supported.
- **4 lanes** does not set the flash Quad Enable bit. Use a flash that has it
  set already or doesn't need it.
- **Dummy cycles (hardware).** The 2, 4 and 8 lane reads are set up for
  Simics, which counts the dummy field in bytes, so `XSPI_ACMD_DUMMY_CYCLES` in
  `qspi_dma_sample.c` is `1`. Real flash needs 8 dummy cycles: change it to `8`
  before running these lane widths on hardware. 1 lane has no dummy cycles and
  is unaffected.

With CMake directly, pass `-DXSPI_ACMD_MODE=<PIO|CDMA>` and
`-DXSPI_DATA_LANES=<1|2|4|8>`.

The output is in `build/qspi_dma_sample/`. The sample restores the original
controller work mode before it exits.

Expected console output (4 lanes, CDMA):

```
xSPI work mode: Auto Command (CDMA, DMA master)
xSPI data lanes: 4 (1S-1S-4S), read 0x6c, program 0x34, read dummy 1
Flash address 0x3c00000, size 262144 bytes
Starting CDMA chain: erase 64 sectors, DMA program, DMA read ...
Erase done
DMA program done
DMA read done
Data verified successfully
xSPI DMA sample completed successfully
```

### Running the QSPI DMA sample on KM Simics

For 2, 4 and 8 lanes, enable the flash model flags shown in
[Running on KM Simics](#running-on-km-simics).

| Build | PIO | CDMA |
|-------|-----|------|
| `XSPI_LANES=1` | Supported | Supported |
| `XSPI_LANES=2` | Supported | Supported |
| `XSPI_LANES=4` | Supported | Supported |
| `XSPI_LANES=8` | Supported | Supported |

BL2 loads BL33 from the FIP, so after rebuilding the sample, update the BL33 in
your `fip.bin` as well. Otherwise Simics keeps running the old image:

```
fiptool update --nt-fw build/qspi_dma_sample/qspi_dma_sample.bin fip.bin
```
