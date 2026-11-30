#!/bin/bash

set -e
RepoPath=$(cd -- "$(dirname -- "$0")/../../../.." && pwd)
PrivatePath="$(dirname -- "$RepoPath")/DesktopPrivate"
DockerMounts=(-v "$RepoPath:/usr/src/tdesktop")
if [ -d "$PrivatePath" ]; then
  DockerMounts+=(-v "$PrivatePath:/usr/src/DesktopPrivate")
fi

if [ "$#" == "0" ]; then
  set -- bash
fi

CpuCount=$(nproc)
DockerCpus=$((CpuCount > 4 ? CpuCount - 2 : CpuCount))
MemTotalGb=$(($(grep MemTotal /proc/meminfo | awk '{print $2}') / 1048576))
DockerMemoryGb=$((MemTotalGb > 12 ? MemTotalGb - 4 : MemTotalGb))

docker run -it --rm --cpus="$DockerCpus" --memory="${DockerMemoryGb}g" \
  -u "$(id -u)" "${DockerMounts[@]}" freshgram:centos_env "$@"
