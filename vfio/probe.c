// One iommufd session on an exclusively reserved B300 lab host.
// The attached address space stays empty until the device is released.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <linux/iommufd.h>
#include <linux/vfio.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

struct endpoint {
  const char *bdf;
  char path[96];
  int fd;
  bool attached;
};

static void event(const char *bdf, const char *state) {
  struct timespec now;
  char iso[32];
  clock_gettime(CLOCK_REALTIME, &now);
  strftime(iso, sizeof iso, "%FT%T", gmtime(&now.tv_sec));
  printf("%s.%06ldZ %s %s\n", iso, now.tv_nsec / 1000, bdf, state);
}

static bool attr(const char *base, const char *key, const char *expected) {
  char path[256], value[64] = {0};
  snprintf(path, sizeof path, "%s/%s", base, key);
  FILE *f = fopen(path, "r");
  if (!f) {
    perror(path);
    return false;
  }
  size_t n = fread(value, 1, sizeof value - 1, f);
  bool ok = !ferror(f) && n < sizeof value - 1;
  fclose(f);
  value[strcspn(value, "\n")] = 0;
  if (ok && !strcmp(value, expected))
    return true;
  fprintf(stderr, "%s unexpected value '%s'\n", path, value);
  return false;
}

static bool resolve(struct endpoint *e) {
  const char *b = e->bdf;
  if (strlen(b) != 12 || strspn(b, "0123456789abcdef:.") != 12 || b[4] != ':' ||
      b[7] != ':' || b[10] != '.' || strspn(b, "0123456789abcdef") != 4 ||
      strspn(b + 5, "0123456789abcdef") != 2 ||
      strspn(b + 8, "0123456789abcdef") != 2 || !strchr("01234567", b[11]))
    return false;

  char base[96], pattern[256], driver[256] = {0};
  snprintf(base, sizeof base, "/sys/bus/pci/devices/%s", b);
  snprintf(pattern, sizeof pattern, "%s/driver", base);
  if (readlink(pattern, driver, sizeof driver - 1) < 0 ||
      !strrchr(driver, '/') || strcmp(strrchr(driver, '/'), "/vfio-pci"))
    return false;
  if (!attr(base, "reset_method", ""))
    return false;
  if (b[11] == '0' && !strncmp(b + 8, "00.0", 4)) {
    char p[128];
    snprintf(p, sizeof p, "%s/vendor", base);
    FILE *f = fopen(p, "r");
    if (!f)
      return false;
    unsigned vendor = 0;
    int valid = fscanf(f, "%x", &vendor);
    fclose(f);
    if (valid != 1)
      return false;
    if (vendor == 0x10de) {
      if (!attr(base, "device", "0x3182"))
        return false;
    } else if (vendor != 0x15b3 || !attr(base, "device", "0x1021") ||
               !attr(base, "subsystem_device", "0x1113"))
      return false;
  } else if (!attr(base, "vendor", "0x15b3") ||
             !attr(base, "device", "0x1021") ||
             !attr(base, "subsystem_device", "0x1113"))
    return false;

  glob_t g = {0};
  snprintf(pattern, sizeof pattern, "%s/vfio-dev/vfio*/dev", base);
  if (glob(pattern, 0, NULL, &g) || g.gl_pathc != 1) {
    globfree(&g);
    return false;
  }
  const char *name = strstr(g.gl_pathv[0], "/vfio-dev/") + 10;
  unsigned id, maj, min;
  FILE *f = fopen(g.gl_pathv[0], "r");
  bool ok = f && sscanf(name, "vfio%u/dev", &id) == 1 &&
            fscanf(f, "%u:%u", &maj, &min) == 2;
  if (f)
    fclose(f);
  globfree(&g);
  if (!ok)
    return false;
  snprintf(e->path, sizeof e->path, "/dev/vfio/devices/vfio%u", id);
  struct stat st;
  return !lstat(e->path, &st) && S_ISCHR(st.st_mode) &&
         st.st_rdev == makedev(maj, min) && !access(e->path, R_OK | W_OK);
}

