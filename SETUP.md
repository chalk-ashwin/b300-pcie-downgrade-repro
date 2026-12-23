# Set up GPU 6 for the B300 repro

Run these steps **on a reserved, idle Ubuntu B300 host** in one Bash session. Allow about four minutes once dependencies are installed. Have a host recovery plan. VFIO release can leave the link degraded.

## 1. Install and clone

Use an executable, writable filesystem. If you already cloned the repo, skip the clone command and enter that checkout. Review the scripts before using sudo.

```bash
sudo apt-get update
sudo apt-get install -y git build-essential linux-libc-dev python3 pciutils kmod util-linux psmisc
git clone https://github.com/chalk-ashwin/b300-pcie-downgrade-repro.git
cd b300-pcie-downgrade-repro
python3 -I -S test_repo.py
```

Use Python 3.10+ and a kernel with VFIO device cdev and iommufd support. The [reference environment](VERIFY.md) used Ubuntu with Linux 7.0.0-30-generic. Resolve any test failure or missing UAPI header before continuing.

## 2. Identify GPU 6 and confirm the host is idle

Drain the host in your scheduler first. Stop GPU jobs, containers using the GPU and VMs. Keep the host reserved through restoration.

```bash
lspci -Dnnk -d 10de:3182
GPU=0000:dd:00.0
DEV=/sys/bus/pci/devices/$GPU
lspci -Dnnk -s "$GPU"
ls "$DEV/iommu_group/devices"
cat "$DEV/current_link_speed" "$DEV/current_link_width" "$DEV/reset_method"
```

- **PCI address.** Both reference hosts mapped GPU 6 to `0000:dd:00.0`. Confirm the mapping locally. If it differs, change `GPU` and repeat the checks above.
- **Identity and speed.** Expect NVIDIA `10de:3182`, `64.0 GT/s PCIe` and width `16`. Stop if the link is already degraded.
- **IOMMU group.** The group may contain PCI bridges alongside the GPU. Stop if it contains any other endpoint. If the group is missing, enable VT-d or AMD-Vi in firmware and IOMMU support in the host kernel, reboot using the platform procedure, then repeat this step.

If `lspci` shows `Kernel driver in use: nvidia`, check the GPU inventory and active processes.

```bash
nvidia-smi --query-gpu=index,pci.bus_id,name --format=csv
nvidia-smi
```

Confirm index 6 matches the selected address and no workloads are running. If the driver is already `vfio-pci` and `reset_method` is blank, **skip step 3** and go to step 4.

## 3. Prepare only if needed

**This changes driver state.** On an NVIDIA-managed host, setup stops active DCGM, Fabric Manager and persistence services across the host. It rebinds only the target GPU. Do not use this procedure on a shared host, a display GPU or a system whose fabric requires a different maintenance procedure.

```bash
sudo ./setup prepare "$GPU"
```

Setup loads iommufd and VFIO, saves the original driver, reset methods and active services in `/run/b300-vfio-$GPU`, clears the target’s reset methods, and waits 70 seconds. On a VFIO-bound target it keeps that binding. If setup reports `Already prepared`, skip restoration. Continue only after `Prepared` appears. Keep the saved state until restoration.

## 4. Check readiness and run

```bash
sudo ./repro --check --gpu "$GPU" &&
sudo ./repro --gpu "$GPU"
```

The first command checks the host and verifies that GCC can parse the probe without opening the GPU. Only a successful check starts the trial. Expect `READY`, an artifact directory, then a verdict about 2½ minutes later.

- **GREEN (0)** — The link stayed at Gen6 after settling. Continue to step 5.
- **RED (1)** — The link fell to Gen1 and stayed there. Preserve the logs and keep the host out of service.
- **INCONCLUSIVE (2)** — Resolve the reported issue before retrying. For a recent reset, inspect `sudo journalctl -k --since '5 minutes ago'` and allow at least 70 seconds after the last reset.

If a step fails, stop. Check the device state and kernel journal with the host operator before rebinding, retrying or returning the host to service.

## 5. Restore the host

Skip this step if the GPU was already prepared. After a healthy run or operator-approved recovery, use the same checkout and GPU address.

```bash
sudo ./setup restore "$GPU"
lspci -Dnnk -s "$GPU"
cat "$DEV/current_link_speed" "$DEV/current_link_width" "$DEV/reset_method"
```

Compare the driver and reset methods with step 2. Restoration restarts only the services setup stopped. The helper leaves loaded kernel modules available. If the original driver was NVIDIA, verify that the GPU is visible and the fabric reports `Completed` and `Success` before releasing the host.

```bash
nvidia-smi -i "$GPU" -q | grep -A2 -E '^ *Fabric$'
```

[Linux VFIO documentation](https://docs.kernel.org/driver-api/vfio.html) · [PCI sysfs interface](https://www.kernel.org/doc/Documentation/ABI/testing/sysfs-bus-pci)
