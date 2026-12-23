// Offline test. Simulate the only syscalls the session can make.
#define main probe_main
#include "probe.c"
#undef main
#include <assert.h>
#include <stdarg.h>

static int opens, closes, binds, attaches, detaches, slept, fail_at;

int __wrap_open(const char *name, int flags, ...) {
  assert(flags == (O_RDWR | O_CLOEXEC | O_NOFOLLOW));
  if (!opens)
    assert(!strcmp(name, "/dev/iommu"));
  else
    assert(!strcmp(name, "fake"));
  return 100 + opens++;
}
int __wrap_ioctl(int fd, unsigned long op, ...) {
  va_list args;
  va_start(args, op);
  void *p = va_arg(args, void *);
  va_end(args);
  switch (op) {
  case IOMMU_IOAS_ALLOC: {
    struct iommu_ioas_alloc *a = p;
    assert(fd == 100 && a->size == sizeof *a && !a->flags);
    a->out_ioas_id = 42;
    break;
  }
  case VFIO_DEVICE_BIND_IOMMUFD: {
    struct vfio_device_bind_iommufd *a = p;
    assert(fd == 101 + binds++ && a->iommufd == 100 && a->argsz == sizeof *a);
    break;
  }
  case VFIO_DEVICE_ATTACH_IOMMUFD_PT: {
    struct vfio_device_attach_iommufd_pt *a = p;
    assert(fd == 101 + attaches && a->pt_id == 42 && a->argsz == sizeof *a);
    if (fd == fail_at) {
      errno = EINVAL;
      return -1;
    }
    a->pt_id = 1000 + attaches++;
    break;
  }
  case VFIO_DEVICE_DETACH_IOMMUFD_PT: {
    struct vfio_device_detach_iommufd_pt *a = p;
    assert(slept >= 70 && fd == 101 + detaches++ && a->argsz == sizeof *a);
    break;
  }
  case IOMMU_DESTROY: {
    struct iommu_destroy *a = p;
    assert(fd == 100 && a->id == 42 && closes == opens - 1);
    break;
  }
  default:
    assert(false);
  }
  return 0;
}
int __wrap_close(int fd) {
  assert(slept >= 70 && fd == (closes == opens - 1 ? 100 : 101 + closes));
  closes++;
  return 0;
}
unsigned __wrap_sleep(unsigned seconds) {
  if (!slept) {
    slept = 5;
    return seconds - 5;
  }
  slept += seconds;
  return 0;
}
static void check(int n, int failure) {
  opens = closes = binds = attaches = detaches = slept = 0;
  fail_at = failure ? 100 + failure : 0;
  struct endpoint ep[12] = {0};
  for (int i = 0; i < n; i++) {
    ep[i].bdf = "fake";
    strcpy(ep[i].path, "fake");
  }
  assert(session(ep, n) == (failure ? 2 : 0));
  assert(opens == closes && binds == (failure ? failure : n) &&
         attaches == (failure ? failure - 1 : n) && detaches == attaches &&
         opens == 1 + binds && slept == 70);
}
int main(void) {
  check(1, 0);
  check(12, 0);
  check(12, 5);
  check(1, 1);
  puts("Offline session tests passed");
}
