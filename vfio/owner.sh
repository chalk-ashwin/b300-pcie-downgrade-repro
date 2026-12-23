#!/usr/bin/env bash
# Only run in the private mount namespace created by repro.
set -euo pipefail
count=$1
shift
addresses=("${@:1:count}")
shift "$count"
mount -t tmpfs -o mode=700,dev tmpfs "$PWD/dev"
for node in /dev/iommu "$@"; do
  [[ -c $node && ! -L $node ]]
  new=$PWD/dev/${node##*/}
  mknod -m600 "$new" c "$((16#$(stat -c %t "$node")))" "$((16#$(stat -c %T "$node")))"
  chown nobody "$new"
  mount --bind "$new" "$node"
done
exec setpriv --reuid=nobody --regid=nogroup --clear-groups --no-new-privs ./probe --release-on-reserved-idle-host "${addresses[@]}"
