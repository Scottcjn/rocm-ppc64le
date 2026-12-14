#!/bin/bash
# queue21: full rocblas-test pre_checkin on the 7.2.4 ROCr line with our fixes (rocr-hwsync = 7.2.4 + ppc
# patches + VA page-table wait + SDMA fence), HIP VM pool ON (default; no HIP_MEM_POOL_USE_VM=0).
# This is the stack Debian 7.2.x would ship. queue13 ran the same filter on develop ROCr.
set -u
Q=/root/bringup/queue21; mkdir -p $Q
log(){ echo "$(date -u +%FT%TZ) $*" | tee -a $Q/times.txt; }
CH=/root/bringup/hip/chroot-enter.sh
S=/root/bringup/blas/build-bf16/clients/staging
L=/opt/clr-numafix:/opt/rocr-hwsync/lib:/opt/rocm-src-7.2.4/lib:/opt/rocblas-p9/lib
log QUEUED
exec 9>/root/bringup/BENCH.lock; flock 9
log START
F="*pre_checkin*-*known_bug*"
echo "### start $(date -u +%FT%TZ) ROCr=rocr-hwsync filter=$F HIP_MEM_POOL_USE_VM=default" > $Q/rocblas-test-precheckin.txt
$CH /usr/bin/env LD_LIBRARY_PATH=$L /bin/sh -c "cd $S && timeout 28800 nice -n 5 ./rocblas-test --gtest_filter=\"$F\" --gtest_brief=1" >> $Q/rocblas-test-precheckin.txt 2>&1
echo "### rc=$? end $(date -u +%FT%TZ)" >> $Q/rocblas-test-precheckin.txt
log "precheckin $(grep -E "^\[ *(PASSED|FAILED) *\]" $Q/rocblas-test-precheckin.txt | tail -2 | paste -sd" ") $(tail -1 $Q/rocblas-test-precheckin.txt)"
log DONE
