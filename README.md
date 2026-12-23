# B300 PCIe downgrade after VFIO release

**One idle B300 dropped from Gen6 x16 to Gen1 x16 after the probe closed its VFIO device.** The upstream port dropped too. The test measures PCIe link speed on the host.

## Run on the host

[Setup](SETUP.md) · [Restore](SETUP.md#5-restore-the-host) · ~2½ min per trial

Use a reserved, idle B300 host. VFIO setup can stop host-wide NVIDIA services. Verify that the default PCI address (`0000:dd:00.0`) maps to GPU 6.

```bash
sudo ./repro --check && sudo ./repro
```

VFIO release can leave the link degraded. On RED or INCONCLUSIVE, save the logs and check host health before restoring.

## Test Structure

The probe opens one GPU, binds it to iommufd, attaches an empty address space, waits 70 seconds, detaches and closes. Linux performs the release reset. The test tracks the GPU and its upstream port for another 70 seconds. It never requests a reset or changes drivers or reset settings.

| Exit | Meaning |
|---|---|
| **1 RED** | The GPU started at Gen6 x16 and stayed at Gen1 x16 throughout the final 30 seconds. |
| **0 GREEN** | The GPU stayed at Gen6 x16 from five seconds after reset through the end of sampling. |
| **2 INCONCLUSIVE** | The link was already degraded, the host was unready, or the trace didn’t support either verdict. |

## Observed results

| Host | After release | Replay offline |
|---|---|---|
| A | **RED**. First Gen1 sample 16.3 s after reset | `./repro --replay examples/vfio-A` |
| B | **GREEN**. Gen6 x16 throughout the scoring window | `./repro --replay examples/vfio-B` |

Host A dropped to Gen1 in one scored trial. Both trials on host B stayed at Gen6. We chose the final 30-second window after observing the delayed drop, then rescored the capture. We haven’t established how often the drop recurs.