static int session(struct endpoint *ep, int count) {
  int io = open("/dev/iommu", O_RDWR | O_CLOEXEC | O_NOFOLLOW);
  if (io < 0) {
    perror("open iommu");
    return 2;
  }
  struct iommu_ioas_alloc ioas = {.size = sizeof ioas};
  if (ioctl(io, IOMMU_IOAS_ALLOC, &ioas) < 0) {
    perror("allocate IOAS");
    close(io);
    return 2;
  }
  int opened = 0, rc = 2;
  for (int i = 0; i < count; ++i) {
    struct endpoint *e = &ep[i];
    event(e->bdf, "open");
    e->fd = open(e->path, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    if (e->fd < 0) {
      perror(e->path);
      goto release;
    }
    opened++;
    struct vfio_device_bind_iommufd bind = {.argsz = sizeof bind,
                                            .iommufd = io};
    if (ioctl(e->fd, VFIO_DEVICE_BIND_IOMMUFD, &bind) < 0) {
      perror("bind iommufd");
      goto release;
    }
    event(e->bdf, "bound");
    struct vfio_device_attach_iommufd_pt attach = {.argsz = sizeof attach,
                                                   .pt_id = ioas.out_ioas_id};
    if (ioctl(e->fd, VFIO_DEVICE_ATTACH_IOMMUFD_PT, &attach) < 0) {
      perror("attach IOAS");
      goto release;
    }
    e->attached = true;
    event(e->bdf, "attached");
  }
  rc = 0;
release:
  if (opened) {
    event("all", "hold-70s");
    unsigned left = 70;
    while ((left = sleep(left)) != 0) {
    }
  }
  for (int i = 0; i < opened; ++i) {
    struct endpoint *e = &ep[i];
    if (e->attached) {
      struct vfio_device_detach_iommufd_pt detach = {.argsz = sizeof detach};
      event(e->bdf, "detach");
      if (ioctl(e->fd, VFIO_DEVICE_DETACH_IOMMUFD_PT, &detach) < 0) {
        perror("detach IOAS");
        rc = 2;
      }
    }
    event(e->bdf, "close");
    if (close(e->fd) < 0) {
      perror("close cdev");
      rc = 2;
    }
    event(e->bdf, "closed");
  }
  struct iommu_destroy destroy = {.size = sizeof destroy,
                                  .id = ioas.out_ioas_id};
  if (ioctl(io, IOMMU_DESTROY, &destroy) < 0) {
    perror("destroy IOAS");
    rc = 2;
  }
  if (close(io) < 0) {
    perror("close iommu");
    rc = 2;
  }
  event("all", rc ? "error" : "released");
  return rc;
}

int main(int argc, char **argv) {
  setbuf(stdout, NULL);
  if (argc < 3 || argc > 14 || geteuid() == 0 ||
      (strcmp(argv[1], "--check") &&
       strcmp(argv[1], "--release-on-reserved-idle-host"))) {
    fprintf(stderr,
            "Usage as nonroot: %s --check|--release-on-reserved-idle-host BDF "
            "[BDF ...]\n",
            argv[0]);
    return 2;
  }
  struct endpoint ep[12] = {0};
  int n = argc - 2;
  for (int i = 0; i < n; ++i) {
    ep[i].bdf = argv[i + 2];
    if (!resolve(&ep[i])) {
      fprintf(stderr, "Preflight failed %s\n", ep[i].bdf);
      return 2;
    }
    for (int j = 0; j < i; ++j)
      if (!strcmp(ep[j].path, ep[i].path))
        return 2;
    event(ep[i].bdf, ep[i].path);
  }
  if (access("/dev/iommu", R_OK | W_OK)) {
    perror("/dev/iommu");
    return 2;
  }
  if (!strcmp(argv[1], "--check"))
    return 0;
  signal(SIGPIPE, SIG_IGN);
  return session(ep, n);
}
