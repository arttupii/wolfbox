#!/usr/bin/env bash
#
# restore.sh  —  palauta dashcam stock-UI:hin ilman reboottia.
#
# Tappaa KAIKKI euiapp-prosessit (alkuperäinen + /tmp:stä ajettu) ja
# käynnistää alkuperäisen /oneed_cust/UI/ol_ui/euiapp:n uudelleen.
# (Reboot tekee saman, koska /tmp on tmpfs — tämä on vain nopeampi.)
#
# Käyttö:  ./restore.sh        (DEV=192.168.1.1 ./restore.sh ohittaa IP:n)
#
set -euo pipefail

DEV="${DEV:-192.168.1.1}"
REMOTE_DIR="/oneed_cust/UI/ol_ui"
TELNET_PORT="${TELNET_PORT:-23}"

REMOTE_CMD="killall euiapp 2>/dev/null; sleep 1; kill -9 \$(ps | grep '[e]uiapp' | awk '{print \$1}') 2>/dev/null; cd $REMOTE_DIR && setsid ./euiapp >/dev/null 2>&1 & echo RESTORE_OK"

echo ">> Palautetaan stock euiapp laitteella ($DEV)..."
{
  sleep 2
  printf 'root\n';  sleep 2
  printf '\n';      sleep 2
  printf '%s\n' "$REMOTE_CMD"; sleep 3
  printf 'exit\n';  sleep 1
} | nc "$DEV" "$TELNET_PORT" 2>/dev/null | LC_ALL=C sed -n 's/.*\(RESTORE_OK\).*/>> Laite kuittasi: \1/p' || true

echo ">> Valmis. Alkuperäinen UI ajossa."
