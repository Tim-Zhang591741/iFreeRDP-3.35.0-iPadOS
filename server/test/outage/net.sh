ip link set lo up; tc qdisc add dev lo root netem delay ${DELAY:-0}ms || exit 9
if [ -n "${CUT:-}" ]; then ( for q in $(seq 200); do grep -q 第一张 "$LOGF" 2>/dev/null && break; sleep .1; done; sleep 3; sleep ${SHIFT:-0}
  echo "断开 $(date +%T.%3N)" >>"$LOGF.cut"; tc qdisc change dev lo root netem loss 100%; sleep $CUT; tc qdisc change dev lo root netem delay ${DELAY:-0}ms loss 0%; echo "恢复 $(date +%T.%3N)" >>"$LOGF.cut" ) & fi
exec setpriv --ambient-caps=-all --inh-caps=-all "$@"
