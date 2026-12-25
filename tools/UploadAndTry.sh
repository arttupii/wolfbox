#!/usr/bin/env bash
#
# UploadAndTry.sh  —  työnnä muokattu euiapp dashcamille ja aja se /tmp:stä.
#
# PERIAATE:
#   - Alkuperäistä /oneed_cust/UI/ol_ui/euiapp EI KOSKAAN korvata.
#   - Uusi binääri ajetaan /tmp/euiapp:sta, cwd = alkuperäinen kansio
#     (euiapp lataa FactRes:n suhteellisella polulla ./FactRes/...).
#   - /tmp on tmpfs -> reboot palauttaa alkuperäisen automaattisesti.
#
# Käyttö:   ./UploadAndTry.sh [polku/euiapp]
#   esim.   ./UploadAndTry.sh ./build/euiapp
#   DEV=192.168.1.1 ./UploadAndTry.sh        # ohita laitteen IP ympäristömuuttujalla
#
set -euo pipefail

# ===================== ASETUKSET =====================
DEV="${DEV:-192.168.1.1}"              # dashcamin IP (AP-tilassa yleensä .1)
LOCAL="${1:-./euiapp}"                 # paikallinen uusi binääri
REMOTE_DIR="/oneed_cust/UI/ol_ui"      # cwd josta FactRes löytyy — EI korvata täällä mitään
TMP="/tmp/euiapp"                      # ajetaan täältä
HTTP_PORT="${HTTP_PORT:-8099}"
TELNET_PORT="${TELNET_PORT:-23}"
# =====================================================

[ -f "$LOCAL" ] || { echo "VIRHE: binääriä ei löydy: $LOCAL"; exit 1; }

# Macin oma IP samassa verkossa kuin laite (reitin kautta)
IFACE="$(route -n get "$DEV" 2>/dev/null | awk '/interface:/{print $2}')"
MACIP="${MACIP:-$(ipconfig getifaddr "$IFACE" 2>/dev/null || true)}"
[ -n "${MACIP:-}" ] || { echo "VIRHE: en saanut Macin IP:tä laitteen verkossa. Aseta käsin: MACIP=192.168.1.2 ./UploadAndTry.sh"; exit 1; }

# Tarjoillaan uusi binääri hetkeksi HTTP:llä
SERVE_DIR="$(mktemp -d)"
cp "$LOCAL" "$SERVE_DIR/euiapp"
( cd "$SERVE_DIR" && exec python3 -m http.server "$HTTP_PORT" --bind "$MACIP" ) >/dev/null 2>&1 &
HTTP_PID=$!
disown "$HTTP_PID" 2>/dev/null || true   # keep the shell from printing "Terminated: 15"
trap 'kill "$HTTP_PID" 2>/dev/null || true; wait "$HTTP_PID" 2>/dev/null || true; rm -rf "$SERVE_DIR"' EXIT
sleep 1

echo ">> Mac: $MACIP:$HTTP_PORT   Laite: $DEV"
echo ">> Killataan vanha, haetaan uusi -> $TMP, käynnistetään (alkuperäistä ei kosketa)..."

# Yhden rivin komentoketju laitteelle:
# - tapa KAIKKI euiapp-prosessit: alkuperäinen JA /tmp:stä ajettu uusi (jos käynnissä)
# - killall nimellä + pakotettu kill -9 ps-haulla varmistukseksi
REMOTE_CMD="killall euiapp 2>/dev/null; sleep 1; kill -9 \$(ps | grep '[e]uiapp' | awk '{print \$1}') 2>/dev/null; wget -q http://$MACIP:$HTTP_PORT/euiapp -O $TMP && chmod 755 $TMP && cd $REMOTE_DIR && setsid $TMP >/dev/null 2>&1 & echo UPLOADANDTRY_OK"

# Aja telnetillä: root + tyhjä salasana, sitten komento.
{
  printf 'root\n';        sleep 1     # käyttäjä
  printf '\n';            sleep 1     # tyhjä salasana
  printf '%s\n' "$REMOTE_CMD"; sleep 3
  printf 'exit\n';        sleep 1
} | nc "$DEV" "$TELNET_PORT" 2>/dev/null | LC_ALL=C sed -n 's/.*\(UPLOADANDTRY_OK\).*/>> Laite kuittasi: \1/p' || true

echo ">> Valmis. $REMOTE_DIR/euiapp koskematon; uusi ajossa $TMP:stä."
echo ">> Palautus normaaliin: killall euiapp; cd $REMOTE_DIR \&\& setsid ./euiapp \&   (tai reboot)"
