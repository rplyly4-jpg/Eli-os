#!/data/data/com.termux/files/usr/bin/sh
# ELI OS Termux bridge helper
# 1) On the board: CONNECT -> Termux Bridge
# 2) Phone Wi-Fi: join ELI-DARK-SIGNAL (pass: elios1234)
# 3) In Termux:  pkg install netcat-openbsd
#    Interactive:  nc 192.168.4.1 8023
#    One command:  sh eli.sh status
#                  sh eli.sh msg "hello from Termux"
#                  sh eli.sh brightness 120
HOST="${ELI_HOST:-192.168.4.1}"
PORT="${ELI_PORT:-8023}"
if [ $# -eq 0 ]; then
  exec nc "$HOST" "$PORT"
fi
printf '%s\n' "$*" | nc -w 5 "$HOST" "$PORT"
