set -eu
python3 sprint.py JXL3 quad stripe JXL3t18 JXL2t18 JXL2 rapid bands JXL1 fast lift color blend JXL4 JXL5 JXL6 JXL7 WebP PNG
for r in 2 3; do
  if [ "$r" = 2 ]; then order="blend color lift fast JXL1 bands rapid JXL2 JXL2t18 JXL3t18 stripe quad JXL3"; else order="bands JXL2t18 lift JXL1 quad JXL3 rapid blend JXL3t18 stripe fast JXL2 color"; fi
  for m in $order; do python3 sprint.py "$m-$r"; done
done
date -u
