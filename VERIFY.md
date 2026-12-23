# Single-GPU VFIO validation

The host-local probe ran on idle Ubuntu lab hosts using Linux 7.0.0-30-generic, B300 PCI ID 10de:3182, VFIO device cdevs and iommufd. The runner requires a matching healthy extended PCI configuration sample from this platform, an isolated IOMMU group, empty reset methods and a clear cooldown. The sampled configuration is an empirical guard. Check firmware and platform readiness independently. Use a trusted, writable checkout with GCC, Linux UAPI headers, Python, systemd journal access, util-linux, psmisc and the Ubuntu nobody/nogroup account.

Root access covers device checks, private mount setup and journal collection. The probe runs unprivileged with temporary device access in its mount namespace. Its 70-second hold and observation periods are deliberate. Logs go under `vfio-trial.*/run-*` in the checkout. Keep raw logs private. Stop on degradation and consult the host operator before reuse.

## Recorded evidence

Host A started the scored trial at Gen6 x16. The kernel logged reset completion at 18:16:06.236828 UTC. The upstream port first read Gen1 at 18:16:22.367803 and the GPU at 18:16:22.535324. Both stayed at Gen1 through the end of capture. The final 30-second window was selected after observing the drop. The red verdict comes from replaying that capture.

Host B stayed at Gen6 in both trials. The repository includes one capture per host. Each folder contains the probe events, kernel reset marker and PCIe samples for the GPU and upstream port. The classifier scores the GPU. The upstream samples provide a cross-check.

## Offline checks

Run `python3 -I -S test_repo.py` to check replay, sampling, verdicts and the probe’s device calls. The C test uses simulated devices and requires GCC and Linux UAPI headers. No GPU access is required.

## Setup helper validation

The setup and restore commands were exercised against simulated PCI devices and services, including busy-device refusal and saved-setting restoration. The new helper has not been validated end to end on physical hardware. The recorded live trials used hosts prepared separately.
