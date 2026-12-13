#!/bin/bash
# regress-v0: the ROCm-on-POWER9 hardware regression matrix, first version.
# Runs each runtime test against each ROCr build and writes one CSV row per (test, ROCr) pair.
# Uses the GPU, so it takes BENCH.lock. Every test has a timeout; a failure never stops the run.
#
# Paths are the Talos layout: binaries in /root/bringup/hip/bin and blas/graphprobe, ROCr builds in
# /opt/rocr-* inside the sid chroot, HIP = /opt/clr-numafix (NUMA patch), rocBLAS = /opt/rocblas-p9.
set -u
O=${O:-/root/bringup/regress/$(date -u +%Y%m%dT%H%M%SZ)}; mkdir -p $O/logs
CSV=$O/matrix.csv; echo "test,rocr,rc,verdict,seconds,detail" > $CSV
CH=/root/bringup/hip/chroot-enter.sh
HB=/root/bringup/hip/bin; GP=/root/bringup/blas/graphprobe
SMOKE=/root/bringup/smoke-nanfix/smoke
ROCRS=${ROCRS:-"rocr-upstream-base rocr-upstream-fix rocr-vawait"}
exec 9>/root/bringup/BENCH.lock; flock 9
{ echo "kernel=$(uname -r) pagesize=$(getconf PAGESIZE)"; echo "rocrs=$ROCRS"; date -u +%FT%TZ; } > $O/env.txt

t(){ # name rocr verdict-regex timeout cmd...   (verdict-regex: PASS if rc=0 and the log matches it)
  local name=$1 rocr=$2 re=$3 to=$4; shift 4
  local log=$O/logs/$name--$rocr.txt
  local L=/opt/clr-numafix:/opt/$rocr/lib:/opt/rocm-src-7.2.4/lib:/opt/rocblas-p9/lib
  local t0=$(date +%s)
  timeout $to $CH /usr/bin/env LD_LIBRARY_PATH=$L "$@" > $log 2>&1; local rc=$?
  local dt=$(( $(date +%s) - t0 )) v=FAIL
  if [ $rc = 0 ] && grep -qiE "$re" $log; then v=PASS; fi
  [ $rc = 124 ] && v=TIMEOUT
  local d=$(grep -iE "fail|error|fault|mismatch|bad" $log | head -1 | tr ',"' ';'"'"'' | cut -c1-120)
  echo "$name,$rocr,$rc,$v,$dt,\"$d\"" >> $CSV
}

for R in $ROCRS; do
  t props        $R "gfx1201"                 60  $HB/props
  t vadd         $R "pass"                    120 $HB/vadd
  t stress-sys   $R "pass"                    900 /usr/bin/env HSA_ALLOCATE_QUEUE_DEV_MEM=0 $HB/stress 200000 50000 3
  t stress-dev   $R "pass"                    900 /usr/bin/env HSA_ALLOCATE_QUEUE_DEV_MEM=1 $HB/stress 200000 50000 3
  t stress-devkernarg $R "pass"               900 /usr/bin/env HIP_FORCE_DEV_KERNARG=1 $HB/stress 200000 50000 3
  t memcpy-rt    $R "pass"                    900 $HB/memcpy_rt
  t vmm-128k     $R "."                       600 $GP/vmmloop 131072 2000 0
  t vmm-2m       $R "."                       600 $GP/vmmloop 2097152 500 0
  t graph-B      $R "."                       300 $GP/gp B 131072
  t graph-H      $R "."                       300 $GP/gp H 131072
  t rocblas-smoke $R "37 checks, 0 failures"  600 $SMOKE
done
date -u +%FT%TZ >> $O/env.txt
echo "DONE $O pass=$(grep -c ',PASS,' $CSV) fail=$(grep -c ',FAIL,' $CSV) timeout=$(grep -c ',TIMEOUT,' $CSV)"
