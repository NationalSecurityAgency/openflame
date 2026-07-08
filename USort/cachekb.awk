# Pessimistically assume shared cache
/cache size/ {kb=$4+0; n++}
END {print (n==0 ? 1024 : kb)}
