#!/bin/bash
# queue19: is the gemm_ex f16->f32 (N,T) throughput cliff at m=512 a Tensile kernel-choice problem?
#  A) throughput + winning kernel name, m = 192..1024, n = 4096/14336, k = 4096
#  B) gpt-oss-20b -ub fine sweep around 512 (fa1, pp4096) to see the shape of the dip
set -u
Q=/root/bringup/queue19; mkdir -p $Q; cd $Q
log(){ echo "$(date -u +%FT%TZ) $*" | tee -a $Q/times.txt; }
LIBS=/opt/clr-numafix:/opt/rocr-upstream-fix/lib:/opt/rocm-src-7.2.4/lib
HIP="/root/bringup/shootout/hip.sh $LIBS"
CH=/root/bringup/hip/chroot-enter.sh
S=/root/bringup/blas/build-bf16/clients/staging
PB=/root/llama.cpp-upstream/build-hip/bin
MG=/root/models/gpt-oss-20b-gguf/gpt-oss-20b-MXFP4.gguf
log QUEUED
exec 9>/root/bringup/BENCH.lock; flock 9
log START
gemm(){ # extra-env iters m n
  timeout 600 $CH /usr/bin/env $1 LD_LIBRARY_PATH=/opt/rocblas-p9/lib:$LIBS $S/rocblas-bench -f gemm_ex \
    --transposeA N --transposeB T -m $3 -n $4 -k 4096 --alpha 1 --beta 0 \
    --a_type f16_r --b_type f16_r --c_type f32_r --d_type f32_r --compute_type f32_r \
    --lda $3 --ldb $4 --ldc $3 --ldd $3 -v 0 $2 2>&1
}
{ for N in 4096 14336; do for m in 192 256 320 384 448 512 576 640 768 1024; do
    echo "### m=$m n=$N k=4096"
    gemm "TENSILE_DB=0x8000" "-i 1 -j 0" $m $N | grep -iE "kernel" | grep -v "^ *$" | sort -u | cut -c1-300
    gemm "X=0" "-i 100 -j 10" $m $N | tail -n 1
  done; done; } > $Q/gemm-m-sweep.txt 2>&1
log "A done rows=$(grep -c '^N,T' $Q/gemm-m-sweep.txt)/20"
timeout 3600 $HIP $PB/llama-bench -m $MG -ngl 99 -fa 1 -p 4096 -n 0 -b 4096 -ub 256,384,448,512,576,640,768,1024,2048 -r 3 > $Q/ubatch-fine-gpt-oss-20b.txt 2>&1
log "B ubatch-fine rc=$?"
log DONE
